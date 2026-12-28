#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "core/locate.hpp"
#include "core/agent.hpp"
#include "fake_model.hpp"

using namespace forgestudio;

namespace {

void put(const QString& path, const QByteArray& data) {
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(data);
}

ToolCall tool(const QString& name, const QJsonObject& arguments) {
    ToolCall c;
    QString error;
    const bool ok = parseToolCall(
        name, QString::fromUtf8(QJsonDocument(arguments).toJson(QJsonDocument::Compact)), &c,
        &error);
    Q_ASSERT(ok);
    return c;
}

}  // namespace

class ProgramsTest : public QObject {
    Q_OBJECT
    Programs found_;

    // Plans and runs one call; returns the exit code.
    int run(const Workspace& ws, const Programs& programs, const ToolCall& request,
            QString* output, const QStringList& hidden = {}) {
        Command command;
        QString error;
        if (!planCommand(ws, request, programs, &command, &error)) {
            *output = error;
            return -100;
        }
        CommandRunner runner;
        QSignalSpy done(&runner, &CommandRunner::finished);
        runner.start(command, programs.bwrap, hidden);
        if (done.isEmpty() && !done.wait(300000)) {
            return -101;
        }
        *output = done.first().at(1).toString();
        return done.first().at(0).toInt();
    }

private slots:
    void initTestCase() {
        found_ = detectPrograms();
        qInfo() << "sandbox" << !found_.bwrap.isEmpty() << "blender" << !found_.blender.isEmpty();
    }

    void refusesAnythingOutsideTheList() {
#ifdef Q_OS_WIN
        QSKIP("uses a shell script or Unix links");
#endif
        QTemporaryDir dir;
        put(dir.filePath("ok.py"), "print(1)\n");
        put(dir.filePath("a.blend"), "x");
        QVERIFY(QFile::link("/etc/passwd", dir.filePath("link.py")));
        QVERIFY(QFile::link("/tmp/forgestudio-nowhere.png", dir.filePath("dangling.png")));
        Workspace ws(dir.path());
        Programs p = found_;
        p.python = "/usr/bin/python3";
        p.blender = "/usr/bin/blender";
        p.code = "/usr/bin/code";
        const QList<ToolCall> bad{
            tool("run_build", {{"system", "bash"}, {"action", "run"}}),
            tool("run_build", {{"system", "python"}, {"action", "configure"}}),
            tool("run_build", {{"system", "python"}, {"action", "run"}, {"file", "../x.py"}}),
            tool("run_build", {{"system", "python"}, {"action", "run"}, {"file", "link.py"}}),
            tool("run_build", {{"system", "python"}, {"action", "run"}, {"file", "-c"}}),
            tool("blender", {{"action", "run_script"}, {"script", "/etc/x.py"}}),
            tool("blender", {{"action", "render"}, {"file", "a.blend"}, {"output", "../o.png"}}),
            tool("blender",
                 {{"action", "render"}, {"file", "a.blend"}, {"output", "dangling.png"}}),
            tool("blender", {{"action", "render"}, {"file", "a.blend"}, {"output", "o.sh"}}),
            tool("vscode", {{"action", "install_extension"}, {"extension", "evil.ext"}}),
            tool("vscode", {{"action", "open"}, {"path", "."}}),
        };
        for (const ToolCall& request : bad) {
            Command command;
            QString error;
            QVERIFY2(!planCommand(ws, request, p, &command, &error), qPrintable(request.path));
        }
        Command command;
        QString error;
        QVERIFY(planCommand(ws, tool("run_build", {{"system", "python"}, {"action", "run"},
                                                   {"file", "ok.py"}}),
                            p, &command, &error));
        QVERIFY(command.details.contains("print(1)"));  // the script is shown before it runs
        QVERIFY(planCommand(ws, tool("vscode", {{"action", "install_extension"},
                                                {"extension", "ms-python.python"}}),
                            p, &command, &error));
    }

    void blenderCheckCreatesAFile() {
        if (found_.blender.isEmpty()) {
            QSKIP("no blender");
        }
        QTemporaryDir dir(QDir::homePath() + "/check-XXXXXX");
        CommandRunner runner;
        QSignalSpy done(&runner, &CommandRunner::finished);
        runner.start(blenderCheck(found_.blender, dir.path()), found_.bwrap, {}, 90000);
        QVERIFY(done.wait(100000));
        QVERIFY2(done[0][0].toInt() == 0, qPrintable(done[0][1].toString()));
        QVERIFY(QFileInfo::exists(dir.filePath("check.blend")));
    }

