#include "core/settings.hpp"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace forgestudio {

Settings loadSettings(const QString& dataDir) {
    QFile file(dataDir + QStringLiteral("/settings.json"));
    Settings settings;
    if (!file.open(QIODevice::ReadOnly)) {
        return settings;
    }
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    const QString theme = json["theme"].toString();
    if (theme == QStringLiteral("light") || theme == QStringLiteral("dark")) {
        settings.theme = theme;
    }
    settings.blender = json["blender"].toString();
    settings.code = json["code"].toString();
    settings.blenderMcp = json["blender_mcp"].toString();
    return settings;
}

bool saveSettings(const QString& dataDir, const Settings& settings) {
    QDir().mkpath(dataDir);
    QSaveFile file(dataDir + QStringLiteral("/settings.json"));
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(QJsonDocument(QJsonObject{{"theme", settings.theme},
                                         {"blender", settings.blender},
                                         {"code", settings.code},
                                         {"blender_mcp", settings.blenderMcp}})
                   .toJson());
    return file.commit();
}

}  // namespace forgestudio
