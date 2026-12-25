#pragma once

#include <QByteArray>
#include <QJsonArray>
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

private:
    struct Call {
        QString id;
        QString name;
        QString arguments;
    };
    void line(const QByteArray& line, QString* text);

    QByteArray buffer_;
    QString content_;
    QString finishReason_;
    QString error_;
    QMap<int, Call> calls_;
    bool done_ = false;
};

}  // namespace forgestudio
