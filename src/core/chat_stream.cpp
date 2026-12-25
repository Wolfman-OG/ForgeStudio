#include "core/chat_stream.hpp"

#include <QJsonDocument>
#include <QJsonObject>

namespace forgestudio {

QString ChatStream::feed(const QByteArray& chunk) {
    QString text;
    buffer_ += chunk;
    qsizetype end = 0;
    while ((end = buffer_.indexOf('\n')) >= 0) {
        line(buffer_.left(end).trimmed(), &text);
        buffer_.remove(0, end + 1);
    }
    return text;
}

void ChatStream::line(const QByteArray& line, QString* text) {
    if (!line.startsWith("data:")) {
        return;  // blank lines and comments
    }
    const QByteArray data = line.mid(5).trimmed();
    if (data == "[DONE]") {
        done_ = true;
        return;
    }
    const QJsonObject object = QJsonDocument::fromJson(data).object();
    if (object.isEmpty()) {
        error_ = QStringLiteral("The server sent an unreadable reply");
        return;
    }
    if (object.contains("error")) {
        error_ = object["error"].toObject()["message"].toString("The server reported an error");
        return;
    }
    const QJsonObject choice = object["choices"].toArray().first().toObject();
    if (choice["finish_reason"].isString()) {
        finishReason_ = choice["finish_reason"].toString();
    }
    const QJsonObject delta = choice["delta"].toObject();
    const QString piece = delta["content"].toString();
    content_ += piece;
    *text += piece;
    for (const auto& value : delta["tool_calls"].toArray()) {
        const QJsonObject part = value.toObject();
        const QJsonObject function = part["function"].toObject();
        Call& call = calls_[part["index"].toInt()];
        if (!part["id"].toString().isEmpty()) {
            call.id = part["id"].toString();
        }
        if (!function["name"].toString().isEmpty()) {
            call.name = function["name"].toString();
        }
        call.arguments += function["arguments"].toString();
    }
}

QJsonArray ChatStream::toolCalls() const {
    QJsonArray calls;
    int number = 0;
    for (const Call& call : calls_) {
        const QString id =
            call.id.isEmpty() ? QStringLiteral("call_%1").arg(number) : call.id;
        ++number;
        calls.append(QJsonObject{
            {"id", id},
            {"type", "function"},
            {"function", QJsonObject{{"name", call.name}, {"arguments", call.arguments}}}});
    }
    return calls;
}

}  // namespace forgestudio
