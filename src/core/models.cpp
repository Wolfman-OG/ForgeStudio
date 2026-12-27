#include "core/models.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

#include "core/manifest.hpp"

namespace forgestudio {
namespace {

constexpr quint64 kGiB = 1ULL << 30;
constexpr quint64 kMargin = kGiB;           // llama.cpp buffers on top of model and context
constexpr quint64 kSystemReserve = 2 * kGiB;  // left for the OS and desktop
constexpr quint64 kCpuComfortBytes = 6'000'000'000ULL;  // larger models are slow on a CPU

bool matches(const QString& text, const char* pattern) {
    return QRegularExpression(QRegularExpression::anchoredPattern(QLatin1String(pattern)))
        .match(text)
        .hasMatch();
}

}  // namespace

QList<ModelInfo> parseModels(const QByteArray& json, QString* error) {
    QList<ModelInfo> models;
    const QJsonArray array = QJsonDocument::fromJson(json).object()["models"].toArray();
    for (const auto& value : array) {
        const QJsonObject o = value.toObject();
        ModelInfo m;
        m.id = o["id"].toString();
        m.name = o["name"].toString();
        m.repo = o["repo"].toString();
        m.revision = o["revision"].toString();
        m.file = o["file"].toString();
        m.path = o["path"].toString(m.file);
        m.sha256 = o["sha256"].toString();
        m.license = o["license"].toString();
        m.approxBytes = static_cast<quint64>(o["approx_bytes"].toDouble());
        m.contextBytes = static_cast<quint64>(o["context_bytes"].toDouble());
        // These become a URL and a file name, so restrict them.
        if (!matches(m.id, "[A-Za-z0-9._-]+") || m.path.contains("..") ||
            !matches(m.path, "[A-Za-z0-9._-]+(/[A-Za-z0-9._-]+)*") || !matches(m.file, "[A-Za-z0-9._-]+\\.gguf") ||
            !matches(m.repo, "[A-Za-z0-9._-]+/[A-Za-z0-9._-]+") ||
            !matches(m.revision, "[0-9a-f]{40}") || !matches(m.sha256, "[0-9a-f]{64}") ||
            m.approxBytes == 0) {
            *error = QStringLiteral("The model list is invalid");
            return {};
        }
        m.url = QUrl(QStringLiteral("https://huggingface.co/%1/resolve/%2/%3")
                         .arg(m.repo, m.revision, m.path));
        models.append(m);
    }
    if (models.isEmpty()) {
        *error = QStringLiteral("The model list is empty");
    }
    return models;
}

QList<ModelOption> fitModels(const QList<ModelInfo>& models, const HardwareProfile& hardware,
                             bool vulkan) {
    quint64 vram = 0;
    if (vulkan) {
        for (const GpuInfo& gpu : hardware.gpus) {
            if (!gpu.integrated) {
                vram = std::max(vram, gpu.memoryBytes);
            }
        }
    }
    const quint64 ram = hardware.ramTotalBytes > kSystemReserve
                            ? hardware.ramTotalBytes - kSystemReserve
                            : 0;

    QList<ModelOption> options;
    for (const ModelInfo& model : models) {
        const quint64 needed = model.approxBytes + model.contextBytes + kMargin;
        const bool onGpu = needed <= vram / 10 * 9;
        if ((!onGpu && needed > ram) || model.approxBytes + kGiB > hardware.diskFreeBytes) {
            continue;
        }
        options.append({model, onGpu, false, needed});
    }
    std::sort(options.begin(), options.end(), [](const ModelOption& a, const ModelOption& b) {
        return a.model.approxBytes < b.model.approxBytes;
    });
    while (options.size() > 3) {
        options.removeFirst();
    }

    // Recommend the largest that runs on the GPU, else the largest that is usable on a CPU.
    int pick = -1;
    for (int i = 0; i < options.size(); ++i) {
        if (options[i].onGpu) {
            pick = i;
        }
    }
    if (pick < 0) {
        for (int i = 0; i < options.size(); ++i) {
            if (i == 0 || options[i].model.approxBytes <= kCpuComfortBytes) {
                pick = i;
            }
        }
    }
    if (pick >= 0) {
        options[pick].recommended = true;
    }
    return options;
}

quint64 modelDiskBytes(const HardwareProfile& hardware, const QString& dataDir) {
    quint64 bytes = hardware.diskFreeBytes;
    const auto partial = QDir(dataDir + "/models").entryInfoList({"*.part"}, QDir::Files);
    for (const QFileInfo& file : partial) {
        bytes += static_cast<quint64>(file.size());
    }
    return bytes;
}

QString installedModel(const QString& dataDir) {
    const QJsonObject manifest = readManifest(dataDir + "/runtime_manifest.json");
    return QFileInfo(manifest["model_path"].toString()).isFile() ? manifest["model_id"].toString()
                                                                 : QString();
}

bool isDownloaded(const QString& dataDir, const ModelInfo& model) {
    return QFileInfo(dataDir + "/models/" + model.file).isFile();
}

bool selectModel(const QString& dataDir, const ModelInfo& model) {
    return isDownloaded(dataDir, model) &&
           updateManifest(dataDir + "/runtime_manifest.json",
                          {{"model_id", model.id},
                           {"model_path", dataDir + "/models/" + model.file},
                           {"model_sha256", model.sha256}});
}

bool deleteModel(const QString& dataDir, const ModelInfo& model) {
    const QString path = dataDir + "/models/" + model.file;
    const bool current = installedModel(dataDir) == model.id;
    QFile::remove(path + ".part");
    if (QFileInfo::exists(path) && !QFile::remove(path)) {
        return false;
    }
    return !current || updateManifest(dataDir + "/runtime_manifest.json",
                                      {{"model_id", ""}, {"model_path", ""}, {"model_sha256", ""}});
}

ModelInstaller::ModelInstaller(QString dataDir, QObject* parent)
    : QObject(parent), dataDir_(std::move(dataDir)), downloader_(this) {
    connect(&downloader_, &Downloader::progress, this, &ModelInstaller::progress);
    connect(&downloader_, &Downloader::verifying, this, &ModelInstaller::verifying);
    connect(&downloader_, &Downloader::finished, this, [this](bool ok, const QString& error) {
        if (ok && !updateManifest(dataDir_ + "/runtime_manifest.json",
                                  {{"model_id", model_.id},
                                   {"model_path", dataDir_ + "/models/" + model_.file},
                                   {"model_sha256", model_.sha256}})) {
            done(false, QStringLiteral("Cannot write runtime_manifest.json"));
            return;
        }
        done(ok, error);
    });
}

void ModelInstaller::start(const ModelInfo& model) {
    if (lock_) {
        return;  // already running
    }
    model_ = model;
    QDir().mkpath(dataDir_);
    lock_ = std::make_unique<QLockFile>(dataDir_ + "/model.lock");
    lock_->setStaleLockTime(0);
    if (!lock_->tryLock(0)) {
        done(false, QStringLiteral("Another ForgeStudio is already downloading a model"));
        return;
    }
    DownloadSpec spec;
    spec.url = model.url;
    spec.destination = dataDir_ + "/models/" + model.file;
    spec.sha256 = model.sha256;
    spec.maxSize = static_cast<qint64>(model.approxBytes + model.approxBytes / 10);
    downloader_.start(spec);
}

void ModelInstaller::cancel() { downloader_.cancel(); }

void ModelInstaller::done(bool ok, const QString& error) {
    lock_.reset();
    emit finished(ok, error);
}

}  // namespace forgestudio
