#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QUrl>
#include <QWidget>

#include <memory>

#include "core/agent.hpp"

class QCheckBox;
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
    void connectModel(const Endpoint& endpoint);
    // The local llama-server at `baseUrl`.
    void connectModel(const QUrl& baseUrl, const QByteArray& apiKey);
    void disconnectModel();
    bool busy() const { return agent_ && agent_->busy(); }
    // For tests; otherwise the installed programs are looked up when first allowed.
    void setPrograms(const Programs& programs);
    // Also used by the File menu.
    void chooseWorkspace();
    void newConversation();
    // Paths chosen in Settings; empty means find the program automatically.
    void setConnections(const QString& blender, const QString& code);
    // Command of Blender's MCP server; empty for none. It runs only while programs are allowed.
    void setBlenderServer(const QString& command);

signals:
    void busyChanged(bool busy);

private:
    void createAgent();
    void sendOrStop();
    void append(const QString& text);
    void update();
    void showActivity(const QString& what);
    void tick();
    void applyPrograms();
    void applyMcp();
    void openInCode();
    void openInBlender();
    void launch(const QString& program, const QStringList& arguments, const QString& name);
    void showImage(const QString& path);

    Endpoint endpoint_;  // base is empty when no model is connected
    QString privateDir_;  // holds the API key; never a workspace
    QString activity_;
    QElapsedTimer elapsed_;
    QTimer timer_;
    QLabel* status_;
    QCheckBox* allowPrograms_;
    QCheckBox* quickChat_;
    QString blenderPath_;
    QString codePath_;
    Programs programs_;
    bool detected_ = false;
    std::unique_ptr<Workspace> workspace_;  // outlives agent_, which points at it
    McpClient mcp_;  // before agent_, which points at it
    QString mcpCommand_;
    QString mcpStarted_;  // the command it was last started with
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
