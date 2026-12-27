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
    const QJsonObject progress = object["prompt_progress"].toObject();
    if (progress["total"].toDouble() > 0) {
        percent_ = static_cast<int>(100 * progress["processed"].toDouble() /
                                    progress["total"].toDouble());
    }
    const QJsonObject choice = object["choices"].toArray().first().toObject();
    if (choice["finish_reason"].isString()) {
        finishReason_ = choice["finish_reason"].toString();
    }
    const QJsonObject delta = choice["delta"].toObject();
    const QString piece = delta["content"].toString();
    content_ += piece;
    *text += piece;
    for (const auto& value : delta["reasoning_details"].toArray()) {
        reasoning_.append(value);
    }
    for (const auto& value : delta["tool_calls"].toArray()) {
        const QJsonObject part = value.toObject();
        const QJsonObject function = part["function"].toObject();
        // Some providers omit "index"; a new id then means a new call.
        int index = part["index"].toInt();
        if (!part.contains("index") && !calls_.isEmpty()) {
            const QString id = part["id"].toString();
            index = calls_.lastKey() + (!id.isEmpty() && id != calls_.last().id ? 1 : 0);
        }
        Call& call = calls_[index];
        if (part["extra_content"].isObject()) {
            call.extra = part["extra_content"].toObject();
        }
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
        QJsonObject entry{
            {"id", id},
            {"type", "function"},
            {"function", QJsonObject{{"name", call.name}, {"arguments", call.arguments}}}};
        if (!call.extra.isEmpty()) {
            entry.insert("extra_content", call.extra);
        }
        calls.append(entry);
    }
    return calls;
}

}  // namespace forgestudio
