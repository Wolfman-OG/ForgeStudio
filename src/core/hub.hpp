#pragma once

#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>

#include "core/hardware.hpp"
#include "core/models.hpp"

namespace forgestudio {

struct HubRepo {
    QString id;  // owner/name
    qint64 downloads = 0;
    qint64 likes = 0;
};

struct HubFiles {
    QString repo;
    QString license;
    bool gated = false;         // needs a Hugging Face account
    bool knowsTemplate = false; // the chat template is published
    bool tools = false;         // ...and it mentions tools
    int splitSkipped = 0;       // multi-part files, not supported
    QList<ModelInfo> files;     // smallest first
};

QList<HubRepo> parseHubSearch(const QByteArray& json, QString* error);
HubFiles parseHubRepo(const QString& repo, const QByteArray& json, const QUrl& base,
                      QString* error);

// How a model of this size would run here.
enum class Fit { Gpu, Good, Slow, NoMemory, NoDisk };
Fit rateModel(const ModelInfo& model, const HardwareProfile& hardware, bool vulkan);
QString fitText(Fit fit);
// Index of the file to suggest, or -1 if none fits.
int suggestedFile(const QList<ModelInfo>& files, const HardwareProfile& hardware, bool vulkan);

// Models the user picked from Hugging Face, kept in my_models.json.
QList<ModelInfo> loadMyModels(const QString& dataDir);
bool saveMyModel(const QString& dataDir, const ModelInfo& model);
bool forgetMyModel(const QString& dataDir, const QString& id);

// Searches huggingface.co. A newer request replaces an older one of the same kind.
class HubClient : public QObject {
    Q_OBJECT
public:
    explicit HubClient(const QUrl& base = QUrl(QStringLiteral("https://huggingface.co")),
                       QObject* parent = nullptr);
    void search(const QString& text);  // empty: the most downloaded
    void open(const QString& repo);

signals:
    void found(const QList<forgestudio::HubRepo>& repos);
    void opened(const forgestudio::HubFiles& files);
    void failed(const QString& error);

private:
    QNetworkReply* get(const QUrl& url);

    QUrl base_;
    QNetworkAccessManager network_;
    QNetworkReply* searching_ = nullptr;
    QNetworkReply* opening_ = nullptr;
};

}  // namespace forgestudio
