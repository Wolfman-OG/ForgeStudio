#include "core/server.hpp"

#include <QDir>
#include <QFileInfo>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QProcessEnvironment>
#include <QRandomGenerator>
#include <QTcpServer>

#ifdef Q_OS_LINUX
#include <sys/prctl.h>
#include <unistd.h>

#include <csignal>
#endif

#include "core/manifest.hpp"

namespace forgestudio {
namespace {

constexpr int kTailBytes = 4000;

QByteArray randomKey() {
    quint32 words[6];
    QRandomGenerator::system()->fillRange(words);
    return QByteArray(reinterpret_cast<const char*>(words), sizeof(words)).toHex();
}

}  // namespace

ServerConfig serverConfig(const QString& dataDir, QString* error) {
    const auto manifest = readManifest(dataDir + "/runtime_manifest.json");
    ServerConfig config;
    config.serverPath = manifest["server_path"].toString();
    config.modelPath = manifest["model_path"].toString();
    config.logPath = dataDir + "/logs/llama-server.log";
    if (!QFileInfo(config.serverPath).isFile()) {
        *error = QStringLiteral("llama.cpp is not installed yet");
    } else if (!QFileInfo(config.modelPath).isFile()) {
        *error = QStringLiteral("No model has been downloaded yet");
    }
    return config;
}

ServerSupervisor::ServerSupervisor(QObject* parent) : QObject(parent) {
    network_.setProxy(QNetworkProxy::NoProxy);  // the server is local
    process_.setProcessChannelMode(QProcess::MergedChannels);
    pollTimer_.setInterval(250);
    startTimer_.setSingleShot(true);
    killTimer_.setSingleShot(true);
    killTimer_.setInterval(5000);
#ifdef Q_OS_LINUX
    // If ForgeStudio crashes or is killed, the kernel stops llama-server too.
    const pid_t parentPid = getpid();
    process_.setChildProcessModifier([parentPid] {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() != parentPid) {
            _exit(1);
        }
    });
#endif
    connect(&process_, &QProcess::started, this, [this] { job_.add(process_); });
    connect(&pollTimer_, &QTimer::timeout, this, &ServerSupervisor::poll);
    connect(&startTimer_, &QTimer::timeout, this,
            [this] { fail(QStringLiteral("The model took too long to load")); });
    connect(&killTimer_, &QTimer::timeout, &process_, &QProcess::kill);
    connect(&process_, &QProcess::readyRead, this, &ServerSupervisor::readLog);
    connect(&process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            &ServerSupervisor::processEnded);
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {  // finished() is not emitted in this case
            finish(QStringLiteral("Cannot run %1").arg(config_.serverPath));
        }
    });
}

ServerSupervisor::~ServerSupervisor() {
    process_.disconnect(this);
    if (process_.state() != QProcess::NotRunning) {
#ifdef Q_OS_WIN
        job_.kill();  // a console program cannot be asked to stop
#endif
        process_.terminate();
        if (!process_.waitForFinished(5000)) {
            process_.kill();
            process_.waitForFinished(3000);
        }
    }
}

QUrl ServerSupervisor::baseUrl() const {
    return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(config_.port));
}

void ServerSupervisor::start(const ServerConfig& config) {
    if (state_ != State::Stopped) {
        return;
    }
    config_ = config;
    failure_.clear();
    tail_.clear();
    stopping_ = false;

    // Otherwise the health check could succeed against some other program.
    QTcpServer probe;
    if (!probe.listen(QHostAddress::LocalHost, config_.port)) {
        emit stopped(QStringLiteral("Port %1 is already in use. Close the other program using it.")
                         .arg(config_.port));
        return;
    }
    probe.close();

    QDir().mkpath(QFileInfo(config_.logPath).absolutePath());
    log_.setFileName(config_.logPath);
    if (!log_.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit stopped(QStringLiteral("Cannot write %1").arg(config_.logPath));
        return;
    }

    apiKey_ = randomKey();
    auto environment = serverEnvironment();
    // The environment, unlike the command line, is not visible to other users.
    environment.insert(QStringLiteral("LLAMA_API_KEY"), QString::fromLatin1(apiKey_));
    process_.setProcessEnvironment(environment);

    state_ = State::Starting;
    startTimer_.start(config_.startTimeoutMs);
    pollTimer_.start();
    process_.start(config_.serverPath,
                   {"-m", config_.modelPath, "--host", "127.0.0.1", "--port",
                    QString::number(config_.port), "-c", QString::number(config_.contextSize),
                    "-np", "1", "--jinja", "--no-ui"});
}

void ServerSupervisor::stop() {
    if (state_ == State::Stopped || stopping_) {
        return;
    }
    stopping_ = true;
    pollTimer_.stop();
    startTimer_.stop();
#ifdef Q_OS_WIN
    job_.kill();
#else
    process_.terminate();
    killTimer_.start();
#endif
}

void ServerSupervisor::poll() {
    if (state_ != State::Starting || health_ != nullptr) {
        return;
    }
    QNetworkRequest request(QUrl(baseUrl().toString() + "/health"));
    request.setTransferTimeout(2000);
    health_ = network_.get(request);
    connect(health_, &QNetworkReply::finished, this, [this] {
        const int status =
            health_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        health_->deleteLater();
        health_ = nullptr;
        // 503 means still loading; no answer means not listening yet.
        if (status == 200 && state_ == State::Starting && !stopping_ &&
            process_.state() == QProcess::Running) {
            state_ = State::Ready;
            pollTimer_.stop();
            startTimer_.stop();
            emit ready();
        }
    });
}

void ServerSupervisor::readLog() {
    const QByteArray data = process_.readAll();
    log_.write(data);
    log_.flush();
    tail_ = (tail_ + data).right(kTailBytes);
}

void ServerSupervisor::fail(const QString& error) {
    failure_ = error;
    stopping_ = true;
    job_.kill();
    process_.kill();
}

void ServerSupervisor::processEnded() {
    readLog();
    if (!failure_.isEmpty()) {
        finish(failure_);
    } else if (stopping_) {
        finish({});
    } else {
        // Show the lines that name the problem, not the whole log.
        QStringList lines = QString::fromUtf8(tail_).split('\n', Qt::SkipEmptyParts);
        QStringList errors = lines.filter(QStringLiteral("error"), Qt::CaseInsensitive);
        const QStringList& shown = errors.isEmpty() ? lines : errors;
        finish(QStringLiteral("The model server stopped.\n%1\nFull log: %2")
                   .arg(shown.mid(qMax(0, shown.size() - 4)).join('\n'), config_.logPath));
    }
}

void ServerSupervisor::finish(const QString& error) {
    pollTimer_.stop();
    startTimer_.stop();
    killTimer_.stop();
    log_.close();
    state_ = State::Stopped;
    stopping_ = false;
    emit stopped(error);
}

}  // namespace forgestudio
