#include "core/manifest.hpp"

#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

namespace forgestudio {

QJsonObject readManifest(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool updateManifest(const QString& path, const QJsonObject& changes) {
    QJsonObject object = readManifest(path);
    for (auto it = changes.begin(); it != changes.end(); ++it) {
        object.insert(it.key(), it.value());
    }
    object.insert(QStringLiteral("schema"), 1);
    QSaveFile file(path);
    const QByteArray data = QJsonDocument(object).toJson();
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

}  // namespace forgestudio
