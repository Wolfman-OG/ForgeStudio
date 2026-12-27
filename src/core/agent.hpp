#pragma once

#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>

#include "core/chat_stream.hpp"
#include "core/provider.hpp"
#include "core/tools.hpp"

class QNetworkReply;

namespace forgestudio {

// The chat and tool loop. File changes happen only after approve(true); if nothing is
// connected to approvalRequested(), they are refused.
class Agent : public QObject {
    Q_OBJECT
public:
    static constexpr int kMaxRounds = 8;    // model requests per user message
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

signals:
    void activity(const QString& what);  // what the model is doing, for a status line
    void textReceived(const QString& text);
    void toolStarted(const QString& name, const QString& path);
    void toolFinished(const QString& name, bool ok, const QString& result);
    void approvalRequested(const QString& path, const QString& before, const QString& after);
    void finished(bool ok, const QString& error);

private:
    void request();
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
    QString waitingBefore_;
    bool awaitingApproval_ = false;
    bool busy_ = false;
};

}  // namespace forgestudio
