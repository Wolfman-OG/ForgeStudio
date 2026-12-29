#pragma once

#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>

#include "core/chat_stream.hpp"
#include "core/mcp_client.hpp"
#include "core/programs.hpp"
#include "core/provider.hpp"
#include "core/tools.hpp"

class QNetworkReply;

namespace forgestudio {

// The chat and tool loop. File changes and programs happen only after approve(true); if nothing
// is connected to the matching request signal, they are refused.
class Agent : public QObject {
    Q_OBJECT
public:
    static constexpr int kMaxRounds = 16;   // model requests per user message
    static constexpr int kMaxFailures = 3;  // failed tool calls in a row

    Agent(Workspace* workspace, Endpoint endpoint, QObject* parent = nullptr);
    // The local llama-server at `baseUrl`.
    Agent(Workspace* workspace, const QUrl& baseUrl, const QByteArray& apiKey,
          QObject* parent = nullptr);

    bool busy() const { return busy_; }
    void send(const QString& text);
    void cancel();
    void reset();  // forget the conversation
    void approve(bool allowed);
    QJsonArray history() const { return messages_; }
    // Off ("quick chat"): no tool descriptions are sent, so there is much less to read.
    void setToolsEnabled(bool enabled) { tools_ = enabled; }
    // Has a local model read the instructions and tools ahead of the first question, so that
    // llama-server can reuse them. Does nothing for an online model, which may charge.
    void warmUp();
    bool warmingUp() const { return warm_ != nullptr; }
    // Offers the model these programs; none by default. They cannot see `hidden` folders.
    void setPrograms(const Programs& programs, const QStringList& hidden = {});

    // Offers the tools of a running MCP server too; null for none. Not owned.
    void setMcp(McpClient* mcp);

signals:
    void warmUpProgress(int percent);  // -1 when it is over
    void activity(const QString& what);  // what the model is doing, for a status line
    void textReceived(const QString& text);
    void toolStarted(const QString& name, const QString& path);
    void toolFinished(const QString& name, bool ok, const QString& result);
    void approvalRequested(const QString& path, const QString& before, const QString& after);
    void commandRequested(const QString& title, const QString& details);
    void imageProduced(const QString& path);
    void finished(bool ok, const QString& error);

private:
    void offerCommand(const ToolCall& call);
    void commandFinished(int code, const QString& output);
    void mcpTool(const QString& name, const QString& arguments);
    void mcpFinished(bool ok, const QString& text, const QString& image);
    void request();
    QJsonObject requestBody(QJsonArray messages) const;
    QNetworkReply* post(const QJsonObject& body);
    void readReply();
    void replyFinished();
    void nextTool();
    void toolResult(const QString& text, bool ok);
    void answerPendingCalls(const QString& text);
    void end(bool ok, const QString& error);

    Workspace* workspace_;
    Endpoint endpoint_;
    QNetworkAccessManager network_;
    QNetworkReply* reply_ = nullptr;
    ChatStream stream_;
    QByteArray errorBody_;
    QJsonArray messages_;
    QJsonArray calls_;  // tool calls of the current reply
    int nextCall_ = 0;
    int rounds_ = 0;
    int failures_ = 0;
    int turn_ = 0;  // ignores queued work from a cancelled turn
    ToolCall waiting_;
    Programs programs_;
    QStringList hidden_;
    Command command_;  // the one waiting for approval or running
    CommandRunner runner_;
    McpClient* mcp_ = nullptr;
    QString mcpName_;  // the MCP call waiting for approval or running; else empty
    QJsonObject mcpArguments_;
    bool mcpRunning_ = false;
    QString waitingBefore_;
    bool awaitingApproval_ = false;
    bool busy_ = false;
    bool tools_ = true;
    bool pending_ = false;  // a question is waiting for the warm-up to end
    QNetworkReply* warm_ = nullptr;
    ChatStream warmStream_;
};

}  // namespace forgestudio
