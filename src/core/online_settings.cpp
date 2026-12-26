#include "core/online_settings.hpp"

#include "core/endpoint.hpp"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace forgestudio {

OnlineSettings::OnlineSettings(QString dir) : dir_(std::move(dir)) {
    if (dir_.isEmpty()) {
        dir_ = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    }
}

OnlineSettings::Saved OnlineSettings::load() const {
    Saved saved;
    QFile file(QDir(dir_).filePath(QStringLiteral("online.json")));
    if (!file.open(QIODevice::ReadOnly)) {
        return saved;
    }
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    saved.provider = json["provider"].toString();
    saved.model = json["model"].toString();
    saved.customUrl = json["custom_url"].toString();
    for (const QJsonValue& id : json["consented"].toArray()) {
        if (findProvider(id.toString()) != nullptr) {
            saved.consented << id.toString();
        }
    }
    return saved;
}

bool OnlineSettings::save(const Saved& saved) const {
    if (!QDir().mkpath(dir_)) {
        return false;
    }
    QSaveFile file(QDir(dir_).filePath(QStringLiteral("online.json")));
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QJsonObject json{{"provider", saved.provider},
                           {"model", saved.model},
                           {"custom_url", saved.customUrl},
                           {"consented", QJsonArray::fromStringList(saved.consented)}};
    file.write(QJsonDocument(json).toJson());
    return file.commit();
}

// Only known provider ids are used, so a provider name can never reach outside the folder.
QString OnlineSettings::keyPath(const QString& provider) const {
    if (findProvider(provider) == nullptr) {
        return {};
    }
    return QDir(dir_).filePath(QStringLiteral("keys/%1.key").arg(provider));
}

QByteArray OnlineSettings::key(const QString& provider) const {
    const QString path = keyPath(provider);
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll().trimmed();
}

bool OnlineSettings::saveKey(const QString& provider, const QByteArray& key) const {
    const QString path = keyPath(provider);
    if (path.isEmpty() || key.isEmpty()) {
        return false;
    }
    const QString folder = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(folder)) {
        return false;
    }
    QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    // Restrict the file while it is still empty, then write the key.
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    return file.write(key) == key.size() && file.flush();
}

void OnlineSettings::forgetKey(const QString& provider) const {
    const QString path = keyPath(provider);
    if (!path.isEmpty()) {
        QFile::remove(path);
    }
}

}  // namespace forgestudio
