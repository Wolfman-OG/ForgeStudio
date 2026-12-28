#include <QCryptographicHash>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include "core/manifest.hpp"
#include "core/models.hpp"
#include "core/runtime.hpp"

using namespace forgestudio;

namespace {

// Minimal HTTP server that serves one body and honours "Range: bytes=N-".
class FileServer : public QTcpServer {
public:
    QByteArray body;
    bool honourRange = true;
    int requests = 0;
    qint64 lastOffset = 0;

    FileServer() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* socket = nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                const QByteArray request = socket->readAll();
                if (!request.contains("\r\n\r\n")) {
                    return;
                }
                ++requests;
                // Header names are case-insensitive; newer Qt sends them in lower case.
                const int at = request.toLower().indexOf("range: bytes=");
                lastOffset = 0;
                if (at >= 0) {
                    lastOffset = request.mid(at + 13, request.indexOf('-', at + 13) - at - 13)
                                     .toLongLong();
                }
                if (honourRange && lastOffset > 0 && lastOffset >= body.size()) {
                    socket->write("HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\n"
                                  "Connection: close\r\n\r\n");
                    socket->disconnectFromHost();
                    return;
                }
                const bool partial = honourRange && lastOffset > 0;
                const QByteArray data = partial ? body.mid(lastOffset) : body;
                QByteArray head = partial ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " +
                                                QByteArray::number(lastOffset) + "-" +
                                                QByteArray::number(body.size() - 1) + "/" +
                                                QByteArray::number(body.size()) + "\r\n"
                                          : QByteArray("HTTP/1.1 200 OK\r\n");
                head += "Content-Length: " + QByteArray::number(data.size()) +
                        "\r\nConnection: close\r\n\r\n";
                socket->write(head + data);
                socket->disconnectFromHost();
            });
        });
    }
    QUrl url() const {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/file.tar.gz").arg(serverPort()));
    }
};

