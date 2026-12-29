#include <QSignalSpy>
#include <QTest>

#include "core/agent.hpp"
#include "core/mcp_client.hpp"
#include "core/mcp_tools.hpp"
#include "fake_model.hpp"

using namespace forgestudio;

namespace {
QString server() {
#ifdef Q_OS_WIN
    return QStringLiteral("python \"" SOURCE_DIR "/tests/fake_mcp_server.py\"");
#else
    return QStringLiteral("python3 \"" SOURCE_DIR "/tests/fake_mcp_server.py\"");
#endif
}
}  // namespace

class McpTest : public QObject {
    Q_OBJECT
private slots:
    void listsAndCalls() {
        McpClient client;
        QSignalSpy ready(&client, &McpClient::readyChanged);
        client.start(server());
        QVERIFY(ready.wait(20000));
        QCOMPARE(client.tools().size(), 4);

        QSignalSpy called(&client, &McpClient::called);
        client.call("execute_blender_code", {{"code", "cube"}});
        QVERIFY(called.wait(5000));
        QCOMPARE(called.last().at(0).toBool(), true);
        QCOMPARE(called.last().at(1).toString(), QString("ran execute_blender_code cube"));

        client.call("render_thumbnail", {});
        QVERIFY(called.wait(5000));
        QFile image(called.last().at(2).toString());
        QVERIFY(image.open(QIODevice::ReadOnly));
        QCOMPARE(image.readAll(), QByteArray("png-bytes"));

        client.call("execute_blender_code", {{"code", "bad"}});
        QVERIFY(called.wait(5000));
        QCOMPARE(called.last().at(0).toBool(), false);

        client.call("execute_blender_code", {{"code", "hang"}}, 300);
        QVERIFY(called.wait(5000));
        QCOMPARE(called.last().at(0).toBool(), false);

        QSignalSpy failed(&client, &McpClient::failed);
        client.call("execute_blender_code", {{"code", "crash"}});
        QVERIFY(failed.wait(5000));
        QVERIFY(failed.first().at(0).toString().contains("boom"));
        QCOMPARE(called.last().at(0).toBool(), false);
        QVERIFY(!client.ready());
    }

    void reportsAMissingProgram() {
        McpClient client;
        QSignalSpy failed(&client, &McpClient::failed);
        client.start("no-such-program-xyz --flag");
        QCOMPARE(failed.size(), 1);
    }

    void describesTools() {
        McpClient client;
        QSignalSpy ready(&client, &McpClient::readyChanged);
        client.start(server());
        QVERIFY(ready.wait(20000));
        const QJsonArray all = mcpSchemas(client.tools(), false);
        QCOMPARE(all.size(), 3);  // not the _for_cli one
        QCOMPARE(mcpSchemas(client.tools(), true).size(), 2);
        const QJsonObject parameters =
            all[0].toObject()["function"].toObject()["parameters"].toObject();
        QVERIFY(!parameters.contains("title"));
        QVERIFY(parameters["properties"].toObject().contains("title"));
        QVERIFY(!mcpReadOnly(client.tool("execute_blender_code")));
        QVERIFY(mcpReadOnly(client.tool("get_objects_summary")));
    }

    void agentAsksBeforeRunningCode() {
        McpClient client;
        QSignalSpy ready(&client, &McpClient::readyChanged);
        client.start(server());
        QVERIFY(ready.wait(20000));
        for (const bool allowed : {false, true}) {
            FakeModel model;
            model.replies = {call("mcp_execute_blender_code", "{\"code\":\"cube\"}"), say("ok")};
            QTemporaryDir dir;
            Workspace workspace(dir.path());
            Agent agent(&workspace, model.url(), "key");
            Programs programs;
            programs.blender = "blender";
            agent.setPrograms(programs);
            agent.setMcp(&client);
            QString shown;
            connect(&agent, &Agent::commandRequested, this,
                    [&](const QString&, const QString& details) {
                        shown = details;
                        agent.approve(allowed);
                    });
            QSignalSpy done(&agent, &Agent::finished);
            agent.send("make a cube");
            QVERIFY(done.wait(10000));
            QVERIFY(shown.contains("cube"));
            const QString result =
                agent.history()[3].toObject()["content"].toString();
            QCOMPARE(result.contains("ran execute_blender_code cube"), allowed);
        }
    }
};

QTEST_GUILESS_MAIN(McpTest)
#include "test_mcp.moc"
