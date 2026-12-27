#include "core/tools.hpp"

#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace forgestudio {
namespace {

struct Parameter {
    const char* name;
    const char* type;
    const char* description;
    bool required;
};

QJsonObject schema(const char* name, const char* description,
                   const QList<Parameter>& parameters) {
    QJsonObject properties;
    QJsonArray required;
    for (const Parameter& p : parameters) {
        properties.insert(p.name, QJsonObject{{"type", p.type}, {"description", p.description}});
        if (p.required) {
            required.append(p.name);
        }
    }
    return {{"type", "function"},
            {"function",
             QJsonObject{{"name", name},
                         {"description", description},
                         {"parameters", QJsonObject{{"type", "object"},
                                                    {"properties", properties},
                                                    {"required", required}}}}}};
}

QString limited(const QString& text, const QString& hint) {
    if (text.size() <= kMaxToolOutput) {
        return text;
    }
    return text.left(kMaxToolOutput) + QStringLiteral("\n[cut off: %1]").arg(hint);
}

QString listingText(const Listing& listing, const QString& empty) {
    QString text = listing.lines.isEmpty() ? empty : listing.lines.join('\n');
    if (listing.truncated) {
        text += QStringLiteral("\n[more results not shown]");
    }
    return limited(text, QStringLiteral("narrow the path or the search"));
}

}  // namespace

QJsonArray toolSchemas() {
    const Parameter path{"path", "string", "Path relative to the workspace folder", true};
    const Parameter folder{"path", "string", "Folder; leave out for the whole workspace", false};
    return {
        schema("read_file", "Read a text file.",
               {path, {"start_line", "integer", "First line to return, from 1", false}}),
        schema("write_file", "Create a file or replace all of its content.",
               {path, {"content", "string", "The complete new content", true}}),
        schema("patch_file", "Replace one exact piece of text in a file.",
               {path,
                {"old_text", "string", "Text that occurs exactly once", true},
                {"new_text", "string", "Replacement", true}}),
        schema("list_files", "List a folder.", {folder}),
        schema("search_files", "Find lines containing a text.",
               {{"query", "string", "Case-sensitive text", true}, folder}),
    };
}

bool parseToolCall(const QString& name, const QString& arguments, ToolCall* call, QString* error) {
    static const QStringList known{"read_file", "write_file", "patch_file", "list_files",
                                   "search_files"};
    const bool program = name == "run_build" || name == "blender" || name == "vscode";
    if (!known.contains(name) && !program) {
        *error = QStringLiteral("Unknown tool \"%1\". Available: %2").arg(name, known.join(", "));
        return false;
    }
    QJsonParseError parse{};
    const auto document = QJsonDocument::fromJson(
        arguments.trimmed().isEmpty() ? QByteArray("{}") : arguments.toUtf8(), &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) {
        *error = QStringLiteral("The arguments are not a valid JSON object");
        return false;
    }
    const QJsonObject object = document.object();
    const auto text = [&](const char* key, QString* target, bool required) {
        const auto value = object.value(QLatin1String(key));
        if (value.isUndefined() || value.isNull()) {
            if (required) {
                *error = QStringLiteral("Missing argument \"%1\"").arg(QLatin1String(key));
            }
            return !required;
        }
        if (!value.isString()) {
            *error = QStringLiteral("Argument \"%1\" must be a string").arg(QLatin1String(key));
            return false;
        }
        *target = value.toString();
        return true;
    };

    *call = {};
    call->name = name;
    if (program) {  // checked by planCommand()
        call->arguments = object;
        for (const char* key : {"action", "system", "file", "script", "output"}) {
            const QString value = object[QLatin1String(key)].toString();
            if (!value.isEmpty()) {
                call->path += (call->path.isEmpty() ? "" : " ") + value;
            }
        }
        return true;
    }
    const bool needsPath = name != "list_files" && name != "search_files";
    if (!text("path", &call->path, needsPath)) {
        return false;
    }
    if (name == "write_file") {
        return text("content", &call->content, true);
    }
    if (name == "patch_file") {
        return text("old_text", &call->oldText, true) && text("new_text", &call->newText, true);
    }
    if (name == "search_files") {
        return text("query", &call->query, true);
    }
    if (name == "read_file") {
        call->startLine = std::max(1, object.value("start_line").toInt(1));
    }
    return true;
}

bool previewChange(const Workspace& workspace, const ToolCall& call, QString* before,
                   QString* after, QString* error) {
    bool exists = false;
    if (!workspace.current(call.path, before, &exists, error)) {
        return false;
    }
    if (call.name == "write_file") {
        *after = call.content;
        return true;
    }
    const auto first = call.oldText.isEmpty() ? -1 : before->indexOf(call.oldText);
    if (!exists || first < 0 || before->indexOf(call.oldText, first + 1) >= 0) {
        *error = QStringLiteral("%1: old_text must occur exactly once").arg(call.path);
        return false;
    }
    *after = *before;
    after->replace(first, call.oldText.size(), call.newText);
    return true;
}

QString runTool(Workspace& workspace, const ToolCall& call, bool* ok) {
    QString error;
    *ok = false;
    if (call.name == "read_file") {
        QString content;
        if (!workspace.read(call.path, &content, &error)) {
            return "Error: " + error;
        }
        *ok = true;
        const QString rest = content.section('\n', call.startLine - 1);
        return limited(rest, QStringLiteral("use start_line to read further"));
    }
    if (call.name == "write_file") {
        *ok = workspace.write(call.path, call.content, &error);
        return *ok ? QStringLiteral("Wrote %1").arg(call.path) : "Error: " + error;
    }
    if (call.name == "patch_file") {
        *ok = workspace.patch(call.path, call.oldText, call.newText, &error);
        return *ok ? QStringLiteral("Changed %1").arg(call.path) : "Error: " + error;
    }
    Listing listing;
    if (call.name == "list_files") {
        *ok = workspace.list(call.path, &listing, &error);
        return *ok ? listingText(listing, QStringLiteral("(empty)")) : "Error: " + error;
    }
    *ok = workspace.search(call.query, call.path, &listing, &error);
    return *ok ? listingText(listing, QStringLiteral("(no matches)")) : "Error: " + error;
}

}  // namespace forgestudio
