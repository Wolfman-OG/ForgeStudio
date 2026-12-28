#pragma once

#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QProcess>
#include <QTimer>

#include "core/process_group.hpp"
#include <QUrl>

class QNetworkReply;

namespace forgestudio {

struct ServerConfig {
    QString serverPath;
    QString modelPath;
    QString logPath;
    quint16 port = 9931;
    int contextSize = 8192;
    int startTimeoutMs = 10 * 60 * 1000;  // large models load slowly from disk
};

// Fills paths from runtime_manifest.json; `error` says what is missing.
ServerConfig serverConfig(const QString& dataDir, QString* error);

// Runs llama-server on 127.0.0.1 with a random per-run API key, and stops it on destruction.
class ServerSupervisor : public QObject {
    Q_OBJECT
public:
    enum class State { Stopped, Starting, Ready };

    explicit ServerSupervisor(QObject* parent = nullptr);
    ~ServerSupervisor() override;

    void start(const ServerConfig& config);
    void stop();
    State state() const { return state_; }
    QUrl baseUrl() const;
    QByteArray apiKey() const { return apiKey_; }

signals:
    void ready();
    void stopped(const QString& error);  // error is empty after stop()

private:
    void poll();
    void readLog();
    void processEnded();
    void fail(const QString& error);
    void finish(const QString& error);

    ServerConfig config_;
    ProcessGroup job_;
    QProcess process_;
    QNetworkAccessManager network_;
    QNetworkReply* health_ = nullptr;
    QTimer pollTimer_;
    QTimer startTimer_;
    QTimer killTimer_;
    QFile log_;
    QByteArray tail_;  // last part of the output, for error messages
    QByteArray apiKey_;
    QString failure_;
    State state_ = State::Stopped;
    bool stopping_ = false;
};

}  // namespace forgestudio
