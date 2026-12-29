#include "core/mcp_client.hpp"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QStandardPaths>

#ifndef Q_OS_WIN
#include <unistd.h>

#include <csignal>
#endif

namespace forgestudio {
namespace {

constexpr qsizetype kMaxLine = 32 * 1024 * 1024;  // screenshots arrive as one long line

// Programs started from a desktop menu often lack the folders uv installs itself into.
QString locate(const QString& program) {
    if (QDir::isAbsolutePath(program)) {
        return program;
    }
    const QString found = QStandardPaths::findExecutable(program);
    if (!found.isEmpty()) {
        return found;
    }
    const QString home = QDir::homePath();
    return QStandardPaths::findExecutable(
        program, {home + "/.local/bin", home + "/.cargo/bin", "/opt/homebrew/bin",
                  "/usr/local/bin"});
}

}  // namespace

McpClient::McpClient(QObject* parent) : QObject(parent) {
    startTimer_.setSingleShot(true);
    callTimer_.setSingleShot(true);
    connect(&startTimer_, &QTimer::timeout, this, [this] {
        fail(QStringLiteral("The server did not answer in time"));
    });
    connect(&callTimer_, &QTimer::timeout, this, [this] {
        cancel();
        emit called(false, QStringLiteral("Blender did not answer in time"), {});
    });
    connect(&process_, &QProcess::started, this, [this] { job_.add(process_); });
    connect(&process_, &QProcess::readyReadStandardOutput, this, &McpClient::read);
    connect(&process_, &QProcess::readyReadStandardError, this, [this] {
        errors_ = (errors_ + process_.readAllStandardError()).right(2000);
    });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            fail(QStringLiteral("Could not start %1").arg(process_.program()));
        }
    });
    connect(&process_, &QProcess::finished, this,
            [this] { fail(QStringLiteral("The server stopped")); });
#ifndef Q_OS_WIN
    // Its own process group: "uv run" starts the server as a child of its own.
    process_.setChildProcessModifier([] { setpgid(0, 0); });
#endif
}

McpClient::~McpClient() { stop(); }

void McpClient::start(const QString& command) {
    stop();
    QStringList arguments = QProcess::splitCommand(command);
    if (arguments.isEmpty()) {
        return;
    }
    const QString name = arguments.takeFirst();
    const QString program = locate(name);
    if (program.isEmpty()) {
        emit failed(QStringLiteral("\"%1\" was not found on this computer").arg(name));
        return;
    }
    process_.start(program, arguments);
    if (process_.state() == QProcess::NotRunning) {
        return;  // errorOccurred has reported it
    }
    group_ = process_.processId();
    initialize_ = request(
        QStringLiteral("initialize"),
        {{"protocolVersion", "2025-06-18"},
         {"capabilities", QJsonObject()},
         {"clientInfo", QJsonObject{{"name", "ForgeStudio"}, {"version", "1"}}}});
    startTimer_.start(120 * 1000);  // the first "uv run" may have to download packages
}

void McpClient::stop() {
    startTimer_.stop();
    callTimer_.stop();
    ready_ = false;
    tools_ = {};
    call_ = initialize_ = list_ = 0;
    buffer_.clear();
    errors_.clear();
    if (process_.state() != QProcess::NotRunning) {
        const bool blocked = process_.blockSignals(true);
        process_.closeWriteChannel();  // asks an MCP server to leave
        process_.waitForFinished(1000);
#ifdef Q_OS_WIN
        job_.kill();
#else
        if (group_ > 0) {
            ::kill(-static_cast<pid_t>(group_), SIGKILL);
        }
#endif
        process_.kill();
        process_.waitForFinished(2000);
        process_.blockSignals(blocked);
    }
    group_ = 0;
}

QJsonObject McpClient::tool(const QString& name) const {
    for (const auto& entry : tools_) {
        if (entry.toObject()["name"].toString() == name) {
            return entry.toObject();
        }
    }
    return {};
}

