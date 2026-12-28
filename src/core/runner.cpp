#include "core/runner.hpp"

#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>

#ifndef Q_OS_WIN
#include <unistd.h>

#include <csignal>
#endif
#ifdef Q_OS_LINUX
#include <sys/prctl.h>
#endif

#include "core/tools.hpp"

namespace forgestudio {

CommandRunner::CommandRunner(QObject* parent) : QObject(parent) {
    process_.setProcessChannelMode(QProcess::MergedChannels);
    timer_.setSingleShot(true);
    // Its own process group, so that children can be stopped with it.
#ifndef Q_OS_WIN
    const pid_t parentPid = getpid();
    process_.setChildProcessModifier([parentPid] {
        setpgid(0, 0);
#ifdef Q_OS_LINUX
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() != parentPid) {
            _exit(1);
        }
#else
        static_cast<void>(parentPid);
#endif
    });
#endif
    connect(&process_, &QProcess::readyRead, this, &CommandRunner::collect);
    connect(&process_, &QProcess::started, this, [this] {
        group_ = process_.processId();
        job_.add(process_);
    });
    connect(&timer_, &QTimer::timeout, this, [this] {
        timedOut_ = true;
        killGroup();
    });
    connect(&process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus status) {
                timer_.stop();
                collect();
                killGroup();  // anything left running in the background
                QString output = QString::fromUtf8(tail_);
                if (timedOut_) {
                    output += QStringLiteral("\n[stopped: it ran too long]");
                }
                emit finished(status == QProcess::NormalExit && !timedOut_ ? code : -1, output);
            });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            timer_.stop();
            emit finished(-1, QStringLiteral("Could not start %1").arg(process_.program()));
        }
    });
}

CommandRunner::~CommandRunner() { cancel(); }

QStringList CommandRunner::sandboxArguments(const Command& command, const QStringList& hidden) {
    QStringList args{"--die-with-parent", "--unshare-pid", "--ro-bind", "/", "/",
                     "--dev",             "/dev",          "--proc",    "/proc",
                     "--tmpfs",           "/tmp",
                     // The service sockets live here; through them a command could leave the
                     // sandbox. Only the name-resolution files are put back.
                     "--tmpfs",           "/run",
                     "--ro-bind-try",     "/run/systemd/resolve", "/run/systemd/resolve",
                     "--ro-bind-try",     "/run/NetworkManager/resolv.conf",
                     "/run/NetworkManager/resolv.conf"};
    const QString home = QDir::homePath();
    // Package caches that dotnet, npm and pip must write to.
    for (const char* cache : {"/.cache", "/.npm", "/.nuget", "/.dotnet", "/.local/share/NuGet"}) {
        if (QFileInfo(home + cache).isDir()) {
            args << "--bind" << home + cache << home + cache;
        }
    }
    QStringList secret = hidden;
    secret << home + "/.ssh" << home + "/.gnupg" << home + "/.aws";
    for (const QString& path : secret) {
        if (QFileInfo(path).isDir()) {
            args << "--tmpfs" << path;
        }
    }
    if (QFileInfo(home + "/.Xauthority").isFile()) {  // without it, no access to the screen
        args << "--ro-bind" << "/dev/null" << home + "/.Xauthority";
    }
    args << "--bind" << command.folder << command.folder << "--chdir" << command.folder << "--"
         << command.program << command.arguments;
    return args;
}

bool CommandRunner::sandboxWorks(const QString& bwrap) {
    if (bwrap.isEmpty()) {
        return false;
    }
    QProcess probe;
    probe.start(bwrap, {"--unshare-pid", "--ro-bind", "/", "/", "--dev", "/dev", "--proc", "/proc",
                        "--", "/bin/true"});
    return probe.waitForFinished(5000) && probe.exitStatus() == QProcess::NormalExit &&
           probe.exitCode() == 0;
}

void CommandRunner::start(const Command& command, const QString& bwrap, const QStringList& hidden,
                          int timeoutMs) {
    cancel();
    tail_.clear();
    timedOut_ = false;
    // Command output goes to the model, which may be online: keep secrets out of reach.
    auto environment = QProcessEnvironment::systemEnvironment();
    static const QRegularExpression secret(QStringLiteral("KEY|TOKEN|SECRET|PASSWORD|AUTH"),
                                           QRegularExpression::CaseInsensitiveOption);
    for (const QString& name : environment.keys()) {
        // Also the desktop's message bus and display.
        const bool desktop = name.startsWith("DBUS_") || name == "DISPLAY" ||
                             name == "WAYLAND_DISPLAY" || name == "XDG_RUNTIME_DIR";
        if (name.contains(secret) || (desktop && !command.session)) {
            environment.remove(name);
        }
    }
    process_.setProcessEnvironment(environment);
    process_.setWorkingDirectory(command.folder);
    timer_.start(timeoutMs);
    if (command.sandbox && !bwrap.isEmpty()) {
        process_.start(bwrap, sandboxArguments(command, hidden));
    } else {
        process_.start(command.program, command.arguments);
    }
    group_ = process_.processId();  // at once: started() may be delivered later
    process_.closeWriteChannel();  // nothing will answer a prompt
}

void CommandRunner::cancel() {
    timer_.stop();
    if (process_.state() != QProcess::NotRunning) {
        const bool blocked = process_.blockSignals(true);
        killGroup();
        process_.kill();
        process_.waitForFinished(3000);
        process_.blockSignals(blocked);
    }
    group_ = 0;
}

void CommandRunner::killGroup() {
#ifdef Q_OS_WIN
    job_.kill();
#else
    if (group_ > 0) {
        ::kill(-static_cast<pid_t>(group_), SIGKILL);
    }
#endif
}

void CommandRunner::collect() {
    tail_ = (tail_ + process_.readAll()).right(kMaxToolOutput);
}

}  // namespace forgestudio