QString hashOf(const QByteArray& data) {
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

QByteArray contents(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void writeFile(const QString& path, const QByteArray& data) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

bool download(const DownloadSpec& spec, QString* error = nullptr) {
    Downloader downloader;
    QSignalSpy spy(&downloader, &Downloader::finished);
    downloader.start(spec);
    if (spy.isEmpty() && !spy.wait(10000)) {
        return false;
    }
    if (error != nullptr) {
        *error = spy.first().at(1).toString();
    }
    return spy.first().at(0).toBool();
}

}  // namespace

class RuntimeTest : public QObject {
    Q_OBJECT
    QByteArray body_ = QByteArray(200000, 'a') + QByteArray(200000, 'b');

private slots:
    void downloadsAndVerifies() {
        FileServer server;
        server.body = body_;
        QTemporaryDir dir;
        const QString target = dir.filePath("sub/file");
        QVERIFY(download({server.url(), target, body_.size(), hashOf(body_)}));
        QCOMPARE(contents(target), body_);
        QVERIFY(!QFile::exists(target + ".part"));
    }
    void rejectsDamagedDownload() {
        FileServer server;
        server.body = body_;
        server.body[10] = 'x';
        QTemporaryDir dir;
        const QString target = dir.filePath("file");
        QString error;
        QVERIFY(!download({server.url(), target, body_.size(), hashOf(body_)}, &error));
        QVERIFY(error.contains("Checksum"));
        QVERIFY(!QFile::exists(target));
        QVERIFY(!QFile::exists(target + ".part"));
    }
    void resumes() {
        FileServer server;
        server.body = body_;
        QTemporaryDir dir;
        const QString target = dir.filePath("file");
        writeFile(target + ".part", body_.left(150000));
        QVERIFY(download({server.url(), target, body_.size(), hashOf(body_)}));
        QCOMPARE(server.lastOffset, qint64(150000));
        QCOMPARE(contents(target), body_);
    }
    void restartsIfRangeIgnored() {
        FileServer server;
        server.body = body_;
        server.honourRange = false;
        QTemporaryDir dir;
        const QString target = dir.filePath("file");
        writeFile(target + ".part", body_.left(1000));
        QVERIFY(download({server.url(), target, body_.size(), hashOf(body_)}));
        QCOMPARE(contents(target), body_);
    }
    void rejectsOversizedDownload() {
        FileServer server;
        server.body = body_ + "extra";
        QTemporaryDir dir;
        const QString target = dir.filePath("file");
        QVERIFY(!download({server.url(), target, body_.size(), hashOf(body_)}));
        QVERIFY(!QFile::exists(target));
    }
    void keepsPartialFileWhenShort() {
        FileServer server;
        server.body = body_.left(1000);
        QTemporaryDir dir;
        const QString target = dir.filePath("file");
        QVERIFY(!download({server.url(), target, body_.size(), hashOf(body_)}));
        QCOMPARE(contents(target + ".part").size(), 1000);
    }
    void unknownSize() {
        FileServer server;
        server.body = body_;
        QTemporaryDir dir;
        DownloadSpec spec{server.url(), dir.filePath("file"), 0, hashOf(body_), body_.size() * 2};
        writeFile(spec.destination + ".part", body_.left(5000));
        QVERIFY(download(spec));
        QCOMPARE(contents(spec.destination), body_);
        // A complete partial file gets HTTP 416 and is then verified.
        QVERIFY(QFile::rename(spec.destination, spec.destination + ".part"));
        QVERIFY(download(spec));
        QCOMPARE(contents(spec.destination), body_);
        // Over the limit: rejected.
        QFile::remove(spec.destination);
        spec.maxSize = 1000;
        QVERIFY(!download(spec));
    }
    void installsModelAndKeepsRuntimeKeys() {
        FileServer server;
        server.body = body_;
        QTemporaryDir dir;
        QVERIFY(updateManifest(dir.filePath("runtime_manifest.json"), {{"variant", "cpu"}}));
        ModelInfo model;
        model.id = "m";
        model.file = "m.gguf";
        model.sha256 = hashOf(body_);
        model.approxBytes = body_.size();
        model.url = server.url();
        ModelInstaller installer(dir.path());
        QSignalSpy spy(&installer, &ModelInstaller::finished);
        installer.start(model);
        QVERIFY(spy.wait(10000));
        QVERIFY2(spy.first().at(0).toBool(), qPrintable(spy.first().at(1).toString()));
        QCOMPARE(installedModel(dir.path()), QString("m"));
        QCOMPARE(readManifest(dir.filePath("runtime_manifest.json"))["variant"].toString(),
                 QString("cpu"));
    }
    void fitsSimulatedMachines() {
        QFile file(QStringLiteral(SOURCE_DIR "/config/models.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QString error;
        const auto models = parseModels(file.readAll(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto ids = [](const QList<ModelOption>& options) {
            QStringList out;
            for (const auto& o : options) {
                out << o.model.id + (o.recommended ? "*" : "") + (o.onGpu ? "/gpu" : "");
            }
            return out.join(' ');
        };
        const quint64 GiB = 1ULL << 30;
        HardwareProfile hw;
        hw.diskFreeBytes = 100 * GiB;
        hw.ramTotalBytes = 76 * GiB / 10;  // "8 GB"
        QCOMPARE(ids(fitModels(models, hw, false)), QString("qwen3-4b*"));
        hw.ramTotalBytes = 155 * GiB / 10;  // "16 GB"
        QCOMPARE(ids(fitModels(models, hw, false)), QString("qwen3-4b qwen3-8b* qwen3-14b"));
        hw.ramTotalBytes = 31 * GiB;  // "32 GB"
        QCOMPARE(ids(fitModels(models, hw, false)), QString("qwen3-4b qwen3-8b* qwen3-14b"));
        hw.gpus.append({"GPU", false, 12 * GiB});
        QCOMPARE(ids(fitModels(models, hw, true)),
                 QString("qwen3-4b/gpu qwen3-8b/gpu qwen3-14b*/gpu"));
        QCOMPARE(ids(fitModels(models, hw, false)), QString("qwen3-4b qwen3-8b* qwen3-14b"));
        hw.diskFreeBytes = 4 * GiB;
        QCOMPARE(ids(fitModels(models, hw, false)), QString("qwen3-4b*"));
        hw.diskFreeBytes = GiB;
        QVERIFY(fitModels(models, hw, false).isEmpty());
    }
    void parsesShippedManifest() {
        QFile file(QStringLiteral(SOURCE_DIR "/config/llama_runtime.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QString error;
        const QByteArray json = file.readAll();
        for (const char* platform : {"linux", "windows", "macos-arm64", "macos-x64"}) {
            parseRuntimeSpec(json, &error, platform);
            QVERIFY2(error.isEmpty(), platform);
        }
        const auto spec = parseRuntimeSpec(json, &error, "windows");
        QVERIFY(spec.cpu.url != spec.vulkan.url);
        parseRuntimeSpec("{}", &error);
        QVERIFY(!error.isEmpty());
    }
    void deviceList() {
        QVERIFY(hasListedDevice("Available devices:\n  Vulkan0: Some GPU (8192 MiB, 8000 MiB free)\n"));
        QVERIFY(!hasListedDevice("Available devices:\n  (none)\n"));
        QVERIFY(!hasListedDevice("error: no such option"));
    }
    // Fake llama.cpp archives: the Vulkan one reports no device, so CPU must be chosen.
    void installsAndFallsBackToCpu() {
#ifdef Q_OS_WIN
        QSKIP("uses a shell script or Unix links");
#endif
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("src/llama"));
        const QString script = dir.filePath("src/llama/llama-server");
        writeFile(script, "#!/bin/sh\necho 'Available devices:'\necho '  (none)'\n");
        QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        const QString archive = dir.filePath("a.tar.gz");
        QCOMPARE(QProcess::execute("tar", {"-czf", archive, "-C", dir.filePath("src"), "llama"}), 0);

        FileServer server;
        server.body = contents(archive);
        const RuntimeAsset asset{server.url(), server.body.size(), hashOf(server.body)};
        HardwareProfile hardware;
        hardware.arch = "x86_64";
        hardware.gpus.append({"Test GPU", false, 1});

        RuntimeInstaller installer({"t1", asset, asset}, dir.filePath("data"));
        QSignalSpy spy(&installer, &RuntimeInstaller::finished);
        installer.start(hardware);
        QVERIFY(spy.wait(20000));
        QVERIFY2(spy.first().at(0).toBool(), qPrintable(spy.first().at(1).toString()));
        QCOMPARE(installer.variant(), QString("cpu"));
        QVERIFY(QFile::exists(installer.serverPath()));
        QVERIFY(QFile::exists(dir.filePath("data/runtime_manifest.json")));

        // A second start reuses the install without downloading again.
        hardware.gpus.clear();
        const int requests = server.requests;
        installer.start(hardware);
        QVERIFY(spy.wait(20000));
        QVERIFY(spy.last().at(0).toBool());
        QCOMPARE(server.requests, requests);
    }
    void integratedGraphicsUseTheCpuBuild() {
        QTemporaryDir dir;
        HardwareProfile hardware;
        hardware.arch = "x86_64";
        hardware.gpus.append({"Integrated", true, 1});
        FileServer server;
        server.body = "not an archive";
        const RuntimeAsset cpu{server.url(), server.body.size(), hashOf(server.body)};
        const RuntimeAsset vulkan{QUrl("http://127.0.0.1:1/v"), 1, QString(64, 'a')};
        RuntimeInstaller installer({"t2", cpu, vulkan}, dir.path());
        QSignalSpy spy(&installer, &RuntimeInstaller::finished);
        installer.start(hardware);
        QVERIFY(spy.wait(20000));
        QCOMPARE(installer.variant(), QString("cpu"));
    }
};

QTEST_GUILESS_MAIN(RuntimeTest)
#include "test_runtime.moc"