void McpClient::call(const QString& name, const QJsonObject& arguments, int timeoutMs) {
    if (!ready_) {
        emit called(false, QStringLiteral("Blender's MCP server is not running"), {});
        return;
    }
    call_ = request(QStringLiteral("tools/call"), {{"name", name}, {"arguments", arguments}});
    callTimer_.start(timeoutMs);
}

void McpClient::cancel() {
    callTimer_.stop();
    if (call_ != 0) {
        write({{"jsonrpc", "2.0"},
               {"method", "notifications/cancelled"},
               {"params", QJsonObject{{"requestId", call_}}}});
        call_ = 0;
    }
}

int McpClient::request(const QString& method, const QJsonObject& params) {
    write({{"jsonrpc", "2.0"}, {"id", ++nextId_}, {"method", method}, {"params", params}});
    return nextId_;
}

void McpClient::write(const QJsonObject& message) {
    process_.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
}

void McpClient::read() {
    buffer_ += process_.readAllStandardOutput();
    for (auto end = buffer_.indexOf('\n'); end >= 0; end = buffer_.indexOf('\n')) {
        const QByteArray line = buffer_.left(end);
        buffer_.remove(0, end + 1);
        const auto document = QJsonDocument::fromJson(line);
        if (document.isObject()) {  // anything else is stray printing
            handle(document.object());
        }
    }
    if (buffer_.size() > kMaxLine) {
        fail(QStringLiteral("The server sent too much at once"));
    }
}

void McpClient::handle(const QJsonObject& message) {
    if (message.contains("method")) {
        if (message.contains("id")) {  // the server asks us something
            QJsonObject reply{{"jsonrpc", "2.0"}, {"id", message["id"]}};
            if (message["method"].toString() == "ping") {
                reply.insert("result", QJsonObject());
            } else {
                reply.insert("error", QJsonObject{{"code", -32601}, {"message", "not supported"}});
            }
            write(reply);
        }
        return;
    }
    const int id = message["id"].toInt();
    const QJsonObject result = message["result"].toObject();
    const QString error = message["error"].toObject()["message"].toString();
    if (id != 0 && id == call_) {
        call_ = 0;
        callTimer_.stop();
        if (message.contains("error")) {
            emit called(false, error, {});
        } else {
            give(result);
        }
        return;
    }
    if (id == 0 || (id != initialize_ && id != list_)) {
        return;
    }
    if (message.contains("error")) {
        fail(error);
        return;
    }
    if (id == initialize_) {
        initialize_ = 0;
        write({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}});
        list_ = request(QStringLiteral("tools/list"), {});
        return;
    }
    for (const auto& entry : result["tools"].toArray()) {
        tools_.append(entry);
    }
    const QString cursor = result["nextCursor"].toString();
    if (!cursor.isEmpty() && tools_.size() < 500) {
        list_ = request(QStringLiteral("tools/list"), {{"cursor", cursor}});
        return;
    }
    list_ = 0;
    startTimer_.stop();
    ready_ = true;
    emit readyChanged();
}

void McpClient::give(const QJsonObject& result) {
    QStringList text;
    QString image;
    for (const auto& entry : result["content"].toArray()) {
        const QJsonObject part = entry.toObject();
        if (part["type"].toString() == "text") {
            text << part["text"].toString();
        } else if (part["type"].toString() == "image") {
            const bool jpeg = part["mimeType"].toString() == "image/jpeg";
            QFile file(images_.filePath(
                QStringLiteral("blender-%1.%2").arg(++imageCount_).arg(jpeg ? "jpg" : "png")));
            if (file.open(QIODevice::WriteOnly)) {
                file.write(QByteArray::fromBase64(part["data"].toString().toLatin1()));
                image = file.fileName();
                text << QStringLiteral("[An image was shown to the user. You cannot see it.]");
            }
        }
    }
    emit called(!result["isError"].toBool(), text.join('\n'), image);
}

void McpClient::fail(const QString& why) {
    const bool calling = call_ != 0;
    const QString said = QString::fromUtf8(errors_).trimmed();
    stop();
    const QString full = said.isEmpty() ? why : why + ". It said:\n" + said.right(900);
    emit failed(full);
    if (calling) {
        emit called(false, full, {});
    }
}

}  // namespace forgestudio
