#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include "core/app_options.hpp"

using forgestudio::parseOptions;

class AppOptionsTest : public QObject {
    Q_OBJECT
private slots:
    void noArguments() {
        const auto o = parseOptions({"forgestudio"});
        QVERIFY(o.error.isEmpty());
        QVERIFY(o.workspace.isEmpty());
    }
    void existingWorkspace() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto o = parseOptions({"forgestudio", "--workspace", dir.path()});
        QVERIFY(o.error.isEmpty());
        QCOMPARE(o.workspace, QFileInfo(dir.path()).canonicalFilePath());
    }
    void missingWorkspace() {
        const auto o = parseOptions({"forgestudio", "--workspace", "/no/such/folder"});
        QVERIFY(!o.error.isEmpty());
        QVERIFY(o.workspace.isEmpty());
    }
    void fileAsWorkspace() {
        QTemporaryDir dir;
        QFile file(dir.filePath("a.txt"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QVERIFY(!parseOptions({"forgestudio", "--workspace", file.fileName()}).error.isEmpty());
    }
    void emptyOrAbsentValue() {
        QVERIFY(!parseOptions({"forgestudio", "--workspace="}).error.isEmpty());
        QVERIFY(!parseOptions({"forgestudio", "--workspace"}).error.isEmpty());
    }
    void unknownArguments() {
        QVERIFY(!parseOptions({"forgestudio", "--nope"}).error.isEmpty());
        QVERIFY(!parseOptions({"forgestudio", "extra"}).error.isEmpty());
    }
    void helpAndVersion() {
        QVERIFY(parseOptions({"forgestudio", "--help"}).help);
        QVERIFY(parseOptions({"forgestudio", "--version"}).version);
        QVERIFY(parseOptions({"forgestudio", "--scan"}).scan);
        QVERIFY(parseOptions({"forgestudio", "--setup-runtime"}).setupRuntime);
        QVERIFY(parseOptions({"forgestudio", "--list-models"}).listModels);
        QVERIFY(parseOptions({"forgestudio", "--check-server"}).checkServer);
        QCOMPARE(parseOptions({"forgestudio", "--ask", "hi"}).ask, QString("hi"));
        QVERIFY(!parseOptions({"forgestudio", "--ask="}).error.isEmpty());
        QVERIFY(!parseOptions({"forgestudio"}).allowWrites);
        QCOMPARE(parseOptions({"forgestudio", "--download-model", "x"}).downloadModel, QString("x"));
        QVERIFY(!parseOptions({"forgestudio", "--download-model="}).error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(AppOptionsTest)
#include "test_app_options.moc"
