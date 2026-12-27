#pragma once

#include <QString>

namespace forgestudio {

// Preferences kept in settings.json in the data folder.
struct Settings {
    QString theme = QStringLiteral("system");  // system, light or dark
    QString blender;  // empty: find it automatically
    QString code;     // VS Code; empty: find it automatically
};

Settings loadSettings(const QString& dataDir);
bool saveSettings(const QString& dataDir, const Settings& settings);

}  // namespace forgestudio
