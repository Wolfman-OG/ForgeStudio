#pragma once

#include <QJsonObject>
#include <QString>

namespace forgestudio {

QJsonObject readManifest(const QString& path);  // empty if missing or invalid
// Merges `changes` into runtime_manifest.json, keeping the other keys.
bool updateManifest(const QString& path, const QJsonObject& changes);

}  // namespace forgestudio
