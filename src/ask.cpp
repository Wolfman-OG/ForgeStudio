#include "ask.hpp"

#include <QCoreApplication>
#include <QTextStream>

#include <cstdio>
#include <memory>

#include "core/agent.hpp"
#include "core/server.hpp"

namespace forgestudio {

int runAsk(const QString& dataDir, const QString& workspacePath, const QString& prompt,
           bool allowWrites) {
    QTextStream out(stdout);
    QTextStream err(stderr);
    QString error;
    const ServerConfig config = serverConfig(dataDir, &error);
    Workspace workspace(workspacePath);
    if (error.isEmpty() && !workspace.isOpen()) {
        error = QStringLiteral("--ask needs --workspace <dir>");
    }
    if (!error.isEmpty()) {
        err << error << '\n';
        return 1;
    }

    ServerSupervisor server;
    std::unique_ptr<Agent> agent;
    int result = 1;

    QObject::connect(&server, &ServerSupervisor::stopped, &server, [&](const QString& reason) {
        if (!reason.isEmpty()) {
            err << reason << '\n';
            err.flush();
            result = 1;
        }
        QCoreApplication::exit(result);
    });
    QObject::connect(&server, &ServerSupervisor::ready, &server, [&] {
        agent = std::make_unique<Agent>(&workspace, server.baseUrl(), server.apiKey());
        QObject::connect(agent.get(), &Agent::textReceived, &server, [&](const QString& text) {
            out << text;
            out.flush();
        });
        QObject::connect(agent.get(), &Agent::toolStarted, &server,
                         [&](const QString& name, const QString& path) {
                             out << "\n[" << name << ' ' << path << "]\n";
                             out.flush();
                         });
        QObject::connect(agent.get(), &Agent::toolFinished, &server,
                         [&](const QString&, bool ok, const QString& text) {
                             if (!ok) {
                                 out << text << '\n';
                                 out.flush();
                             }
                         });
        QObject::connect(agent.get(), &Agent::approvalRequested, &server,
                         [&](const QString& path, const QString&, const QString&) {
                             out << (allowWrites ? "Allowed change to " : "Refused change to ")
                                 << path << (allowWrites ? "" : " (use --allow-writes)") << '\n';
                             out.flush();
                             agent->approve(allowWrites);
                         });
        QObject::connect(agent.get(), &Agent::finished, &server,
                         [&](bool ok, const QString& reason) {
                             out << '\n';
                             out.flush();
                             if (!reason.isEmpty()) {
                                 err << reason << '\n';
                                 err.flush();
                             }
                             result = ok ? 0 : 1;
                             server.stop();
                         });
        agent->send(prompt);
    });
    QMetaObject::invokeMethod(&server, [&] { server.start(config); }, Qt::QueuedConnection);
    return QCoreApplication::exec();
}

int runAskOnline(const QString& workspacePath, const QString& prompt, bool allowWrites,
                 const Endpoint& endpoint) {
    QTextStream out(stdout);
    QTextStream err(stderr);
    Workspace workspace(workspacePath);
    if (!workspace.isOpen()) {
        err << "--ask needs --workspace <dir>\n";
        return 1;
    }
    if (const QString problem = endpointProblem(endpoint); !problem.isEmpty()) {
        err << problem << '\n';
        return 1;
    }
    Agent agent(&workspace, endpoint);
    int result = 1;
    QObject::connect(&agent, &Agent::textReceived, &agent, [&](const QString& text) {
        out << text;
        out.flush();
    });
    QObject::connect(&agent, &Agent::toolStarted, &agent,
                     [&](const QString& name, const QString& path) {
                         out << "\n[" << name << ' ' << path << "]\n";
                         out.flush();
                     });
    QObject::connect(&agent, &Agent::approvalRequested, &agent,
                     [&](const QString& path, const QString&, const QString&) {
                         out << (allowWrites ? "Allowed change to " : "Refused change to ") << path
                             << (allowWrites ? "" : " (use --allow-writes)") << '\n';
                         out.flush();
                         agent.approve(allowWrites);
                     });
    QObject::connect(&agent, &Agent::finished, &agent, [&](bool ok, const QString& reason) {
        out << '\n';
        out.flush();
        if (!reason.isEmpty()) {
            err << reason << '\n';
            err.flush();
        }
        result = ok ? 0 : 1;
        QCoreApplication::exit(result);
    });
    QMetaObject::invokeMethod(&agent, [&] { agent.send(prompt); }, Qt::QueuedConnection);
    return QCoreApplication::exec();
}

}  // namespace forgestudio
