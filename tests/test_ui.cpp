#include <QTcpSocket>
#include <QTcpServer>
#include <QCryptographicHash>
#include <QComboBox>
#include <QAction>
#include <QCheckBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QRadioButton>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTest>
#include <QTimer>

#include "core/diff.hpp"
#include "core/manifest.hpp"
#include "core/models.hpp"
#include "core/programs.hpp"
#include "core/runtime.hpp"
#include "core/server.hpp"
#include "fake_model.hpp"
#include "ui/chat_panel.hpp"
#include "ui/main_window.hpp"
#include "ui/models_dialog.hpp"
#include "ui/online_dialog.hpp"
#include "ui/settings_dialog.hpp"
#include "ui/hub_dialog.hpp"
#include "core/hub.hpp"
#include "ui/theme.hpp"

using namespace forgestudio;

class UiTest : public QObject {
    Q_OBJECT
    QTemporaryDir dir_;

    QByteArray file() {
        QFile f(dir_.filePath("a.txt"));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
    }
    static QByteArray change() {
        return call("patch_file",
                    "{\"path\":\"a.txt\",\"old_text\":\"red\",\"new_text\":\"blue\"}");
    }
    // Connects a panel to the fake model, sends a request and waits for the review.
    void ask(ChatPanel& panel, FakeModel& model) {
        QString error;
        QVERIFY2(panel.setWorkspace(dir_.path(), &error), qPrintable(error));
        panel.connectModel(model.url(), "key");
        panel.resize(1000, 600);
        panel.show();
        panel.findChild<QPlainTextEdit*>("input")->setPlainText("Make it blue");
        panel.findChild<QPushButton*>("send")->click();
        QVERIFY(panel.busy());
        QTRY_VERIFY(panel.findChild<QWidget*>("review")->isVisible());
        QCOMPARE(file(), QByteArray("colour = red\n"));  // nothing before the answer
    }

private slots:
    void init() {
        QFile f(dir_.filePath("a.txt"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("colour = red\n");
    }

    void approveWritesAndRejectDoesNot() {
        for (const bool approve : {true, false}) {
            init();
            FakeModel model;
            model.replies = {change(), say("All done.")};
            ChatPanel panel;
            ask(panel, model);
            const QString diff = panel.findChild<QPlainTextEdit*>("diff")->toPlainText();
            QVERIFY(diff.contains("- colour = red"));
            QVERIFY(diff.contains("+ colour = blue"));
            const QString shot = qEnvironmentVariable("FORGESTUDIO_SHOTS");
            if (!shot.isEmpty() && approve) {
                panel.grab().save(shot + "/review.png");
            }
            panel.findChild<QPushButton*>(approve ? "approve" : "reject")->click();
            QTRY_VERIFY(!panel.busy());
            QCOMPARE(file(), approve ? QByteArray("colour = blue\n")
                                     : QByteArray("colour = red\n"));
            QVERIFY(panel.findChild<QPlainTextEdit*>("transcript")
                        ->toPlainText()
                        .contains("All done."));
            if (!shot.isEmpty() && approve) {
                panel.grab().save(shot + "/chat.png");
            }
        }
    }

    void programsAreOffUntilAllowed() {
        QFile script(dir_.filePath("s.py"));
        QVERIFY(script.open(QIODevice::WriteOnly | QIODevice::Truncate));
        script.write("open('ran', 'w').write('x')\n");
        script.close();
        const QByteArray request =
            call("run_build", "{\"system\":\"python\",\"action\":\"run\",\"file\":\"s.py\"}");
        for (const bool allowed : {false, true}) {
            QFile::remove(dir_.filePath("ran"));
            FakeModel model;
            model.replies = {request, say("ok")};
            ChatPanel panel;
            auto* box = panel.findChild<QCheckBox*>("allowPrograms");
            QVERIFY(!box->isChecked());
            QString error;
            QVERIFY(panel.setWorkspace(dir_.path(), &error));
            panel.connectModel(model.url(), "key");
            Programs programs;
            programs.python = findProgram("python3");
            panel.setPrograms(programs);
            box->setChecked(allowed);
            panel.resize(1000, 600);
            panel.show();
            panel.findChild<QPlainTextEdit*>("input")->setPlainText("run");
            panel.findChild<QPushButton*>("send")->click();
            if (allowed) {
                QTRY_VERIFY(panel.findChild<QWidget*>("review")->isVisible());
                const QString shown = panel.findChild<QPlainTextEdit*>("diff")->toPlainText();
                QVERIFY(shown.contains("NOT SANDBOXED"));
                QVERIFY(shown.contains("open('ran', 'w')"));
                const QString shot = qEnvironmentVariable("FORGESTUDIO_SHOTS");
                if (!shot.isEmpty()) {
                    panel.grab().save(shot + "/command.png");
                }
                QVERIFY(!QFile::exists(dir_.filePath("ran")));
                panel.findChild<QPushButton*>("approve")->click();
            }
            QTRY_VERIFY_WITH_TIMEOUT(!panel.busy(), 30000);
            QCOMPARE(QFile::exists(dir_.filePath("ran")), allowed);
        }
    }

    void stopOrLostModelDuringReviewChangesNothing() {
        for (const bool lost : {false, true}) {
            FakeModel model;
            model.replies = {change(), say("x")};
            ChatPanel panel;
            ask(panel, model);
            if (lost) {
                panel.disconnectModel();
            } else {
                panel.findChild<QPushButton*>("send")->click();  // reads "Stop"
            }
            QVERIFY(!panel.busy());
            QVERIFY(!panel.findChild<QWidget*>("review")->isVisible());
            QTest::qWait(50);
            QCOMPARE(file(), QByteArray("colour = red\n"));
        }
    }

    // Setup, chat, switching and deleting in the real window, with a stand-in llama-server.
    void windowRunsSwitchesAndDeletes() {
#ifdef Q_OS_WIN
        QSKIP("uses a shell script or Unix links");
#endif
        QTemporaryDir data;
        const QString bin = data.filePath("llama.cpp/test-cpu");
        QVERIFY(QDir().mkpath(bin));
        QVERIFY(QDir().mkpath(data.filePath("models")));
        QVERIFY(QFile::copy(SOURCE_DIR "/tests/fake_llama_server.py", bin + "/llama-server"));
        QVERIFY(QFile::setPermissions(bin + "/llama-server",
                                      QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QList<ModelInfo> models;
        for (const QString name : {"one", "two"}) {
            ModelInfo m;
            m.id = m.name = name;
            m.file = name + ".gguf";
            m.approxBytes = 1000;
            QFile f(data.filePath("models/" + m.file));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(name.toUtf8());  // the stand-in repeats this in its answers
            models << m;
        }
        QVERIFY(selectModel(data.path(), models[0]));

        HardwareProfile hardware;
        hardware.arch = "x86_64";
        hardware.ramTotalBytes = 16ULL << 30;
        hardware.diskFreeBytes = 100ULL << 30;
        RuntimeSpec spec;
        spec.tag = "test";
        RuntimeInstaller runtime(spec, data.path());
        ModelInstaller installer(data.path());
        ServerSupervisor server;
        MainWindow window(dir_.path(), hardware);
        window.show();
        window.setModels(models, &installer, data.path());
        window.setServer(&server);
        window.setUpRuntime(&runtime);

        auto* input = window.findChild<QPlainTextEdit*>("input");
        auto* send = window.findChild<QPushButton*>("send");
        auto* transcript = window.findChild<QPlainTextEdit*>("transcript");
        const auto answerFrom = [&](const QString& name) {
            QTRY_COMPARE_WITH_TIMEOUT(server.state(), ServerSupervisor::State::Ready, 15000);
            input->setPlainText("hi");
            QVERIFY(send->isEnabled());
            send->click();
            QTRY_VERIFY(transcript->toPlainText().contains("hello from " + name));
        };
        const auto button = [](QWidget* parent, const QString& text) -> QPushButton* {
            for (auto* b : parent->findChildren<QPushButton*>()) {
                if (b->text() == text) {
                    return b;
                }
            }
            return nullptr;
        };
        const auto openModels = [&]() -> ModelsDialog* {
            button(&window, QString::fromUtf8("Models\u2026"))->click();
            const auto dialogs = window.findChildren<ModelsDialog*>();
            return dialogs.isEmpty() ? nullptr : dialogs.last();
        };
        window.findChild<QAction*>("guide")->trigger();
        auto* help = window.findChild<QTextBrowser*>("help");
        QVERIFY(help != nullptr);
        // Every screenshot the guide names is built in.
        QFile guide(":/HELP.md");
        QVERIFY(guide.open(QIODevice::ReadOnly));
        QRegularExpressionMatchIterator images =
            QRegularExpression("!\\[[^\\]]*\\]\\(([^)]+)\\)")
                .globalMatch(QString::fromUtf8(guide.readAll()));
        int count = 0;
        for (; images.hasNext(); ++count) {
            const QString name = images.next().captured(1);
            QVERIFY2(!QImage(":/" + name).isNull(), qPrintable(name));
        }
        QCOMPARE(count, 6);
        if (!qEnvironmentVariable("FORGESTUDIO_SHOTS").isEmpty()) {
            help->window()->grab().save(qEnvironmentVariable("FORGESTUDIO_SHOTS") + "/guide.png");
        }
        help->window()->close();
        answerFrom("one");
        const QString shot = qEnvironmentVariable("FORGESTUDIO_SHOTS");
        if (!shot.isEmpty()) {
            window.grab().save(shot + "/window.png");
        }

        ModelsDialog* dialog = openModels();
        dialog->findChild<QListWidget*>()->setCurrentRow(1);
        QSignalSpy stopped(&server, &ServerSupervisor::stopped);
        button(dialog, "Use")->click();
        QCOMPARE(installedModel(data.path()), QString("two"));
        QTRY_COMPARE(stopped.size(), 1);  // the old model is stopped before the new one starts
        answerFrom("two");

        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        dialog = openModels();
        dialog->findChild<QListWidget*>()->setCurrentRow(1);
        QTimer::singleShot(100, &window, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (box != nullptr) {
                box->button(QMessageBox::Yes)->click();
            }
        });
        button(dialog, "Delete")->click();
        QVERIFY(!isDownloaded(data.path(), models[1]));
        QTRY_COMPARE(server.state(), ServerSupervisor::State::Stopped);
        QCOMPARE(installedModel(data.path()), QString());
        QVERIFY(button(&window, "Download")->isVisibleTo(&window));
        dialog->close();
    }

    void keysStayPrivateAndWithTheirAddress() {
        QTemporaryDir data;
        OnlineSettings settings;
        settings.enabled = true;
        settings.keys.insert(settings.base(), "router-key");
        settings.models.insert(settings.base(), "m");
        QVERIFY(saveOnlineSettings(data.path(), settings));
#ifndef Q_OS_WIN  // Windows has no such bits; the user's AppData folder is already private
        QCOMPARE(QFile::permissions(data.filePath("online.json")) &
                     (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther),
                 QFile::Permissions());
#endif
        QCOMPARE(loadOnlineSettings(data.path()).key(), QString("router-key"));

        OnlineDialog dialog(settings);
        auto* provider = dialog.findChild<QComboBox*>("provider");
        auto* key = dialog.findChild<QLineEdit*>("key");
        QCOMPARE(key->text(), QString("router-key"));
        provider->setCurrentIndex(provider->findData("openai"));
        QCOMPARE(key->text(), QString());
        provider->setCurrentIndex(provider->findData("custom"));
        QCOMPARE(key->text(), QString());
        // Editing a custom address drops the key saved for the old one.
        settings.provider = "custom";
        settings.customBase = "https://one.example/v1";
        settings.keys.insert(settings.base(), "one-key");
        OnlineDialog custom(settings);
        auto* address = custom.findChild<QLineEdit*>("address");
        auto* customKey = custom.findChild<QLineEdit*>("key");
        QCOMPARE(customKey->text(), QString("one-key"));
        address->setText("https://two.example/v1");
        emit address->editingFinished();
        QCOMPARE(customKey->text(), QString());

        QString error;
        QVERIFY(validBaseUrl("https://example.com/v1", &error));
        QVERIFY(validBaseUrl("http://127.0.0.1:1337/v1", &error));
        QVERIFY(!validBaseUrl("http://example.com/v1", &error));
        QVERIFY(!validBaseUrl("https://user:pw@example.com/v1", &error));
        QCOMPARE(parseModelNames("{\"data\":[{\"id\":\"models/b\"},{\"id\":\"a:free\"},"
                                 "{\"id\":\"no\",\"supported_parameters\":[\"x\"]}]}"),
                 QStringList({"a:free", "b"}));
    }

    void refusesTheFolderHoldingTheKey() {
        const QString data =
            QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        QVERIFY(QDir().mkpath(data + "/inside"));
        ChatPanel panel;
        QString error;
        QVERIFY(!panel.setWorkspace(data, &error));
        QVERIFY(!panel.setWorkspace(data + "/inside", &error));
        QDir(data).removeRecursively();
    }

    // Online from a fresh install: no llama.cpp, no model, then back to local.
    void windowUsesAnOnlineModel() {
        FakeModel model;
        model.replies = {say("from the internet")};
        QTemporaryDir data;
        HardwareProfile hardware;
        hardware.arch = "none";  // makes the local setup fail at once, without a download
        RuntimeSpec spec;
        spec.tag = "test";
        RuntimeInstaller runtime(spec, data.path());
        ModelInstaller installer(data.path());
        ServerSupervisor server;
        MainWindow window(dir_.path(), hardware);
        window.show();
        window.setModels({}, &installer, data.path());
        window.setServer(&server);
        window.setUpRuntime(&runtime);

        window.findChild<QPushButton*>("onlineButton")->click();
        auto* dialog = window.findChildren<OnlineDialog*>().last();
        dialog->findChild<QRadioButton*>("useOnline")->setChecked(true);
        auto* provider = dialog->findChild<QComboBox*>("provider");
        provider->setCurrentIndex(provider->findData("custom"));
        dialog->findChild<QLineEdit*>("address")->setText(model.url().toString() + "/v1");
        dialog->findChild<QComboBox*>("model")->setEditText("test-model");
        dialog->accept();
        // Nothing is switched until the warning is answered.
        QPointer<QMessageBox> box = window.findChildren<QMessageBox*>().value(0);
        QVERIFY(box != nullptr);
        QVERIFY(box->text().contains("will be sent to 127.0.0.1"));
        QVERIFY(!window.findChild<QLabel*>("onlineStatus")->isVisible());
        box->button(QMessageBox::Yes)->click();
        QTRY_VERIFY(window.findChild<QLabel*>("onlineStatus")->isVisible());

        auto* input = window.findChild<QPlainTextEdit*>("input");
        input->setPlainText("hi");
        window.findChild<QPushButton*>("send")->click();
        QVERIFY(window.findChild<QLabel*>("status")->isVisible());  // the working indicator
        const QString shot = qEnvironmentVariable("FORGESTUDIO_SHOTS");
        QTRY_VERIFY(window.findChild<QPlainTextEdit*>("transcript")
                        ->toPlainText()
                        .contains("from the internet"));
        QVERIFY(!window.findChild<QLabel*>("status")->isVisible());
        QCOMPARE(server.state(), ServerSupervisor::State::Stopped);
        QVERIFY(loadOnlineSettings(data.path()).enabled);

        if (!shot.isEmpty()) {
            model.silent = true;
            input->setPlainText("and again");
            window.findChild<QPushButton*>("send")->click();
            QTest::qWait(2200);
            window.grab().save(shot + "/online.png");
            OnlineSettings example;
            example.enabled = true;
            OnlineDialog preview(example);
            preview.show();
            preview.grab().save(shot + "/dialog.png");
            window.findChild<QPushButton*>("send")->click();
        }

        window.findChild<QPushButton*>("onlineButton")->click();
        dialog = window.findChildren<OnlineDialog*>().last();
        dialog->findChild<QRadioButton*>("useLocal")->setChecked(true);
        dialog->accept();
        QVERIFY(!loadOnlineSettings(data.path()).enabled);
        QVERIFY(!window.findChild<QLabel*>("onlineStatus")->isVisible());
        QVERIFY(!window.findChild<QPushButton*>("send")->isEnabled());
    }

    void settingsSaveThemeAndConnections() {
#ifdef Q_OS_WIN
        QSKIP("uses a shell script or Unix links");
#endif
        QTemporaryDir data;
        ModelInstaller installer(data.path());
        HardwareProfile hardware;
        const QString shot = qEnvironmentVariable("FORGESTUDIO_SHOTS");
        QTemporaryDir bin(QDir::homePath() + "/fake-XXXXXX");  // /tmp is hidden in the sandbox
        const QString fake = bin.filePath("blender");
        {
            QFile f(fake);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("#!/bin/sh\n: > check.blend\n");
        }
        QVERIFY(QFile::setPermissions(fake, QFile::ReadOwner | QFile::WriteOwner |
                                                QFile::ExeOwner));
        MainWindow window(dir_.path(), hardware);
        window.setModels({}, &installer, data.path());
        window.show();
        auto* open = window.findChild<QAction*>("preferences");
        open->trigger();
        auto* dialog = window.findChildren<SettingsDialog*>().last();
        dialog->findChild<QLineEdit*>("blenderPath")->setText("/no/such/program");
        QCOMPARE(dialog->findChild<QLabel*>("blenderState")->text(), QString("Not found"));
        dialog->findChild<QLineEdit*>("blenderPath")->setText(fake);
        dialog->findChild<QPushButton*>("blenderTest")->click();
        QTRY_VERIFY(dialog->findChild<QLabel*>("blenderState")->text().startsWith(
            "Works: Blender created a test file"));
        window.findChild<QAction*>("theme-dark")->trigger();
        dialog->accept();  // settings made before the theme was changed must not undo it
        QCOMPARE(loadSettings(data.path()).theme, QString("dark"));
        QCOMPARE(loadSettings(data.path()).blender, fake);
        QVERIFY(QApplication::palette().color(QPalette::Window).lightness() < 128);
        if (!shot.isEmpty()) {
            QTest::qWait(200);
            window.grab().save(shot + "/dark.png");
            ChatPanel darkChat;
            darkChat.resize(900, 400);
            darkChat.show();
            QTest::qWait(100);
            darkChat.grab().save(shot + "/darkchat.png");
            applyTheme("light");
            SettingsDialog preview(Settings{}, "Now using a model on this computer.");
            preview.show();
            preview.findChild<QTabWidget*>("tabs")->setCurrentIndex(1);
            preview.grab().save(shot + "/settings.png");
        }
        // Light colours a desktop theme keeps for one kind of widget do not show through.
        QApplication::setPalette(QPalette(Qt::white), "QLabel");
        window.findChild<QAction*>("theme-dark")->trigger();
        QLabel label;
        label.ensurePolished();
        QVERIFY(label.palette().color(QPalette::Window).lightness() < 128);
        // The dialog opened again shows the same theme, and colours taken away come back.
        open->trigger();
        auto* again = window.findChildren<SettingsDialog*>().last();
        QCOMPARE(again->settings().theme, QString("dark"));
        QApplication::setPalette(QPalette(Qt::white));
        QTRY_VERIFY(QApplication::palette().color(QPalette::Window).lightness() < 128);
        again->accept();
        QCOMPARE(loadSettings(data.path()).theme, QString("dark"));
        QVERIFY(window.findChild<QAction*>("theme-dark")->isChecked());
        window.findChild<QAction*>("exit")->trigger();
        QVERIFY(!window.isVisible());
        applyTheme("system");
    }

    void openButtonsStartTheChosenProgramsInTheFolder() {
#ifdef Q_OS_WIN
        QSKIP("uses a shell script or Unix links");
#endif
        QTemporaryDir tools;
        const QString fake = tools.filePath("program");
        {
            QFile f(fake);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("#!/bin/sh\necho \"$@\" >> \"$(dirname \"$0\")/log\"\n");
        }
        QVERIFY(QFile::setPermissions(fake, QFile::ReadOwner | QFile::WriteOwner |
                                                QFile::ExeOwner));
        ChatPanel panel;
        QVERIFY(!panel.findChild<QPushButton*>("openCode")->isEnabled());  // no folder yet
        QString error;
        QVERIFY(panel.setWorkspace(dir_.path(), &error));
        panel.setConnections(fake, fake);
        const auto logged = [&tools] {
            QFile f(tools.filePath("log"));
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        };
        panel.findChild<QPushButton*>("openCode")->click();
        QTRY_VERIFY(logged().contains(dir_.path()));
        panel.findChild<QPushButton*>("openBlender")->click();
        QTRY_VERIFY(logged().contains("--disable-autoexec"));
    }

    void downloadsAModelPickedFromHuggingFace() {
        const QByteArray bytes(4096, 'g');
        QTcpServer files;
        QVERIFY(files.listen(QHostAddress::LocalHost));
        connect(&files, &QTcpServer::newConnection, &files, [&] {
            QTcpSocket* socket = files.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [socket, &bytes] {
                socket->readAll();
                socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " +
                              QByteArray::number(bytes.size()) + "\r\n\r\n" + bytes);
                socket->disconnectFromHost();
            });
        });
        ModelInfo model;
        model.id = "me__tiny__tiny";
        model.name = "tiny";
        model.repo = "me/tiny";
        model.revision = QString(40, 'b');
        model.path = "tiny.gguf";
        model.file = model.id + ".gguf";
        model.license = "mit";
        model.sha256 = QString::fromLatin1(
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        model.approxBytes = bytes.size();
        model.contextBytes = 1;
        model.url = QUrl(QStringLiteral("http://127.0.0.1:%1/tiny.gguf").arg(files.serverPort()));

        QTemporaryDir data;
        ModelInstaller installer(data.path());
        HardwareProfile hardware;
        hardware.ramTotalBytes = 8ULL << 30;
        hardware.diskFreeBytes = 100ULL << 30;
        MainWindow window(dir_.path(), hardware);
        window.setModels({}, &installer, data.path());
        window.show();
        window.findChild<QPushButton*>("browse")->click();
        auto* dialog = window.findChildren<HubDialog*>().last();
        QSignalSpy finished(&installer, &ModelInstaller::finished);
        emit dialog->chosen(model);
        QVERIFY(finished.wait(10000));
        QVERIFY2(finished[0][0].toBool(), qPrintable(finished[0][1].toString()));
        QCOMPARE(installedModel(data.path()), model.id);
        QCOMPARE(loadMyModels(data.path()).size(), 1);
        dialog->close();
    }

    void refusesHomeAndItsParents() {
        ChatPanel panel;
        QString error;
        QVERIFY(!panel.setWorkspace(QDir::homePath(), &error));
        QVERIFY(!panel.setWorkspace("/", &error));
        QVERIFY(!panel.setWorkspace(dir_.filePath("missing"), &error));
    }

    void diffShowsHiddenCharactersAndCollapses() {
        const QString shown = diffText("a\n", QStringLiteral("a\u202Eb\r\n"));
        QVERIFY(shown.contains("<U+202E>"));
        QVERIFY(shown.contains("<U+000D>"));
        QStringList lines;
        for (int i = 0; i < 40; ++i) {
            lines << QString::number(i);
        }
        const QString before = lines.join('\n');
        lines[20] = "changed";
        const QString text = diffText(before, lines.join('\n'));
        QVERIFY(text.contains("@@ 17 unchanged lines @@"));
        QVERIFY(text.contains("- 20\n+ changed"));
        QVERIFY(diffText("a\n", "a").contains("removes the newline"));
    }

    void switchesAndDeletesModels() {
        QTemporaryDir data;
        ModelInfo one;
        one.id = "one";
        one.file = "one.gguf";
        ModelInfo two;
        two.id = "two";
        two.file = "two.gguf";
        QVERIFY(!selectModel(data.path(), one));  // not downloaded
        QDir(data.path()).mkpath("models");
        for (const auto& m : {one, two}) {
            QFile f(data.filePath("models/" + m.file));
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        QVERIFY(selectModel(data.path(), one));
        QCOMPARE(installedModel(data.path()), QString("one"));
        QVERIFY(deleteModel(data.path(), two));
        QCOMPARE(installedModel(data.path()), QString("one"));
        QVERIFY(deleteModel(data.path(), one));
        QCOMPARE(installedModel(data.path()), QString());
        QVERIFY(!isDownloaded(data.path(), one));
    }
};

QTEST_MAIN(UiTest)
#include "test_ui.moc"
