#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

#include <filesystem>

#include "core/workspace.hpp"

using forgestudio::Listing;
using forgestudio::Workspace;

namespace {

void put(const QString& path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QByteArray get(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
}

// A real symbolic link on every system (QFile::link makes shortcut files on Windows).
bool link(const QString& target, const QString& name) {
    namespace fs = std::filesystem;
    fs::path to(target.toStdWString());
    to.make_preferred();
    const fs::path at(name.toStdWString());
    std::error_code code;
    if (fs::is_directory(at.parent_path() / to, code)) {
        fs::create_directory_symlink(to, at, code);
    } else {
        fs::create_symlink(to, at, code);
    }
    return !code;
}

}  // namespace

// Layout: base/app is the workspace; base/app-evil is a sibling with the same name prefix.
class WorkspaceTest : public QObject {
    Q_OBJECT
    QTemporaryDir* base_ = nullptr;
    QString root_;
    QString outside_;

    QString in(const QString& path) const { return root_ + '/' + path; }

private slots:
    void init() {
        base_ = new QTemporaryDir;
        const QString base = QFileInfo(base_->path()).canonicalFilePath();
        root_ = base + "/app";
        outside_ = base + "/app-evil";
        put(in("src/main.txt"), "alpha\nbeta\nalpha\n");
        put(outside_ + "/secret.txt", "secret");
        QVERIFY(link(outside_, in("out-dir")));
        QVERIFY(link(outside_ + "/secret.txt", in("out-file")));
        QVERIFY(link(outside_ + "/new.txt", in("dangling")));
        QVERIFY(link("../app-evil/secret.txt", in("relative-out")));
        QVERIFY(link("main.txt", in("src/alias")));
    }
    void cleanup() { delete base_; }

