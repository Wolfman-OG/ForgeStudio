#pragma once

#include <QList>
#include <QLockFile>
#include <QObject>
#include <QUrl>

#include <memory>

#include "core/downloader.hpp"
#include "core/hardware.hpp"

namespace forgestudio {

struct ModelInfo {
    QString id;
    QString name;
    QString repo;
    QString revision;  // pinned commit
    QString file;  // name on this computer
    QString path;  // name in the repository, if different
    bool fromHub() const { return !path.isEmpty() && path != file; }
    QString sha256;
    QString license;
    quint64 approxBytes = 0;   // file size, rounded, as published
    quint64 contextBytes = 0;  // estimated memory for an 8k context
    QUrl url;
};

struct ModelOption {
    ModelInfo model;
    bool onGpu = false;
    bool recommended = false;
    quint64 neededBytes = 0;
};

QList<ModelInfo> parseModels(const QByteArray& json, QString* error);

// The listed models that fit memory and disk, smallest first. GPU memory counts only for
// discrete GPUs when the Vulkan build is in use.
QList<ModelOption> fitModels(const QList<ModelInfo>& models, const HardwareProfile& hardware,
                             bool vulkan);

// Free disk plus what partial downloads under `dataDir` already occupy.
quint64 modelDiskBytes(const HardwareProfile& hardware, const QString& dataDir);

// Id of the model recorded in the manifest, if its file is still there.
QString installedModel(const QString& dataDir);

// A downloaded file is only given its final name after its checksum has passed.
bool isDownloaded(const QString& dataDir, const ModelInfo& model);
// Records an already downloaded model as the one to run.
bool selectModel(const QString& dataDir, const ModelInfo& model);
// Removes the model's files, and forgets it if it was the one to run.
bool deleteModel(const QString& dataDir, const ModelInfo& model);

class ModelInstaller : public QObject {
    Q_OBJECT
public:
    explicit ModelInstaller(QString dataDir, QObject* parent = nullptr);
    void start(const ModelInfo& model);
    void cancel();  // keeps the partial file

signals:
    void progress(qint64 received, qint64 total);
    void verifying();
    void finished(bool ok, const QString& error);

private:
    void done(bool ok, const QString& error);

    QString dataDir_;
    ModelInfo model_;
    Downloader downloader_;
    std::unique_ptr<QLockFile> lock_;
};

}  // namespace forgestudio
