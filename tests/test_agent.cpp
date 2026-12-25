#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include "core/agent.hpp"

using namespace forgestudio;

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
    QByteArray status = "200 OK";
    bool silent = false;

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
                requests << QJsonDocument::fromJson(buffer->mid(head + 4, length)).object();
                buffer->clear();
                if (silent) {
                    return;
                }
                const QByteArray body =
                    replies.size() > 1 ? replies.takeFirst() : replies.value(0);
                socket->write("HTTP/1.1 " + status +
                              "\r\nContent-Type: text/event-stream\r\nContent-Length: " +
                              QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" +
                              body);
                socket->disconnectFromHost();
            });
        });
    }
    QUrl url() const {
        return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(serverPort()));
    }
};

}  // namespace

class AgentTest : public QObject {
    Q_OBJECT
    QTemporaryDir dir_;

    QByteArray file(const QString& name) {
        QFile f(dir_.filePath(name));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
    }
    static QString toolMessage(const Agent& agent, int index) {
        int seen = 0;
        for (const auto& m : agent.history()) {
            if (m.toObject()["role"] == "tool" && seen++ == index) {
                return m.toObject()["content"].toString();
            }
        }
        return {};
    }

private slots:
    void init() {
        QFile f(dir_.filePath("a.txt"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("colour = red\n");
    }
    void streamSplitAnywhere() {
        const QByteArray bytes = call("read_file", "{\"path\":\"a.txt\"}");
        ChatStream stream;
        for (char c : bytes) {
            stream.feed(QByteArray(1, c));
        }
        QVERIFY(stream.done());
        const auto f = stream.toolCalls().first().toObject()["function"].toObject();
        QCOMPARE(f["arguments"].toString(), QString("{\"path\":\"a.txt\"}"));
    }
    void readsEditsAndReports() {
        FakeModel model;
        model.replies = {call("read_file", "{\"path\":\"a.txt\"}"),
                         call("patch_file",
                              "{\"path\":\"a.txt\",\"old_text\":\"red\",\"new_text\":\"blue\"}"),
                         say("Changed the colour.")};
        Workspace ws(dir_.path());
        Agent agent(&ws, model.url(), "key");
        connect(&agent, &Agent::approvalRequested, &agent, [&] { agent.approve(true); });
        QSignalSpy done(&agent, &Agent::finished);
        QString text;
        connect(&agent, &Agent::textReceived, &agent, [&](const QString& t) { text += t; });
        agent.send("Make it blue");
        QVERIFY(done.wait(10000));
        QVERIFY2(done.first().at(0).toBool(), qPrintable(done.first().at(1).toString()));
        QCOMPARE(file("a.txt"), QByteArray("colour = blue\n"));
        QCOMPARE(text, QString("Changed the colour."));
        QCOMPARE(model.requests.size(), 3);
        QCOMPARE(model.requests[0]["tools"].toArray().size(), 5);
        QCOMPARE(toolMessage(agent, 0), QString("colour = red\n"));
    }
    void rejectedOrUnheardChangesNothing() {
        for (const bool listening : {true, false}) {
            FakeModel model;
            model.replies = {call("write_file", "{\"path\":\"a.txt\",\"content\":\"x\"}"),
                             say("ok")};
            Workspace ws(dir_.path());
            Agent agent(&ws, model.url(), "key");
            if (listening) {
                connect(&agent, &Agent::approvalRequested, &agent, [&] { agent.approve(false); });
            }
            QSignalSpy done(&agent, &Agent::finished);
            agent.send("go");
            QVERIFY(done.wait(10000));
            QCOMPARE(file("a.txt"), QByteArray("colour = red\n"));
        }
    }
    void escapeIsNeverOffered() {
        FakeModel model;
        model.replies = {call("write_file", "{\"path\":\"../x\",\"content\":\"x\"}"), say("ok")};
        Workspace ws(dir_.path());
        Agent agent(&ws, model.url(), "key");
        QSignalSpy asked(&agent, &Agent::approvalRequested);
        QSignalSpy done(&agent, &Agent::finished);
        agent.send("go");
        QVERIFY(done.wait(10000));
        QCOMPARE(asked.size(), 0);
        QVERIFY(toolMessage(agent, 0).startsWith("Error:"));
    }
    void changedWhileWaiting() {
        FakeModel model;
        model.replies = {call("write_file", "{\"path\":\"a.txt\",\"content\":\"x\"}"), say("ok")};
        Workspace ws(dir_.path());
        Agent agent(&ws, model.url(), "key");
        connect(&agent, &Agent::approvalRequested, &agent, [&] {
            QString error;
            ws.write("a.txt", "edited by you", &error);
            agent.approve(true);
        });
        QSignalSpy done(&agent, &Agent::finished);
        agent.send("go");
        QVERIFY(done.wait(10000));
        QCOMPARE(file("a.txt"), QByteArray("edited by you"));
    }
    void stopsAfterRepeatedFailures() {
        for (const auto& bad : {call("delete_everything", "{}"), call("read_file", "{broken"),
                                call("read_file", "{\"path\":5}")}) {
            FakeModel model;
            model.replies = {bad};
            Workspace ws(dir_.path());
            Agent agent(&ws, model.url(), "key");
            QSignalSpy done(&agent, &Agent::finished);
            agent.send("go");
            QVERIFY(done.wait(10000));
            QVERIFY(!done.first().at(0).toBool());
            QCOMPARE(model.requests.size(), Agent::kMaxFailures);
        }
    }
    void limitsRounds() {
        FakeModel model;
        model.replies = {call("list_files", "{}")};
        Workspace ws(dir_.path());
        Agent agent(&ws, model.url(), "key");
        QSignalSpy done(&agent, &Agent::finished);
        agent.send("go");
        QVERIFY(done.wait(20000));
        QCOMPARE(model.requests.size(), Agent::kMaxRounds);
    }
    void cancelAndContinue() {
        FakeModel model;
        model.silent = true;
        Workspace ws(dir_.path());
        Agent agent(&ws, model.url(), "key");
        QSignalSpy done(&agent, &Agent::finished);
        agent.send("go");
        QTRY_COMPARE(model.requests.size(), 1);
        agent.cancel();
        QCOMPARE(done.size(), 1);
        QVERIFY(!agent.busy());
        model.silent = false;
        model.replies = {say("hello")};
        agent.send("again");
        QVERIFY(done.wait(10000));
        QVERIFY(done.last().at(0).toBool());
    }
    void serverError() {
        FakeModel model;
        model.status = "400 Bad Request";
        model.replies = {"{\"error\":{\"message\":\"exceeds the context size\"}}"};
        Workspace ws(dir_.path());
        Agent agent(&ws, model.url(), "key");
        QSignalSpy done(&agent, &Agent::finished);
        agent.send("go");
        QVERIFY(done.wait(10000));
        QVERIFY(done.first().at(1).toString().contains("too long"));
    }
};

QTEST_GUILESS_MAIN(AgentTest)
#include "test_agent.moc"
