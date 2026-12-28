#pragma once

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "core/process_group.hpp"

namespace forgestudio {

struct Command {
    QString program;  // absolute path; never run through a shell
    QStringList arguments;
    QString folder;  // the workspace
    bool sandbox = true;
    bool session = false;  // keep the desktop session (Flatpak and Snap need it)
    QString title;    // one line for the user
    QString details;  // what will run, including any script
    QString output;   // file the command should create, relative to the workspace
    QString source;   // what it was made from
};

// Runs one command at a time. With bubblewrap it can write only to the workspace and the
// package caches, and cannot see the folders in `hidden`.
class CommandRunner : public QObject {
    Q_OBJECT
public:
    static constexpr int kTimeoutMs = 10 * 60 * 1000;

    explicit CommandRunner(QObject* parent = nullptr);
    ~CommandRunner() override;

    void start(const Command& command, const QString& bwrap, const QStringList& hidden,
               int timeoutMs = kTimeoutMs);
    void cancel();  // kills the command and everything it started; finished() is not emitted

    static QStringList sandboxArguments(const Command& command, const QStringList& hidden);
    static bool sandboxWorks(const QString& bwrap);

signals:
    // `code` is -1 if the command could not start, crashed or timed out.
    void finished(int code, const QString& output);

private:
    void collect();
    void killGroup();

    ProcessGroup job_;
    QProcess process_;
    QTimer timer_;
    QByteArray tail_;  // the end of the output, where errors are
    bool timedOut_ = false;
    qint64 group_ = 0;
};

}  // namespace forgestudio
