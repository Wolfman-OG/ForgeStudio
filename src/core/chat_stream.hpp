#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QString>

namespace forgestudio {

// Assembles a streamed /v1/chat/completions reply (server-sent events).
class ChatStream {
public:
    // Returns the new visible text in this chunk; chunks may split lines anywhere.
    QString feed(const QByteArray& chunk);

    bool done() const { return done_; }
    QString content() const { return content_; }
    QString finishReason() const { return finishReason_; }
    QString error() const { return error_; }
    // Tool calls in the shape the API expects back in an assistant message.
    QJsonArray toolCalls() const;
    // Opaque data some providers need returned with the assistant message.
    QJsonArray reasoningDetails() const { return reasoning_; }
    bool hasToolCalls() const { return !calls_.isEmpty(); }
    // How much of the request llama-server has read, 0-100; -1 if it has not said.
    int promptPercent() const { return percent_; }

private:
    struct Call {
        QString id;
        QString name;
        QString arguments;
        QJsonObject extra;  // Gemini thought signatures arrive here
    };
    void line(const QByteArray& line, QString* text);

    QByteArray buffer_;
    QString content_;
    QString finishReason_;
    QString error_;
    QMap<int, Call> calls_;
    bool done_ = false;
    int percent_ = -1;
    QJsonArray reasoning_;
};

}  // namespace forgestudio
