#include "core/runtime.hpp"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSysInfo>

#include <algorithm>

#include "core/manifest.hpp"
#include "core/process_group.hpp"

namespace forgestudio {
namespace {

RuntimeAsset parseAsset(const QJsonObject& object) {
    return {QUrl(object["url"].toString()), static_cast<qint64>(object["size"].toDouble()),
            object["sha256"].toString()};
}

bool valid(const RuntimeAsset& asset) {
    return asset.url.isValid() && !asset.url.isEmpty() && asset.size > 0 &&
           asset.sha256.size() == 64;
}

QString findServer(const QString& dir) {
    #ifdef Q_OS_WIN
    const QString name = QStringLiteral("llama-server.exe");
#else
    const QString name = QStringLiteral("llama-server");
#endif
    QDirIterator it(dir, {name}, QDir::Files,
                    QDirIterator::Subdirectories);
    return it.hasNext() ? it.next() : QString();
}

// Windows and macOS ship bsdtar, which unpacks both .zip and .tar.gz. On Windows name it in
// full, so that a GNU tar from Git or MSYS on the path is not picked up.
QString tarProgram() {
#ifdef Q_OS_WIN
    return qEnvironmentVariable("SystemRoot", "C:\\Windows") + "\\System32\\tar.exe";
#else
    return QStringLiteral("tar");
#endif
}

}  // namespace

QString runtimePlatform() {
#if defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QSysInfo::currentCpuArchitecture() == QStringLiteral("arm64")
               ? QStringLiteral("macos-arm64")
               : QStringLiteral("macos-x64");
#else
    return QStringLiteral("linux");
#endif
}

RuntimeSpec parseRuntimeSpec(const QByteArray& json, QString* error, const QString& platform) {
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    const QJsonObject assets = root["platforms"].toObject()[platform].toObject();
    RuntimeSpec spec{root["tag"].toString(), parseAsset(assets["cpu"].toObject()),
                     parseAsset(assets["vulkan"].toObject())};
    // The tag becomes a folder name, so restrict it.
    static const QRegularExpression tag(QStringLiteral("^[A-Za-z0-9._-]+$"));
    if (!tag.match(spec.tag).hasMatch() || !valid(spec.cpu) || !valid(spec.vulkan)) {
        *error = QStringLiteral("The llama.cpp manifest is invalid");
    }
    return spec;
}

bool hasListedDevice(const QString& output) {
    // Device lines look like "  Vulkan0: NAME (8192 MiB, 8000 MiB free)".
    static const QRegularExpression device(QStringLiteral("^\\s+\\w+\\d+:\\s+\\S"),
                                           QRegularExpression::MultilineOption);
    const int heading = output.indexOf(QStringLiteral("Available devices:"));
    return heading >= 0 && device.match(output, heading).hasMatch();
}

RuntimeInstaller::RuntimeInstaller(RuntimeSpec spec, QString dataDir, QObject* parent)
    : QObject(parent), spec_(std::move(spec)), dataDir_(std::move(dataDir)), downloader_(this) {
    process_.setProcessChannelMode(QProcess::MergedChannels);
    process_.setProcessEnvironment(serverEnvironment());
    timeout_.setSingleShot(true);
    timeout_.setInterval(120000);
    connect(&timeout_, &QTimer::timeout, &process_, &QProcess::kill);
    connect(&downloader_, &Downloader::progress, this, &RuntimeInstaller::progress);
    connect(&downloader_, &Downloader::finished, this, [this](bool ok, const QString& error) {
        if (!ok) {
            done(false, error);  // a network problem: do not switch variants
            return;
        }
        emit status(QStringLiteral("Unpacking llama.cpp (%1)…").arg(variant_));
        QDir(stagingDir()).removeRecursively();
        QDir().mkpath(stagingDir());
        run(Step::Unpack, tarProgram(),
            {"-xf", dataDir_ + "/downloads/" + asset().url.fileName(), "-C", stagingDir()});
    });
    connect(&process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus exit) {
                processDone(exit == QProcess::NormalExit && code == 0);
            });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {  // finished() is not emitted in this case
            processDone(false);
        }
    });
}

RuntimeInstaller::~RuntimeInstaller() {
    process_.disconnect(this);
    downloader_.disconnect(this);
    if (process_.state() != QProcess::NotRunning) {
        process_.kill();
        process_.waitForFinished(3000);
    }
}

