#pragma once

#include <QJsonArray>
#include <QJsonObject>

namespace forgestudio {

// An MCP server's tools in the form the chat API takes, named "mcp_<name>". The variants that
// open files in a second Blender are left out. `compact` keeps only running code and looking at
// the scene: a local model has little room for descriptions.
QJsonArray mcpSchemas(const QJsonArray& tools, bool compact);

// Whether a call may run without asking: the server calls it read-only, and it is not one that
// runs code.
bool mcpReadOnly(const QJsonObject& tool);

}  // namespace forgestudio
