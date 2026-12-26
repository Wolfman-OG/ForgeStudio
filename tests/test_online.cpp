#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "core/agent.hpp"
#include "core/endpoint.hpp"
#include "core/online_settings.hpp"
#include "fake_model.hpp"

using namespace forgestudio;

class OnlineTest : public QObject {
    Q_OBJECT
    QTemporaryDir dir_;

    static Endpoint online(const QString& url, const QByteArray& key = "sk-secret-123",
                           const QString& model = "some-model") {
        Endpoint e;
        e.online = true;
        e.chatUrl = QUrl(url);
        e.apiKey = key;
        e.model = model;
        e.label = "Test service";
        return e;
    }

private slots:
    void providersAreKnown() {
        QVERIFY(findProvider("gemini"));
        QVERIFY(findProvider("claude"));
        QVERIFY(findProvider("custom"));
        QVERIFY(!findProvider("../etc"));
        QCOMPARE(findProvider("gemini")->chatUrl,
                 QString("https://generativelanguage.googleapis.com/v1beta/openai/chat/completions"));
        QCOMPARE(findProvider("claude")->chatUrl,
                 QString("https://api.anthropic.com/v1/chat/completions"));
    }
    void localEndpointKeepsTheOldAddress() {
        const Endpoint e = localEndpoint(QUrl("http://127.0.0.1:9931"), "k");
        QCOMPARE(e.chatUrl.toString(), QString("http://127.0.0.1:9931/v1/chat/completions"));
        QVERIFY(!e.online);
        QVERIFY(endpointProblem(e).isEmpty());
    }
    void onlineEndpointRules() {
        const Provider& gemini = *findProvider("gemini");
        QVERIFY(endpointProblem(onlineEndpoint(gemini, "m", {}, "key")).isEmpty());
        QVERIFY(endpointProblem(onlineEndpoint(gemini, "m", {}, "")).contains("API key"));
        QVERIFY(endpointProblem(onlineEndpoint(gemini, "", {}, "key")).contains("model"));
        QVERIFY(endpointProblem(onlineEndpoint(gemini, "m", {}, "a\nb")).contains("one line"));
        const Provider& custom = *findProvider("custom");
        QVERIFY(endpointProblem(onlineEndpoint(custom, "m", "http://example.com/v1/chat/completions", "k"))
                    .contains("https"));
        QVERIFY(endpointProblem(onlineEndpoint(custom, "m", "https://user:pw@example.com/x", "k"))
                    .contains("password"));
        QVERIFY(endpointProblem(onlineEndpoint(custom, "m", "not a url", "k")).contains("not valid"));
        QVERIFY(endpointProblem(onlineEndpoint(custom, "m", "", "k")).contains("not valid"));
        // plain http is only allowed to this computer
        QVERIFY(endpointProblem(onlineEndpoint(custom, "m", "http://127.0.0.1:8080/chat/completions", "k"))
                    .isEmpty());
        QVERIFY(!endpointProblem(onlineEndpoint(custom, "m", "http://127.0.0.1.evil.com/x", "k")).isEmpty());
    }
    void onlineRequestUsesKeyModelAndOwnAddress() {
        FakeModel model;
        model.replies = {say("hi")};
        Workspace ws(dir_.path());
        Endpoint e = online(model.url().toString() + "/openai/chat/completions");
        Agent agent(&ws, e);
        QSignalSpy done(&agent, &Agent::finished);
        agent.send("hello");
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(done.first().at(0).toBool());
        QCOMPARE(model.requests.size(), 1);
        QVERIFY(model.heads.first().startsWith("POST /openai/chat/completions "));
        QVERIFY(model.heads.first().contains("Bearer sk-secret-123"));
        QCOMPARE(model.requests.first()["model"].toString(), QString("some-model"));
        QVERIFY(!model.requests.first().contains("chat_template_kwargs"));
        QVERIFY(model.requests.first().contains("tools"));
    }
    void localRequestIsUnchanged() {
        FakeModel model;
        model.replies = {say("hi")};
        Workspace ws(dir_.path());
        Agent agent(&ws, model.url(), "key");
        QSignalSpy done(&agent, &Agent::finished);
        agent.send("hello");
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(model.heads.first().startsWith("POST /v1/chat/completions "));
        QVERIFY(model.requests.first().contains("chat_template_kwargs"));
        QVERIFY(!model.requests.first().contains("model"));
    }
    void rejectedKeyGivesPlainMessageWithoutTheKey() {
        FakeModel model;
        model.status = "401 Unauthorized";
        model.replies = {"{\"error\":{\"message\":\"Bad key sk-secret-123\"}}"};
        Workspace ws(dir_.path());
        Agent agent(&ws, online(model.url().toString() + "/chat/completions"));
        QSignalSpy done(&agent, &Agent::finished);
        agent.send("hello");
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(!done.first().at(0).toBool());
        const QString error = done.first().at(1).toString();
        QVERIFY2(error.contains("did not accept the API key"), qPrintable(error));
        QVERIFY2(!error.contains("sk-secret-123"), qPrintable(error));
    }
    void tooManyRequestsAndMissingModel() {
        for (const auto& [status, text] : {std::pair<QByteArray, QString>{"429 Too Many Requests", "too many requests"},
                                           {"404 Not Found", "did not find that model"}}) {
            FakeModel model;
            model.status = status;
            model.replies = {"{\"error\":{\"message\":\"x\"}}"};
            Workspace ws(dir_.path());
            Agent agent(&ws, online(model.url().toString() + "/chat/completions"));
            QSignalSpy done(&agent, &Agent::finished);
            agent.send("hello");
            QTRY_COMPARE(done.count(), 1);
            QVERIFY(done.first().at(1).toString().contains(text));
        }
    }
    void unsafeEndpointSendsNothing() {
        FakeModel model;
        model.replies = {say("hi")};
        Workspace ws(dir_.path());
        Agent agent(&ws, online("http://example.com/chat/completions"));
        QSignalSpy done(&agent, &Agent::finished);
        agent.send("hello");
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(!done.first().at(0).toBool());
        QVERIFY(done.first().at(1).toString().contains("https"));
        QCOMPARE(model.requests.size(), 0);
    }
    void settingsRoundTripAndKeyFile() {
        const QString folder = dir_.filePath("cfg");
        OnlineSettings settings(folder);
        OnlineSettings::Saved saved;
        saved.provider = "claude";
        saved.model = "m";
        saved.consented = {"claude", "nonsense"};
        QVERIFY(settings.save(saved));
        const auto loaded = settings.load();
        QCOMPARE(loaded.provider, QString("claude"));
        QCOMPARE(loaded.consented, QStringList{"claude"});  // unknown ids are dropped

        QVERIFY(settings.key("claude").isEmpty());
        QVERIFY(settings.saveKey("claude", "sk-abc"));
        QCOMPARE(settings.key("claude"), QByteArray("sk-abc"));
        const QFileInfo info(folder + "/keys/claude.key");
        QVERIFY(info.exists());
        QCOMPARE(info.permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther |
                                       QFile::WriteOther),
                 QFileDevice::Permissions());
        settings.forgetKey("claude");
        QVERIFY(settings.key("claude").isEmpty());
        QVERIFY(!QFileInfo::exists(folder + "/keys/claude.key"));
    }
    void keyNamesCannotEscapeTheFolder() {
        OnlineSettings settings(dir_.filePath("cfg2"));
        QVERIFY(!settings.saveKey("../../evil", "k"));
        QVERIFY(!settings.saveKey("", "k"));
        QVERIFY(settings.key("../../evil").isEmpty());
    }
};

QTEST_GUILESS_MAIN(OnlineTest)
#include "test_online.moc"
