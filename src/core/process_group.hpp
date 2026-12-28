#pragma once

#include <QProcess>
#include <QProcessEnvironment>

namespace forgestudio {

// Windows has no process groups or parent-death signal: a job object stands in for both.
// Elsewhere these do nothing.
class ProcessGroup {
public:
    ProcessGroup() = default;
    ~ProcessGroup();  // ends anything still in the group
    ProcessGroup(const ProcessGroup&) = delete;
    ProcessGroup& operator=(const ProcessGroup&) = delete;

    void add(const QProcess& process);  // call once it has started
    void kill();

private:
    void* job_ = nullptr;
};

// The environment for llama-server. On Windows it also finds the C++ runtime DLLs that are
// installed next to ForgeStudio.
QProcessEnvironment serverEnvironment();

}  // namespace forgestudio
