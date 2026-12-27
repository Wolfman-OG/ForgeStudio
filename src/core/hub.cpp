#include "core/hub.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrlQuery>

#include <algorithm>

namespace forgestudio {
namespace {

constexpr quint64 kGiB = 1ULL << 30;
constexpr quint64 kSlowOnCpu = 3'500'000'000ULL;

bool matches(const QString& text, const QString& pattern) {
    return QRegularExpression(QRegularExpression::anchoredPattern(pattern)).match(text).hasMatch();
}

bool validRepo(const QString& id) {
    return matches(id, QStringLiteral("[A-Za-z0-9][A-Za-z0-9._-]*/[A-Za-z0-9][A-Za-z0-9._-]*"));
}

QString shortened(const QString& name, const QString& whole) {
    if (name.size() <= 180) {
        return name;
    }
    const auto hash = QCryptographicHash::hash(whole.toUtf8(), QCryptographicHash::Sha256);
    return name.left(160) + u'-' + QString::fromLatin1(hash.toHex().left(12));
}

QString myModelsPath(const QString& dataDir) {
    return dataDir + QStringLiteral("/my_models.json");
}

bool writeMyModels(const QString& dataDir, const QList<ModelInfo>& models) {
    QJsonArray array;
    for (const ModelInfo& m : models) {
        array.append(QJsonObject{{"id", m.id},
                                 {"name", m.name},
                                 {"repo", m.repo},
                                 {"revision", m.revision},
                                 {"path", m.path},
                                 {"file", m.file},
                                 {"sha256", m.sha256},
                                 {"license", m.license},
                                 {"approx_bytes", double(m.approxBytes)},
                                 {"context_bytes", double(m.contextBytes)}});
    }
    QDir().mkpath(dataDir);
    QSaveFile file(myModelsPath(dataDir));
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(QJsonDocument(QJsonObject{{"models", array}}).toJson());
    return file.commit();
}

}  // namespace

QList<HubRepo> parseHubSearch(const QByteArray& json, QString* error) {
    const auto document = QJsonDocument::fromJson(json);
    if (!document.isArray()) {
        *error = QStringLiteral("Hugging Face sent an answer that could not be read");
        return {};
    }
    QList<HubRepo> repos;
    for (const auto& value : document.array()) {
        const QJsonObject o = value.toObject();
        const QString id = o["id"].toString();
        if (validRepo(id)) {
            repos.append({id, static_cast<qint64>(o["downloads"].toDouble()),
                          static_cast<qint64>(o["likes"].toDouble())});
        }
    }
    return repos;
}

HubFiles parseHubRepo(const QString& repo, const QByteArray& json, const QUrl& base,
                      QString* error) {
    HubFiles result;
    result.repo = repo;
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const QString revision = o["sha"].toString();
    if (!validRepo(repo) || !matches(revision, QStringLiteral("[0-9a-f]{40}"))) {
        *error = QStringLiteral("Hugging Face sent an answer that could not be read");
        return result;
    }
    // false, or the kind of approval needed
    result.gated = o["gated"].isString() || o["gated"].toBool();
    result.license = o["cardData"].toObject()["license"].toString();
    if (result.license.isEmpty()) {
        for (const auto& tag : o["tags"].toArray()) {
            if (tag.toString().startsWith(QStringLiteral("license:"))) {
                result.license = tag.toString().mid(8);
            }
        }
    }
    if (result.license.isEmpty()) {
        result.license = QStringLiteral("not stated");
    }
    const QString chatTemplate = o["gguf"].toObject()["chat_template"].toString();
    result.knowsTemplate = !chatTemplate.isEmpty();
    result.tools = chatTemplate.contains(QStringLiteral("tool"));

    const QString owner = repo.section(u'/', 0, 0);
    const QString name = repo.section(u'/', 1);
    for (const auto& value : o["siblings"].toArray()) {
        const QJsonObject sibling = value.toObject();
        const QString path = sibling["rfilename"].toString();
        if (!path.endsWith(QStringLiteral(".gguf")) ||
            !matches(path, QStringLiteral("[A-Za-z0-9._-]+(/[A-Za-z0-9._-]+)*")) ||
            path.split(u'/').contains(QStringLiteral(".."))) {
            continue;
        }
        const QString file = path.section(u'/', -1);
        if (file.startsWith(QStringLiteral("mmproj"), Qt::CaseInsensitive)) {
            continue;  // the image part of a vision model, not a model
        }
        if (matches(file, QStringLiteral(".*-\\d{5}-of-\\d{5}\\.gguf"))) {
            ++result.splitSkipped;
            continue;
        }
        const QJsonObject lfs = sibling["lfs"].toObject();
        ModelInfo m;
        m.sha256 = lfs["sha256"].toString();
        m.approxBytes = static_cast<quint64>(lfs["size"].toDouble(sibling["size"].toDouble()));
        if (!matches(m.sha256, QStringLiteral("[0-9a-f]{64}")) || m.approxBytes == 0) {
            continue;  // without a checksum the download could not be verified
        }
        const QString whole = owner + "__" + name + "__" + QString(path).replace(u'/', "__");
        m.id = shortened(whole.chopped(5), whole);
        m.file = m.id + QStringLiteral(".gguf");
        m.name = QStringLiteral("%1 (%2)").arg(name, file.chopped(5));
        m.repo = repo;
        m.revision = revision;
        m.path = path;
        m.license = result.license;
        m.contextBytes = std::clamp<quint64>(m.approxBytes / 3, 400'000'000ULL, 1'500'000'000ULL);
        m.url = base;
        m.url.setPath(QStringLiteral("/%1/resolve/%2/%3").arg(repo, revision, path));
        result.files.append(m);
    }
    std::sort(result.files.begin(), result.files.end(),
              [](const ModelInfo& a, const ModelInfo& b) { return a.approxBytes < b.approxBytes; });
    return result;
}

Fit rateModel(const ModelInfo& model, const HardwareProfile& hardware, bool vulkan) {
    if (model.approxBytes + kGiB > hardware.diskFreeBytes) {
        return Fit::NoDisk;
    }
    const auto options = fitModels({model}, hardware, vulkan);
    if (options.isEmpty()) {
        return Fit::NoMemory;
    }
    if (options.first().onGpu) {
        return Fit::Gpu;
    }
    return model.approxBytes > kSlowOnCpu ? Fit::Slow : Fit::Good;
}

QString fitText(Fit fit) {
    switch (fit) {
    case Fit::Gpu:
        return QStringLiteral("Runs on your graphics card");
    case Fit::Good:
        return QStringLiteral("Fits (runs on the CPU)");
    case Fit::Slow:
        return QStringLiteral("Fits, but will be slow");
    case Fit::NoMemory:
        return QStringLiteral("Too large for your memory");
    case Fit::NoDisk:
        return QStringLiteral("Not enough disk space");
    }
    return {};
}

int suggestedFile(const QList<ModelInfo>& files, const HardwareProfile& hardware, bool vulkan) {
    // Q4_K_M is the usual balance of size and quality; otherwise the largest comfortable file.
    int best = -1;
    bool bestIsUsual = false;
    Fit bestFit = Fit::NoMemory;
    for (int i = 0; i < files.size(); ++i) {
        const Fit fit = rateModel(files[i], hardware, vulkan);
        if (fit == Fit::NoMemory || fit == Fit::NoDisk) {
            continue;
        }
        const bool usual = files[i].path.contains(QStringLiteral("q4_k_m"), Qt::CaseInsensitive);
        const bool better = best < 0 || (fit != Fit::Slow && bestFit == Fit::Slow) ||
                            (usual && !bestIsUsual && (fit != Fit::Slow || bestFit == Fit::Slow)) ||
                            (!bestIsUsual && fit != Fit::Slow);
        if (better) {
            best = i;
            bestIsUsual = usual;
            bestFit = fit;
        }
    }
    return best;
}

QList<ModelInfo> loadMyModels(const QString& dataDir) {
    QFile file(myModelsPath(dataDir));
    QString error;
    return file.open(QIODevice::ReadOnly) ? parseModels(file.readAll(), &error)
                                          : QList<ModelInfo>();
}

bool saveMyModel(const QString& dataDir, const ModelInfo& model) {
    QList<ModelInfo> models = loadMyModels(dataDir);
    models.removeIf([&](const ModelInfo& m) { return m.id == model.id; });
    models.append(model);
    return writeMyModels(dataDir, models);
}

bool forgetMyModel(const QString& dataDir, const QString& id) {
    QList<ModelInfo> models = loadMyModels(dataDir);
    models.removeIf([&](const ModelInfo& m) { return m.id == id; });
    return writeMyModels(dataDir, models);
}

HubClient::HubClient(const QUrl& base, QObject* parent) : QObject(parent), base_(base) {}

QNetworkReply* HubClient::get(const QUrl& url) {
    QNetworkRequest request(url);
    request.setTransferTimeout(30000);
    request.setRawHeader("User-Agent", "ForgeStudio");
    return network_.get(request);
}

void HubClient::search(const QString& text) {
    if (searching_ != nullptr) {
        searching_->disconnect(this);
        searching_->abort();
        searching_->deleteLater();
    }
    QUrl url = base_;
    url.setPath(QStringLiteral("/api/models"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("filter"), QStringLiteral("gguf"));
    query.addQueryItem(QStringLiteral("sort"), QStringLiteral("downloads"));
    query.addQueryItem(QStringLiteral("limit"), QStringLiteral("50"));
    if (!text.trimmed().isEmpty()) {
        query.addQueryItem(QStringLiteral("search"),
                           QString::fromLatin1(QUrl::toPercentEncoding(text.trimmed())));
    }
    url.setQuery(query);
    searching_ = get(url);
    connect(searching_, &QNetworkReply::finished, this, [this] {
        QNetworkReply* reply = std::exchange(searching_, nullptr);
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit failed(QStringLiteral("Cannot reach Hugging Face: %1").arg(reply->errorString()));
            return;
        }
        QString error;
        const auto repos = parseHubSearch(reply->readAll(), &error);
        error.isEmpty() ? emit found(repos) : emit failed(error);
    });
}

void HubClient::open(const QString& repo) {
    if (opening_ != nullptr) {
        opening_->disconnect(this);
        opening_->abort();
        opening_->deleteLater();
        opening_ = nullptr;
    }
    if (!validRepo(repo)) {
        return;
    }
    QUrl url = base_;
    url.setPath(QStringLiteral("/api/models/") + repo);
    url.setQuery(QStringLiteral("blobs=true"));
    opening_ = get(url);
    connect(opening_, &QNetworkReply::finished, this, [this, repo] {
        QNetworkReply* reply = std::exchange(opening_, nullptr);
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit failed(QStringLiteral("Cannot reach Hugging Face: %1").arg(reply->errorString()));
            return;
        }
        QString error;
        const auto files = parseHubRepo(repo, reply->readAll(), base_, &error);
        error.isEmpty() ? emit opened(files) : emit failed(error);
    });
}

}  // namespace forgestudio
