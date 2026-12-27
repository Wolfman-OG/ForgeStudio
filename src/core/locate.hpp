#pragma once

#include <QString>
#include <QStringList>

namespace forgestudio {

// Every copy of "blender" or "code" (VS Code) that can be found: on the PATH, from Snap or
// Flatpak, unpacked from a download, or listed in the applications menu. Best first.
QStringList findAllPrograms(const QString& command);
// True for a Flatpak or Snap launcher, or a script that runs one. These cannot run inside
// another sandbox and need the desktop session.
bool isPackagedApp(const QString& path);

}  // namespace forgestudio