    void refusesEveryEscape_data() {
        QTest::addColumn<QString>("path");
        for (const char* path :
             {"../app-evil/secret.txt", "src/../../app-evil/secret.txt", "out-dir/secret.txt",
              "out-file", "dangling", "relative-out", "out-dir/sub/new.txt", "/etc/hostname"}) {
            QTest::newRow(path) << QString::fromLatin1(path);
        }
        QTest::newRow("sibling-prefix") << "SIBLING";
        QTest::newRow("proc-link") << "/proc/self/root/etc/hostname";
#ifdef Q_OS_WIN
        for (const char* path : {"..\\app-evil\\secret.txt", "src/main.txt:stream", "CON",
                                 "nul.txt", "trailing."}) {
            QTest::newRow(path) << QString::fromLatin1(path);
        }
#endif
    }
    void refusesEveryEscape() {
        QFETCH(QString, path);
        if (path == "SIBLING") {
            path = outside_ + "/secret.txt";
        }
        Workspace ws(root_);
        QString content, error;
        Listing listing;
        QVERIFY(!ws.read(path, &content, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(content.isEmpty());
        QVERIFY(!ws.write(path, "changed", &error));
        QVERIFY(!ws.patch(path, "secret", "changed", &error));
        QVERIFY(!ws.list(path, &listing, &error));
        QVERIFY(!ws.search("secret", path, &listing, &error));
        QCOMPARE(get(outside_ + "/secret.txt"), QByteArray("secret"));
        QCOMPARE(QDir(outside_).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
                 QStringList{"secret.txt"});
    }
    void readsAndWrites() {
        Workspace ws(root_);
        QString content, error;
        QVERIFY2(ws.read("src/main.txt", &content, &error), qPrintable(error));
        QVERIFY(ws.read(in("src/main.txt"), &content, &error));  // absolute, but inside
        QVERIFY(ws.read("src/alias", &content, &error));          // link that stays inside
        QVERIFY2(ws.write("a/b/c.txt", "h\u00e9\n", &error), qPrintable(error));
        QCOMPARE(get(in("a/b/c.txt")), QByteArray("h\xc3\xa9\n"));
        QVERIFY(ws.write("a/b/c.txt", "two", &error));
        QCOMPARE(get(in("a/b/c.txt")), QByteArray("two"));
        QCOMPARE(QDir(in("a/b")).entryList(QDir::Files | QDir::Hidden), QStringList{"c.txt"});
        QVERIFY(!ws.write("src/alias", "x", &error));  // never replace a link
        QVERIFY(!ws.write("src", "x", &error));
        QVERIFY(!ws.write("", "x", &error));
    }
    void keepsPermissionsAndByteOrderMark() {
#ifdef Q_OS_WIN
        QSKIP("Unix permissions");
#else
        put(in("run.sh"), "\xef\xbb\xbf" "old\n");
        QVERIFY(::chmod(QFile::encodeName(in("run.sh")).constData(), 0755) == 0);
        Workspace ws(root_);
        QString error;
        QVERIFY2(ws.patch("run.sh", "old", "new", &error), qPrintable(error));
        QCOMPARE(get(in("run.sh")), QByteArray("\xef\xbb\xbf" "new\n"));
        QVERIFY(QFile::permissions(in("run.sh")) & QFile::ExeOwner);
#endif
    }
    void patchNeedsOneMatch() {
        Workspace ws(root_);
        QString error;
        QVERIFY(!ws.patch("src/main.txt", "alpha", "x", &error));
        QVERIFY(error.contains("more than once"));
        QVERIFY(!ws.patch("src/main.txt", "gamma", "x", &error));
        QVERIFY(!ws.patch("src/main.txt", "", "x", &error));
        QCOMPARE(get(in("src/main.txt")), QByteArray("alpha\nbeta\nalpha\n"));
        QVERIFY(ws.patch("src/main.txt", "beta", "BETA", &error));
        QCOMPARE(get(in("src/main.txt")), QByteArray("alpha\nBETA\nalpha\n"));
    }
    void refusesLargeBinaryAndSpecialFiles() {
        put(in("big.txt"), QByteArray(Workspace::kMaxFileBytes + 1, 'a'));
        put(in("zero.bin"), QByteArray("a\0b", 3));
        put(in("latin1.txt"), "caf\xe9");
#ifndef Q_OS_WIN
        QVERIFY(::mkfifo(QFile::encodeName(in("pipe")).constData(), 0600) == 0);
#endif
        Workspace ws(root_);
        QString content, error;
        for (const char* path : {"big.txt", "zero.bin", "latin1.txt", "pipe", "src", "missing"}) {
            QVERIFY2(!ws.read(path, &content, &error), path);
        }
        QVERIFY(!ws.write("x", QString(Workspace::kMaxFileBytes + 1, 'a'), &error));
    }
    void listsAndSearches() {
        put(in(".git/config"), "alpha");
        put(in("zero.bin"), QByteArray("alpha\0", 6));
        put(outside_ + "/alpha.txt", "alpha");
        Workspace ws(root_);
        Listing result;
        QString error;
        QVERIFY(ws.list("src", &result, &error));
        QCOMPARE(result.lines, (QStringList{"alias@", "main.txt"}));
        QVERIFY(ws.search("alpha", "", &result, &error));
        QCOMPARE(result.lines, (QStringList{"src/main.txt:1: alpha", "src/main.txt:3: alpha"}));
        QVERIFY(!result.truncated);
        QVERIFY(!ws.search("", "", &result, &error));
    }
    void capsResults() {
        for (int i = 0; i < Workspace::kMaxEntries + 5; ++i) {
            put(in(QStringLiteral("many/%1.txt").arg(i)), "needle");
        }
        Workspace ws(root_);
        Listing result;
        QString error;
        QVERIFY(ws.list("many", &result, &error));
        QCOMPARE(result.lines.size(), Workspace::kMaxEntries);
        QVERIFY(result.truncated);
        QVERIFY(ws.search("needle", "many", &result, &error));
        QCOMPARE(result.lines.size(), Workspace::kMaxMatches);
        QVERIFY(result.truncated);
    }
    void closedWorkspace() {
        Workspace ws(root_ + "/nope");
        QString content, error;
        QVERIFY(!ws.isOpen());
        QVERIFY(!ws.read("src/main.txt", &content, &error));
    }
};

QTEST_GUILESS_MAIN(WorkspaceTest)
#include "test_workspace.moc"
