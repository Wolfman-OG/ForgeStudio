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

// The path to use for `command`: `chosen` if the user set one (empty if that is not a
// program), otherwise whatever is installed. Empty if there is none.
QString findProgram(const QString& command, const QString& chosen = {});
Programs detectPrograms(const QString& blender = {}, const QString& code = {});
// Extensions the model may ask VS Code to install.
QStringList allowedExtensions();
QJsonArray programSchemas(const Programs& programs);
// Turns a tool call into a fixed command. Every file it names must be inside the workspace.
bool planCommand(const Workspace& workspace, const ToolCall& call, const Programs& programs,
                 Command* command, QString* error);
// A short background job that creates a cube and saves it in `folder`, run the same way as
// the model's Blender scripts.
Command blenderCheck(const QString& blender, const QString& folder);
// Adds a created file to assets.json in the workspace.
void recordAsset(Workspace& workspace, const Command& command);

}  // namespace forgestudio
