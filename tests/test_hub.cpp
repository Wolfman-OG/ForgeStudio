#include <QCryptographicHash>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>

#include "core/hub.hpp"
#include "ui/hub_dialog.hpp"

using namespace forgestudio;

namespace {

const QByteArray kHash(64, 'a');

QByteArray file(const QByteArray& name, double bytes, bool checksum = true) {
    QByteArray json = "{\"rfilename\":\"" + name + "\",\"size\":" + QByteArray::number(bytes, 'f', 0);
    if (checksum) {
        json += ",\"lfs\":{\"sha256\":\"" + kHash + "\",\"size\":" +
                QByteArray::number(bytes, 'f', 0) + "}";
    }
    return json + "}";
}

QByteArray repoJson() {
    const QList<QByteArray> files{
        file("README.md", 10, false),
        file("tiny-Q8_0.gguf", 2.9e9),
        file("tiny-Q4_K_M.gguf", 1.8e9),
        file("tiny-F16.gguf", 40e9),
        file("sub/tiny-Q2_K.gguf", 1.0e9),
        file("../evil.gguf", 1e9),
        file("mmproj-tiny.gguf", 1e9),
        file("tiny-BF16-00001-of-00002.gguf", 20e9),
        file("unverified.gguf", 1e9, false),
    };
    return "{\"sha\":\"" + QByteArray(40, 'b') +
           "\",\"gated\":false,\"tags\":[\"gguf\",\"license:mit\"],"
           "\"gguf\":{\"chat_template\":\"{% if tools %}{% endif %}\"},\"siblings\":[" +
           files.join(',') + "]}";
}

HardwareProfile laptop() {
    HardwareProfile h;
    h.ramTotalBytes = 8ULL << 30;
    h.diskFreeBytes = 100ULL << 30;
    return h;
}

// Stands in for huggingface.co.
class FakeHub : public QTcpServer {
public:
    QList<QByteArray> requests;

    FakeHub() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* socket = nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                const QByteArray line = socket->readAll().split('\r').first();
                requests << line;
                const QByteArray body =
                    line.contains("/api/models?")
                        ? QByteArray("[{\"id\":\"someone/tiny-GGUF\",\"downloads\":5}]")
                        : repoJson();
                socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " +
                              QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
    }
    QUrl url() const {
        return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(serverPort()));
    }
};

}  // namespace

class HubTest : public QObject {
    Q_OBJECT
private slots:
    void listsOnlyFilesThatCanBeVerified() {
        QString error;
        const HubFiles files = parseHubRepo("someone/tiny-GGUF", repoJson(),
                                            QUrl("https://huggingface.co"), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QStringList paths;
        for (const ModelInfo& m : files.files) {
            paths << m.path;
        }
        QCOMPARE(paths, QStringList({"sub/tiny-Q2_K.gguf", "tiny-Q4_K_M.gguf", "tiny-Q8_0.gguf",
                                     "tiny-F16.gguf"}));
        QCOMPARE(files.splitSkipped, 1);
        QCOMPARE(files.license, QString("mit"));
        QVERIFY(files.tools);
        QVERIFY(!files.gated);
        const ModelInfo& sub = files.files.first();
        QCOMPARE(sub.file, QString("someone__tiny-GGUF__sub__tiny-Q2_K.gguf"));
        QCOMPARE(sub.url.toString(), QString("https://huggingface.co/someone/tiny-GGUF/resolve/") +
                                         QString(40, 'b') + "/sub/tiny-Q2_K.gguf");
    }

    void refusesBadAnswers() {
        QString error;
        QVERIFY(parseHubRepo("../x", repoJson(), QUrl("https://h"), &error).files.isEmpty());
        QVERIFY(!error.isEmpty());
        error.clear();
        QVERIFY(parseHubSearch("<html>", &error).isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void ratesAndSuggestsForTheHardware() {
        QString error;
        const auto files =
            parseHubRepo("someone/tiny-GGUF", repoJson(), QUrl("https://h"), &error).files;
        QCOMPARE(rateModel(files[1], laptop(), false), Fit::Good);
        QCOMPARE(rateModel(files[3], laptop(), false), Fit::NoMemory);
        QCOMPARE(files[suggestedFile(files, laptop(), false)].path, QString("tiny-Q4_K_M.gguf"));
        HardwareProfile full = laptop();
        full.diskFreeBytes = 1000;
        QCOMPARE(suggestedFile(files, full, false), -1);
    }

    void remembersChosenModels() {
        QTemporaryDir dir;
        QString error;
        const auto files =
            parseHubRepo("someone/tiny-GGUF", repoJson(), QUrl("https://h"), &error).files;
        QVERIFY(saveMyModel(dir.path(), files[0]));
        QVERIFY(saveMyModel(dir.path(), files[0]));
        const auto saved = loadMyModels(dir.path());
        QCOMPARE(saved.size(), 1);
        QCOMPARE(saved[0].path, files[0].path);
        QCOMPARE(saved[0].file, files[0].file);
        QVERIFY(saved[0].fromHub());
        QCOMPARE(saved[0].url.host(), QString("huggingface.co"));
        QVERIFY(forgetMyModel(dir.path(), files[0].id));
        QVERIFY(loadMyModels(dir.path()).isEmpty());
    }

    void searchesAndPicksInTheWindow() {
        FakeHub hub;
        HubDialog dialog(laptop(), false, nullptr, hub.url());
        dialog.show();
        auto* repos = dialog.findChild<QListWidget*>("repos");
        QTRY_COMPARE(repos->count(), 1);
        QVERIFY(hub.requests[0].contains("filter=gguf"));
        repos->setCurrentRow(0);
        auto* files = dialog.findChild<QTreeWidget*>("files");
        QTRY_COMPARE(files->topLevelItemCount(), 4);
        QVERIFY(hub.requests[1].contains("/api/models/someone/tiny-GGUF?blobs=true"));
        QVERIFY(files->currentItem()->text(2).contains("recommended"));
        const QString shot = qEnvironmentVariable("FORGESTUDIO_SHOTS");
        if (!shot.isEmpty()) {
            dialog.grab().save(shot + "/hub.png");
        }
        ModelInfo picked;
        connect(&dialog, &HubDialog::chosen, this, [&](const ModelInfo& m) { picked = m; });
        dialog.findChild<QPushButton*>("hubDownload")->click();
        QCOMPARE(picked.path, QString("tiny-Q4_K_M.gguf"));
    }
};

QTEST_MAIN(HubTest)
#include "test_hub.moc"