    void findsCopiesHoweverTheyWereInstalled() {
#ifndef Q_OS_LINUX
        QSKIP("Linux install layouts");
#endif
        QTemporaryDir home;
        const QByteArray realHome = qgetenv("HOME");
        const auto make = [&](const QString& path, const QByteArray& text) {
            const QString full = home.filePath(path);
            QDir().mkpath(QFileInfo(full).absolutePath());
            put(full, text);
            QFile::setPermissions(full, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            return full;
        };
        const QString flatpak =
            make(".local/share/flatpak/exports/bin/com.visualstudio.code",
                 "#!/bin/sh\nexec /usr/bin/flatpak run com.visualstudio.code \"$@\"\n");
        const QString unpacked = make("Downloads/VSCode-linux-x64/bin/code", "#!/bin/sh\n");
        const QString image = make("apps/Code.AppImage", "x");
        make(".local/share/applications/vs.desktop",
             "[Desktop Entry]\nName=Visual Studio Code\nExec=" + image.toUtf8() + " %F\n");
        const QString wrapper = make("wrapper", "#!/bin/sh\nexec flatpak run x \"$@\"\n");
        qputenv("HOME", home.path().toUtf8());
        const QStringList found = findAllPrograms("code");
        const QString expanded = findProgram("code", "~/wrapper");
        qputenv("HOME", realHome);
        QVERIFY2(found.contains(flatpak), qPrintable(found.join(' ')));
        QVERIFY(found.contains(unpacked));
        QVERIFY(found.contains(image));
        QCOMPARE(expanded, wrapper);
        QVERIFY(isPackagedApp(flatpak));
        QVERIFY(isPackagedApp(wrapper));
        QVERIFY(!isPackagedApp(unpacked));
        // A Flatpak Blender is run outside the sandbox, with the desktop session.
        const Command check = blenderCheck(flatpak, home.path());
        QVERIFY(!check.sandbox && check.session);
    }

    void buildsAndTestsWithCMake() {
        if (found_.cmake.isEmpty()) {
            QSKIP("no cmake");
        }
        QTemporaryDir dir;
        put(dir.filePath("CMakeLists.txt"),
            "cmake_minimum_required(VERSION 3.20)\nproject(t CXX)\nenable_testing()\n"
            "add_executable(t main.cpp)\nadd_test(NAME runs COMMAND t)\n");
        put(dir.filePath("main.cpp"), "int main() { return 0; }\n");
        Workspace ws(dir.path());
        QString out;
        for (const char* action : {"configure", "build", "test"}) {
            QVERIFY2(run(ws, found_, tool("run_build", {{"system", "cmake"}, {"action", action}}),
                         &out) == 0,
                     qPrintable(out));
        }
        QTest::qWait(1100);  // some make versions compare times in whole seconds
        put(dir.filePath("main.cpp"), "int main() { return nonsense; }\n");
        QVERIFY(run(ws, found_, tool("run_build", {{"system", "cmake"}, {"action", "build"}}),
                    &out) != 0);
        QVERIFY2(out.contains("nonsense"), qPrintable(out));  // the model gets the error
    }

    void sandboxLimitsWritesAndHidesSecrets() {
        if (found_.bwrap.isEmpty()) {
            QSKIP("bubblewrap cannot run here");
        }
        QTemporaryDir dir;
        const QString home = QDir::homePath();
        const QString secretDir = home + "/.forgestudio-test-secret";
        const QString outside = home + "/.forgestudio-test-outside";
        QVERIFY(QDir().mkpath(secretDir));
        put(secretDir + "/key", "secret");
        QFile::remove(outside);
        put(dir.filePath("s.py"),
            "import os\n"
            "def attempt(f):\n"
            "    try: f(); print('ALLOWED')\n"
            "    except OSError: print('blocked')\n"
            "attempt(lambda: open(os.path.expanduser('~/.forgestudio-test-outside'), 'w'))\n"
            "attempt(lambda: open(os.path.expanduser('~/.forgestudio-test-secret/key')))\n"
            "open('made.txt', 'w').write('x')\n"
            "print('token', os.environ.get('MY_API_TOKEN'))\n"
            "print('service', os.path.exists('/run/forgestudio-test.sock'))\n");
        QFile service("/run/forgestudio-test.sock");  // only possible when run as root
        const bool planted = service.open(QIODevice::WriteOnly);
        service.close();
        qputenv("MY_API_TOKEN", "abc");
        Workspace ws(dir.path());
        QString out;
        const int code = run(ws, found_,
                             tool("run_build", {{"system", "python"}, {"action", "run"},
                                                {"file", "s.py"}}),
                             &out, {secretDir});
        QDir(secretDir).removeRecursively();
        qunsetenv("MY_API_TOKEN");
        QVERIFY2(code == 0, qPrintable(out));
        if (planted) {
            service.remove();
        }
        QCOMPARE(out, QString("blocked\nblocked\ntoken None\nservice False\n"));
        QVERIFY(!QFile::exists(outside));
        QVERIFY(QFile::exists(dir.filePath("made.txt")));
    }

    void cancelAndTimeoutStopChildren() {
        if (found_.python.isEmpty()) {
            QSKIP("no python");
        }
        QTemporaryDir dir;
        put(dir.filePath("parent.py"),
            "import subprocess, sys, time\n"
            "subprocess.Popen([sys.executable, '-c',\n"
            "    \"import sys, time; time.sleep(4); open(sys.argv[1], 'w')\", sys.argv[1]])\n"
            "open('spawned', 'w')\n"
            "time.sleep(30)\n");
        Command command;
        command.program = found_.python;
        command.arguments = {"parent.py", "after-cancel"};
        command.folder = dir.path();
        command.sandbox = false;
        {
            CommandRunner runner;
            runner.start(command, {}, {});
            QTRY_VERIFY(QFile::exists(dir.filePath("spawned")));
            runner.cancel();
        }
        QFile::remove(dir.filePath("spawned"));
        CommandRunner runner;
        QSignalSpy done(&runner, &CommandRunner::finished);
        command.arguments = {"parent.py", "after-timeout"};
        runner.start(command, {}, {}, 2000);
        QVERIFY(done.wait(10000));
        QCOMPARE(done.first().at(0).toInt(), -1);
        QVERIFY(QFile::exists(dir.filePath("spawned")));
        QTest::qWait(4500);
        QVERIFY(!QFile::exists(dir.filePath("after-cancel")));
        QVERIFY(!QFile::exists(dir.filePath("after-timeout")));
    }

    void agentRunsOnlyAfterApproval() {
        for (const int mode : {0, 1, 2, 3}) {  // not offered, nobody asked, refused, approved
            QTemporaryDir dir;
            put(dir.filePath("s.py"), "open('ran', 'w').write('x')\n");
            FakeModel model;
            model.replies = {call("run_build", "{\"system\":\"python\",\"action\":\"run\","
                                               "\"file\":\"s.py\"}"),
                             say("done")};
            Workspace ws(dir.path());
            Agent agent(&ws, model.url(), "key");
            if (mode > 0) {
                agent.setPrograms(found_);
            }
            if (mode != 1) {
                connect(&agent, &Agent::commandRequested, &agent,
                        [&] { agent.approve(mode == 3); });
            }
            QSignalSpy done(&agent, &Agent::finished);
            agent.send("run it");
            QVERIFY(done.wait(30000));
            QCOMPARE(QFile::exists(dir.filePath("ran")), mode == 3);
            QCOMPARE(model.requests[0]["tools"].toArray().size() > 5, mode > 0);
        }
    }

    void blenderMakesRendersAndExports() {
        if (found_.blender.isEmpty()) {
            QSKIP("no blender");
        }
        QTemporaryDir dir;
        put(dir.filePath("make.py"),
            "import bpy\n"
            "bpy.ops.wm.read_factory_settings(use_empty=True)\n"
            "bpy.ops.mesh.primitive_cube_add()\n"
            "scene = bpy.context.scene\n"
            "cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))\n"
            "cam.location = (6, -6, 5)\n"
            "cam.rotation_euler = (1.1, 0, 0.785)\n"
            "scene.collection.objects.link(cam)\n"
            "scene.camera = cam\n"
            "sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))\n"
            "sun.rotation_euler = (0.6, 0.2, 0)\n"
            "scene.collection.objects.link(sun)\n"
            "scene.render.resolution_x = 320\n"
            "scene.render.resolution_y = 240\n"
            "bpy.ops.wm.save_as_mainfile(filepath=bpy.path.abspath('//') + 'cube.blend')\n");
        Workspace ws(dir.path());
        QString out;
        QVERIFY2(run(ws, found_, tool("blender", {{"action", "run_script"}, {"script", "make.py"}}),
                     &out) == 0,
                 qPrintable(out));
        QVERIFY2(QFile::exists(dir.filePath("cube.blend")), qPrintable(out));
        QVERIFY2(run(ws, found_, tool("blender", {{"action", "render"}, {"file", "cube.blend"},
                                                  {"output", "cube.png"}}),
                     &out) == 0,
                 qPrintable(out));
        QVERIFY2(QFile(dir.filePath("cube.png")).size() > 1000, qPrintable(out));
        const QString shot = qEnvironmentVariable("FORGESTUDIO_SHOTS");
        if (!shot.isEmpty()) {
            QFile::remove(shot + "/cube.png");
            QFile::copy(dir.filePath("cube.png"), shot + "/cube.png");
        }
        for (const char* format : {"glb", "obj", "fbx", "stl"}) {
            const QString file = QStringLiteral("cube.") + format;
            QVERIFY2(run(ws, found_, tool("blender", {{"action", "export"}, {"file", "cube.blend"},
                                                      {"output", file}, {"format", format}}),
                         &out) == 0,
                     qPrintable(out));
            QVERIFY2(QFile(dir.filePath(file)).size() > 0, qPrintable(file + out));
        }
        // A script error is reported, not hidden behind exit code 0.
        put(dir.filePath("bad.py"), "raise RuntimeError('boom')\n");
        QVERIFY(run(ws, found_, tool("blender", {{"action", "run_script"}, {"script", "bad.py"}}),
                    &out) != 0);
        QVERIFY(out.contains("boom"));

        Command command;
        command.output = "cube.glb";
        command.source = "cube.blend";
        recordAsset(ws, command);
        QString manifest;
        QString error;
        QVERIFY(ws.read("assets.json", &manifest, &error));
        QVERIFY(manifest.contains("cube.glb"));
    }
};

QTEST_GUILESS_MAIN(ProgramsTest)
#include "test_programs.moc"
