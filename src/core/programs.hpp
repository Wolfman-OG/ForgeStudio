#pragma once

#include <QJsonArray>
#include <QString>

#include "core/runner.hpp"
#include "core/tools.hpp"

namespace forgestudio {

// The programs the model may ask to run. An empty path means not installed.
struct Programs {
    QString cmake, ctest, make, dotnet, npm, python, blender, code, bwrap;
    bool pytest = false;
    bool any() const {
        return !(cmake + make + dotnet + npm + python + blender + code).isEmpty();
    }
};

Programs detectPrograms();
// Extensions the model may ask VS Code to install.
QStringList allowedExtensions();
QJsonArray programSchemas(const Programs& programs);
// Turns a tool call into a fixed command. Every file it names must be inside the workspace.
bool planCommand(const Workspace& workspace, const ToolCall& call, const Programs& programs,
                 Command* command, QString* error);
// Adds a created file to assets.json in the workspace.
void recordAsset(Workspace& workspace, const Command& command);

}  // namespace forgestudio
