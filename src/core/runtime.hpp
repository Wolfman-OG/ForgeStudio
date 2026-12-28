#pragma once

#include <QLockFile>
#include <QObject>
#include <QProcess>
#include <QTimer>

#include <memory>

#include "core/downloader.hpp"
#include "core/hardware.hpp"

namespace forgestudio {

struct RuntimeAsset {
    QUrl url;
    qint64 size = 0;
    QString sha256;
};

struct RuntimeSpec {
    QString tag;
    RuntimeAsset cpu;
    RuntimeAsset vulkan;
};

// "linux", "windows", "macos-arm64" or "macos-x64": which llama.cpp downloads apply here.
QString runtimePlatform();

RuntimeSpec parseRuntimeSpec(const QByteArray& json, QString* error,
                             const QString& platform = runtimePlatform());

// True if `llama-server --list-devices` output names at least one device.
bool hasListedDevice(const QString& output);

// Downloads, unpacks and test-runs llama.cpp under `dataDir`, falling back from Vulkan to CPU.
class RuntimeInstaller : public QObject {
    Q_OBJECT
public:
    RuntimeInstaller(RuntimeSpec spec, QString dataDir, QObject* parent = nullptr);
    ~RuntimeInstaller() override;

    void start(const HardwareProfile& hardware);
    void cancel();
    QString serverPath() const { return serverPath_; }
    QString variant() const { return variant_; }

signals:
    void status(const QString& text);
    void progress(qint64 received, qint64 total);
    void finished(bool ok, const QString& error);

private:
    enum class Step { Idle, Download, Unpack, Version, Devices };

    void install(const QString& variant);
    void run(Step step, const QString& program, const QStringList& arguments);
    void processDone(bool ok);
    void variantFailed(const QString& reason);
    void succeed();
    void done(bool ok, const QString& error);
    const RuntimeAsset& asset() const;
    QString installDir() const;
    QString stagingDir() const;

    RuntimeSpec spec_;
    QString dataDir_;
    QString variant_;
    QString serverPath_;
    Downloader downloader_;
    QProcess process_;
    QTimer timeout_;
    std::unique_ptr<QLockFile> lock_;
    Step step_ = Step::Idle;
    bool cancelled_ = false;
    bool reused_ = false;  // testing an install that was already there
};

}  // namespace forgestudio
