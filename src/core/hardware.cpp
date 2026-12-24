#include "core/hardware.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QSysInfo>
#include <QThread>

#include "core/gpu_vulkan.hpp"

namespace forgestudio {
namespace {

// Files under /proc report size 0, so read until EOF instead of trusting size().
QString readText(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

quint64 memInfoBytes(const QString& text, const QString& key) {
    const QRegularExpression pattern(
        QStringLiteral("^%1:\\s+(\\d+)\\s+kB$").arg(key),
        QRegularExpression::MultilineOption);
    const auto match = pattern.match(text);
    return match.hasMatch() ? match.captured(1).toULongLong() * 1024 : 0;
}

quint64 freeDiskBytes(const QString& dir) {
    QString path = QDir::cleanPath(QDir(dir).absolutePath());
    while (!QFileInfo::exists(path)) {
        const QString parent = QFileInfo(path).path();
        if (parent == path) {
            break;
        }
        path = parent;
    }
    const QStorageInfo storage(path);
    return storage.isValid() && storage.bytesAvailable() > 0
               ? static_cast<quint64>(storage.bytesAvailable())
               : 0;
}

}  // namespace

MemoryInfo parseMemInfo(const QString& text) {
    return {memInfoBytes(text, QStringLiteral("MemTotal")),
            memInfoBytes(text, QStringLiteral("MemAvailable"))};
}

QString parseCpuModel(const QString& text) {
    const QRegularExpression pattern(QStringLiteral("^model name\\s*:\\s*(.+)$"),
                                     QRegularExpression::MultilineOption);
    return pattern.match(text).captured(1).trimmed();
}

HardwareProfile scanHardware(const QString& dataDir) {
    HardwareProfile profile;
    profile.os = QSysInfo::prettyProductName();
    profile.arch = QSysInfo::currentCpuArchitecture();
    profile.cpuModel = parseCpuModel(readText(QStringLiteral("/proc/cpuinfo")));
    profile.logicalCores = QThread::idealThreadCount();

    const MemoryInfo memory = parseMemInfo(readText(QStringLiteral("/proc/meminfo")));
    profile.ramTotalBytes = memory.totalBytes;
    profile.ramAvailableBytes = memory.availableBytes;
    profile.diskFreeBytes = freeDiskBytes(dataDir);
    profile.gpus = detectGpus(&profile.gpuError);
    return profile;
}

QJsonObject toJson(const HardwareProfile& profile) {
    // JSON numbers are doubles, which hold byte counts exactly up to 8 PiB.
    const auto number = [](quint64 value) { return static_cast<double>(value); };

    QJsonArray gpus;
    for (const GpuInfo& gpu : profile.gpus) {
        gpus.append(QJsonObject{{"name", gpu.name},
                                {"integrated", gpu.integrated},
                                {"memory_bytes", number(gpu.memoryBytes)}});
    }
    return {{"schema", 1},
            {"os", profile.os},
            {"arch", profile.arch},
            {"cpu_model", profile.cpuModel},
            {"logical_cores", profile.logicalCores},
            {"ram_total_bytes", number(profile.ramTotalBytes)},
            {"ram_available_bytes", number(profile.ramAvailableBytes)},
            {"disk_free_bytes", number(profile.diskFreeBytes)},
            {"gpus", gpus},
            {"gpu_error", profile.gpuError}};
}

bool saveProfile(const HardwareProfile& profile, const QString& path, QString* error) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        *error = QStringLiteral("Cannot create folder for %1").arg(path);
        return false;
    }
    QSaveFile file(path);
    const QByteArray data = QJsonDocument(toJson(profile)).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        *error = QStringLiteral("Cannot write %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

}  // namespace forgestudio
