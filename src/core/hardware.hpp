#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

namespace forgestudio {

struct GpuInfo {
    QString name;
    bool integrated = false;  // shares memory with the CPU
    quint64 memoryBytes = 0;  // device-local heaps; for integrated GPUs, a slice of system RAM
};

struct HardwareProfile {
    QString os;
    QString arch;
    QString cpuModel;
    int logicalCores = 0;
    quint64 ramTotalBytes = 0;
    quint64 ramAvailableBytes = 0;
    quint64 diskFreeBytes = 0;
    QList<GpuInfo> gpus;
    QString gpuError;  // why GPU detection failed; empty otherwise
};

struct MemoryInfo {
    quint64 totalBytes = 0;
    quint64 availableBytes = 0;
};

MemoryInfo parseMemInfo(const QString& text);  // contents of /proc/meminfo
QString parseCpuModel(const QString& text);    // contents of /proc/cpuinfo

// `dataDir` need not exist yet; free space is measured on the volume that would hold it.
HardwareProfile scanHardware(const QString& dataDir);

QJsonObject toJson(const HardwareProfile& profile);
bool saveProfile(const HardwareProfile& profile, const QString& path, QString* error);

}  // namespace forgestudio