void RuntimeInstaller::start(const HardwareProfile& hardware) {
    if (step_ != Step::Idle) {
        return;
    }
    cancelled_ = false;
    QDir().mkpath(dataDir_);
    lock_ = std::make_unique<QLockFile>(dataDir_ + "/runtime.lock");
    lock_->setStaleLockTime(0);  // only a dead owner makes the lock stale
    if (!lock_->tryLock(0)) {
        emit finished(false, QStringLiteral("Another ForgeStudio is already setting up llama.cpp"));
        return;
    }
#ifdef Q_OS_MACOS
    const bool supported = hardware.arch == QStringLiteral("x86_64") ||
                           hardware.arch == QStringLiteral("arm64");
#else
    const bool supported = hardware.arch == QStringLiteral("x86_64");
#endif
    if (!supported) {
        done(false, QStringLiteral("This processor is not supported: %1").arg(hardware.arch));
        return;
    }
    // Integrated graphics share the CPU's memory and are untested, so they use the CPU build.
    const bool discrete = std::any_of(hardware.gpus.begin(), hardware.gpus.end(),
                                      [](const GpuInfo& gpu) { return !gpu.integrated; });
    install(discrete ? QStringLiteral("vulkan") : QStringLiteral("cpu"));
}

const RuntimeAsset& RuntimeInstaller::asset() const {
    return variant_ == QStringLiteral("vulkan") ? spec_.vulkan : spec_.cpu;
}

QString RuntimeInstaller::installDir() const {
    return QStringLiteral("%1/llama.cpp/%2-%3").arg(dataDir_, spec_.tag, variant_);
}

QString RuntimeInstaller::stagingDir() const { return installDir() + ".new"; }

void RuntimeInstaller::install(const QString& variant) {
    variant_ = variant;
    serverPath_ = findServer(installDir());
    reused_ = !serverPath_.isEmpty();
    if (reused_) {
        run(Step::Version, serverPath_, {"--version"});
        return;
    }
    step_ = Step::Download;
    emit status(QStringLiteral("Downloading llama.cpp %1 (%2)…").arg(spec_.tag, variant_));
    downloader_.start({asset().url, dataDir_ + "/downloads/" + asset().url.fileName(),
                       asset().size, asset().sha256});
}

void RuntimeInstaller::run(Step step, const QString& program, const QStringList& arguments) {
    step_ = step;
    timeout_.start();
    process_.start(program, arguments);
}

void RuntimeInstaller::processDone(bool ok) {
    timeout_.stop();
    const QString output = QString::fromUtf8(process_.readAll());
    if (cancelled_) {
        done(false, QStringLiteral("Cancelled"));
        return;
    }
    if (step_ == Step::Unpack) {
        if (!ok) {
            done(false, QStringLiteral("Could not unpack llama.cpp: %1").arg(output.trimmed()));
            return;
        }
        // Rename only after a complete unpack, so a half-written install is never used.
        QDir(installDir()).removeRecursively();
        if (!QDir().rename(stagingDir(), installDir())) {
            done(false, QStringLiteral("Could not install into %1").arg(installDir()));
            return;
        }
        serverPath_ = findServer(installDir());
        if (serverPath_.isEmpty()) {
            variantFailed(QStringLiteral("llama-server is missing from the archive"));
            return;
        }
        emit status(QStringLiteral("Testing llama.cpp (%1)…").arg(variant_));
        run(Step::Version, serverPath_, {"--version"});
    } else if (step_ == Step::Version) {
        if (!ok) {
            variantFailed(QStringLiteral("llama-server did not start: %1").arg(output.trimmed()));
        } else if (variant_ == QStringLiteral("vulkan")) {
            run(Step::Devices, serverPath_, {"--list-devices"});
        } else {
            succeed();
        }
    } else if (step_ == Step::Devices) {
        if (ok && hasListedDevice(output)) {
            succeed();
        } else {
            variantFailed(QStringLiteral("llama.cpp found no usable Vulkan device"));
        }
    }
}

void RuntimeInstaller::variantFailed(const QString& reason) {
    if (variant_ == QStringLiteral("vulkan")) {
        emit status(reason + QStringLiteral("; switching to the CPU build"));
        install(QStringLiteral("cpu"));
        return;
    }
    QDir(installDir()).removeRecursively();  // so the next attempt unpacks it again
    done(false, reason);
}

void RuntimeInstaller::succeed() {
    if (!updateManifest(dataDir_ + "/runtime_manifest.json", {{"llama_tag", spec_.tag},
                                                             {"variant", variant_},
                                                             {"server_path", serverPath_}})) {
        done(false, QStringLiteral("Cannot write runtime_manifest.json"));
        return;
    }
    QDir(dataDir_ + "/downloads").removeRecursively();
    done(true, {});
}

void RuntimeInstaller::done(bool ok, const QString& error) {
    step_ = Step::Idle;
    lock_.reset();
    emit finished(ok, error);
}

void RuntimeInstaller::cancel() {
    cancelled_ = true;
    if (step_ == Step::Download) {
        downloader_.cancel();
    } else if (process_.state() != QProcess::NotRunning) {
        process_.kill();
    }
}

}  // namespace forgestudio
