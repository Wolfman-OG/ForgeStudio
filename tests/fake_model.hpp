#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>

#include <memory>

namespace {

QByteArray event(const QJsonObject& delta, const char* finish = nullptr) {
    QJsonObject choice{{"delta", delta}};
    choice.insert("finish_reason", finish ? QJsonValue(finish) : QJsonValue());
    return "data: " +
           QJsonDocument(QJsonObject{{"choices", QJsonArray{choice}}}).toJson(QJsonDocument::Compact) +
           "\n\n";
}

QByteArray say(const QString& text) {
    return event({{"content", text}}) + event({}, "stop") + "data: [DONE]\n\n";
}

QByteArray call(const QString& name, const QString& arguments) {
    const auto part = [](const QJsonObject& function, bool first) {
        QJsonObject c{{"index", 0}, {"function", function}};
        if (first) {
            c.insert("id", "id1");
        }
        return event({{"tool_calls", QJsonArray{c}}});
    };
    const int half = arguments.size() / 2;  // arguments arrive in pieces
    return part({{"name", name}, {"arguments", arguments.left(half)}}, true) +
           part({{"arguments", arguments.mid(half)}}, false) + event({}, "tool_calls") +
           "data: [DONE]\n\n";
}

// Answers each request with the next scripted reply and records what was asked.
class FakeModel : public QTcpServer {
public:
    QList<QByteArray> replies;
    QList<QJsonObject> requests;
    QList<QByteArray> heads;
    QByteArray status = "200 OK";
    bool silent = false;
    QList<QJsonObject> warmUps;  // answered apart from the script
    bool holdWarmUp = false;
    QTcpSocket* held = nullptr;

    static void send(QTcpSocket* socket, const QByteArray& status, const QByteArray& body) {
        socket->write("HTTP/1.1 " + status +
                      "\r\nContent-Type: text/event-stream\r\nContent-Length: " +
                      QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        socket->disconnectFromHost();
    }

    FakeModel() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* socket = nextPendingConnection();
            auto buffer = std::make_shared<QByteArray>();
            connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
                *buffer += socket->readAll();
                const auto head = buffer->indexOf("\r\n\r\n");
                if (head < 0) {
                    return;
                }
                const auto at = buffer->toLower().indexOf("content-length:");
                const int length =
                    buffer->mid(at + 15, buffer->indexOf('\r', at) - at - 15).trimmed().toInt();
                if (buffer->size() < head + 4 + length) {
                    return;
                }
                const QByteArray top = buffer->left(head);
                const QJsonObject request =
                    QJsonDocument::fromJson(buffer->mid(head + 4, length)).object();
                buffer->clear();
                if (request["max_tokens"].toInt() == 1) {
                    warmUps << request;
                    if (holdWarmUp) {
                        held = socket;
                    } else {
                        send(socket, "200 OK", say("."));
                    }
                    return;
                }
                heads << top;
                requests << request;
                if (silent) {
                    return;
                }
                send(socket, status, replies.size() > 1 ? replies.takeFirst() : replies.value(0));
            });
        });
    }
    QUrl url() const {
        return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(serverPort()));
    }
};

}  // namespace

