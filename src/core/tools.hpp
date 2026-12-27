#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include "core/workspace.hpp"

namespace forgestudio {

constexpr int kMaxToolOutput = 6000;  // characters; the model's context is small

// One parsed and validated tool call.
struct ToolCall {
    QString name;
    QString path;
    QString content;  // write_file
    QString oldText;  // patch_file
    QString newText;  // patch_file
    QString query;    // search_files
    int startLine = 1;
    QJsonObject arguments;  // of the program tools

    bool runsProgram() const {
        return name == "run_build" || name == "blender" || name == "vscode";
    }
    bool changesFiles() const { return name == "write_file" || name == "patch_file"; }
};

QJsonArray toolSchemas();

// False for unknown tools, malformed JSON and missing or mistyped arguments.
bool parseToolCall(const QString& name, const QString& arguments, ToolCall* call, QString* error);

// What a change would do, without doing it.
bool previewChange(const Workspace& workspace, const ToolCall& call, QString* before,
                   QString* after, QString* error);

// Runs a tool and returns the text for the model; `ok` is false on failure.
QString runTool(Workspace& workspace, const ToolCall& call, bool* ok);

}  // namespace forgestudio
