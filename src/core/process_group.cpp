#include "core/process_group.hpp"

#include <QCoreApplication>
#include <QDir>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace forgestudio {

#ifdef Q_OS_WIN
ProcessGroup::~ProcessGroup() {
    if (job_ != nullptr) {
        CloseHandle(job_);  // kills what is left, also if ForgeStudio itself dies
    }
}

void ProcessGroup::add(const QProcess& process) {
    if (job_ == nullptr) {
        job_ = CreateJobObjectW(nullptr, nullptr);
        if (job_ == nullptr) {
            return;
        }
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
    }
    const HANDLE handle = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE,
                                      static_cast<DWORD>(process.processId()));
    if (handle != nullptr) {
        AssignProcessToJobObject(job_, handle);
        CloseHandle(handle);
    }
}

void ProcessGroup::kill() {
    if (job_ != nullptr) {
        TerminateJobObject(job_, 1);
    }
}
#else
ProcessGroup::~ProcessGroup() = default;
void ProcessGroup::add(const QProcess&) {}
void ProcessGroup::kill() {}
#endif

QProcessEnvironment serverEnvironment() {
    auto environment = QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_WIN
    environment.insert(QStringLiteral("PATH"),
                       QDir::toNativeSeparators(QCoreApplication::applicationDirPath()) + ';' +
                           environment.value(QStringLiteral("PATH")));
#endif
    return environment;
}

}  // namespace forgestudio
