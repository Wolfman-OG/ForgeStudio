#pragma once

#include <QUrl>
#include <QWidget>

#include <memory>

#include "core/agent.hpp"

class QLabel;
class QPlainTextEdit;
class QPushButton;

namespace forgestudio {

class ReviewPanel;

// Workspace picker, conversation, tool log and change approval.
class ChatPanel : public QWidget {
    Q_OBJECT
public:
    explicit ChatPanel(QWidget* parent = nullptr);
    ~ChatPanel() override;

    bool setWorkspace(const QString& path, QString* error);
    void connectModel(const QUrl& baseUrl, const QByteArray& apiKey);
    void connectEndpoint(const Endpoint& endpoint);  // local or online
    void disconnectModel();
    bool busy() const { return agent_ && agent_->busy(); }

signals:
    void busyChanged(bool busy);

private:
    void chooseWorkspace();
    void newConversation();
    void createAgent();
    void sendOrStop();
    void append(const QString& text);
    void update();

    Endpoint endpoint_;
    bool connected_ = false;
    std::unique_ptr<Workspace> workspace_;  // outlives agent_, which points at it
    std::unique_ptr<Agent> agent_;
    QLabel* folder_;
    QPushButton* choose_;
    QPushButton* clear_;
    QPlainTextEdit* transcript_;
    QPlainTextEdit* toolLog_;
    ReviewPanel* review_;
    QPlainTextEdit* input_;
    QPushButton* send_;
};

}  // namespace forgestudio
