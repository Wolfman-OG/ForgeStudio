#include <QSignalSpy>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>

#include "core/manifest.hpp"
#include "core/server.hpp"

using namespace forgestudio;

class ServerTest : public QObject {
    Q_OBJECT
    QTemporaryDir dir_;

    ServerConfig config(const QByteArray& mode) {
        QFile model(dir_.filePath("model.gguf"));
        if (model.open(QIODevice::WriteOnly)) {
            model.write(mode);
        }
        QTcpServer free;  // ask the system for an unused port
        free.listen(QHostAddress::LocalHost);
        ServerConfig c;
        c.serverPath = QStringLiteral(SOURCE_DIR "/tests/fake_llama_server.py");
#ifdef Q_OS_WIN
        QFile wrapper(dir_.filePath("llama-server.cmd"));
        if (wrapper.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            wrapper.write("@python \"" SOURCE_DIR "/tests/fake_llama_server.py\" %*\r\n");
        }
        c.serverPath = wrapper.fileName();
#endif
        c.modelPath = model.fileName();
        c.logPath = dir_.filePath("logs/server.log");
        c.port = free.serverPort();
        return c;
    }

private slots:
    void startsAndStops() {
        ServerSupervisor server;
        QSignalSpy ready(&server, &ServerSupervisor::ready);
        QSignalSpy stopped(&server, &ServerSupervisor::stopped);
        const auto c = config("ok");
        server.start(c);
        QVERIFY(ready.wait(15000));
        QVERIFY(server.state() == ServerSupervisor::State::Ready);
        QCOMPARE(server.apiKey().size(), 48);
        server.stop();
        QVERIFY(stopped.wait(10000));
        QVERIFY(stopped.first().at(0).toString().isEmpty());
        QTcpServer probe;
        QVERIFY(probe.listen(QHostAddress::LocalHost, c.port));  // nothing left running
        QFile log(c.logPath);
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QByteArray text = log.readAll();
        QVERIFY(text.contains("--host 127.0.0.1"));
        QVERIFY(text.contains("--jinja"));
        QVERIFY(!text.contains(server.apiKey()));
    }
    void badModelGivesReadableError() {
        ServerSupervisor server;
        QSignalSpy stopped(&server, &ServerSupervisor::stopped);
        server.start(config("bad"));
        QVERIFY(stopped.wait(15000));
        QVERIFY(stopped.first().at(0).toString().contains("failed to load model"));
    }
    void busyPort() {
        ServerSupervisor server;
        QSignalSpy stopped(&server, &ServerSupervisor::stopped);
        const auto c = config("ok");
        QTcpServer other;
        QVERIFY(other.listen(QHostAddress::LocalHost, c.port));
        server.start(c);
        QCOMPARE(stopped.size(), 1);
        QVERIFY(stopped.first().at(0).toString().contains("already in use"));
    }
    void loadTimeout() {
        ServerSupervisor server;
        QSignalSpy stopped(&server, &ServerSupervisor::stopped);
        auto c = config("hang");
        c.startTimeoutMs = 1500;
        server.start(c);
        QVERIFY(stopped.wait(15000));
        QVERIFY(stopped.first().at(0).toString().contains("too long"));
    }
    void missingBinaryAndManifest() {
        ServerSupervisor server;
        QSignalSpy stopped(&server, &ServerSupervisor::stopped);
        auto c = config("ok");
        c.serverPath = dir_.filePath("nope");
        server.start(c);
        QVERIFY(stopped.size() == 1 || stopped.wait(10000));
        QVERIFY(stopped.first().at(0).toString().contains("Cannot run"));
        QString error;
        serverConfig(dir_.filePath("empty"), &error);
        QVERIFY(!error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(ServerTest)
#include "test_server.moc"
