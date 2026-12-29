#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>

#include "core/process_group.hpp"

namespace forgestudio {

// A client for one Model Context Protocol server over its standard input and output, here
// Blender's. One call at a time.
class McpClient : public QObject {
    Q_OBJECT
public:
    explicit McpClient(QObject* parent = nullptr);
    ~McpClient() override;

    // `command` is a program and its arguments, as typed in Settings.
    void start(const QString& command);
    void stop();
    bool running() const { return process_.state() != QProcess::NotRunning; }
    bool ready() const { return ready_; }
    QJsonArray tools() const { return tools_; }  // as the server describes them
    QJsonObject tool(const QString& name) const;
    void call(const QString& name, const QJsonObject& arguments, int timeoutMs = 5 * 60 * 1000);
    void cancel();  // no `called` follows

signals:
    void readyChanged();  // the tools arrived
    void failed(const QString& why);
    void called(bool ok, const QString& text, const QString& imagePath);

private:
    void read();
    void handle(const QJsonObject& message);
    int request(const QString& method, const QJsonObject& params);
    void write(const QJsonObject& message);
    void give(const QJsonObject& result);
    void fail(const QString& why);

    QProcess process_;
    ProcessGroup job_;
    QByteArray buffer_;
    QByteArray errors_;  // the end of what the server printed on stderr
    QJsonArray tools_;
    QTimer startTimer_;
    QTimer callTimer_;
    QTemporaryDir images_;
    qint64 group_ = 0;
    int nextId_ = 0;
    int initialize_ = 0;
    int list_ = 0;
    int call_ = 0;  // 0: no call is running
    int imageCount_ = 0;
    bool ready_ = false;
};

}  // namespace forgestudio
