#include "core/mcp_tools.hpp"

#include <QString>

namespace forgestudio {
namespace {

// Drops JSON Schema notes that some providers reject. Names of parameters are left alone.
QJsonValue plain(const QJsonValue& value, bool names = false) {
    if (value.isArray()) {
        QJsonArray array;
        for (const auto& item : value.toArray()) {
            array.append(plain(item));
        }
        return array;
    }
    if (!value.isObject()) {
        return value;
    }
    QJsonObject object;
    const QJsonObject source = value.toObject();
    for (auto it = source.begin(); it != source.end(); ++it) {
        if (!names && (it.key() == "title" || it.key() == "$schema" || it.key() == "default" ||
                       it.key() == "additionalProperties")) {
            continue;
        }
        object.insert(it.key(), plain(it.value(), !names && (it.key() == "properties" ||
                                                             it.key() == "$defs")));
    }
    return object;
}

}  // namespace

QJsonArray mcpSchemas(const QJsonArray& tools, bool compact) {
    QJsonArray schemas;
    for (const auto& entry : tools) {
        const QJsonObject tool = entry.toObject();
        const QString name = tool["name"].toString();
        if (name.isEmpty() || name.size() > 60 || name.endsWith("_for_cli")) {
            continue;
        }
        if (compact && !(name == "execute_blender_code" || name == "get_objects_summary" ||
                         name == "get_object_detail_summary")) {
            continue;
        }
        QJsonObject parameters = plain(tool["inputSchema"]).toObject();
        if (parameters.isEmpty()) {
            parameters = {{"type", "object"}, {"properties", QJsonObject()}};
        }
        schemas.append(QJsonObject{
            {"type", "function"},
            {"function",
             QJsonObject{{"name", "mcp_" + name},
                         {"description", "Live Blender (open on screen): " +
                                             tool["description"].toString().trimmed().left(
                                                 compact ? 200 : 600)},
                         {"parameters", parameters}}}});
    }
    return schemas;
}

bool mcpReadOnly(const QJsonObject& tool) {
    const QString name = tool["name"].toString();
    return tool["annotations"].toObject()["readOnlyHint"].toBool() && !name.contains("execute") &&
           !name.contains("code") && !name.contains("render");
}

}  // namespace forgestudio
