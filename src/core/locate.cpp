#include "core/locate.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

namespace forgestudio {
namespace {

bool runnable(const QString& path) {
    const QFileInfo info(path);
    return info.isAbsolute() && info.isFile() && info.isExecutable();
}

void add(QStringList& found, const QString& path) {
    if (!path.isEmpty() && runnable(path) && !found.contains(path)) {
        found << path;
    }
}

// Folders matching `pattern` under `parent`, newest name first (for blender-4.2 and the like).
QStringList folders(const QString& parent, const QString& pattern) {
    QStringList paths;
    for (const QFileInfo& info : QDir(parent).entryInfoList(
             {pattern}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed)) {
        paths << info.absoluteFilePath();
    }
    return paths;
}

// The program named by an applications-menu entry, for copies installed any other way.
void addFromMenu(QStringList& found, const QString& command) {
    const bool blender = command == QStringLiteral("blender");
    for (const QString& folder :
         QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
        for (const QFileInfo& entry :
             QDir(folder).entryInfoList({QStringLiteral("*.desktop")}, QDir::Files)) {
            QFile file(entry.absoluteFilePath());
            if (entry.size() > 100000 || !file.open(QIODevice::ReadOnly)) {
                continue;
            }
            QString name;
            QString exec;
            bool main = false;
            for (const QString& line : QString::fromUtf8(file.readAll()).split(u'\n')) {
                if (line.startsWith(u'[')) {
                    main = line.trimmed() == QStringLiteral("[Desktop Entry]");
                } else if (main && line.startsWith(QStringLiteral("Name="))) {
                    name = line.mid(5).trimmed();
                } else if (main && line.startsWith(QStringLiteral("Exec="))) {
                    exec = line.mid(5).trimmed();
                }
            }
            const bool wanted =
                blender ? name == QStringLiteral("Blender") || name.startsWith("Blender ")
                        : name.startsWith(QStringLiteral("Visual Studio Code")) ||
                              name == QStringLiteral("VSCodium");
            const QStringList parts = QProcess::splitCommand(exec);
            if (!wanted || parts.isEmpty()) {
                continue;
            }
            // A launcher such as flatpak or env would need its other arguments too.
            const QString program = QFileInfo(parts.first()).fileName();
            if (program != "flatpak" && program != "env" && program != "sh" &&
                program != "bash" && program != "snap") {
                add(found, parts.first());
            }
        }
    }
}

}  // namespace

QStringList findAllPrograms(const QString& command) {
    const bool blender = command == QStringLiteral("blender");
    const bool code = command == QStringLiteral("code");
    const QStringList names =
        code ? QStringList{"code", "code-insiders", "codium"} : QStringList{command};
    QStringList found;
    for (const QString& name : names) {
        add(found, QStandardPaths::findExecutable(name));
        // Desktop launchers may not have /snap/bin on the path.
        add(found, QStandardPaths::findExecutable(name, {"/snap/bin"}));
    }
    if (!blender && !code) {
        return found;
    }
    const QString home = QDir::homePath();
    const QStringList ids =
        blender ? QStringList{"org.blender.Blender"}
                : QStringList{"com.visualstudio.code", "com.vscodium.codium"};
    for (const QString& id : ids) {
        add(found, home + "/.local/share/flatpak/exports/bin/" + id);
        add(found, "/var/lib/flatpak/exports/bin/" + id);
    }
    for (const QString& parent : {QStringLiteral("/opt"), home, home + "/Applications",
                                  home + "/Downloads", home + "/.local/opt"}) {
        if (blender) {
            for (const QString& folder : folders(parent, QStringLiteral("blender*"))) {
                add(found, folder + "/blender");
            }
        } else {
            for (const QString& folder : folders(parent, QStringLiteral("VSCode*"))) {
                add(found, folder + "/bin/code");
            }
        }
    }
    if (code) {
        add(found, "/usr/share/code/bin/code");
    }
    addFromMenu(found, command);
    return found;
}

bool isPackagedApp(const QString& path) {
    if (path.startsWith("/snap/") || path.contains("/flatpak/exports/")) {
        return true;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray start = file.read(4096);
    return start.startsWith("#!") && start.contains("flatpak run");
}

}  // namespace forgestudio
