#include "ui/chat_panel.hpp"

#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSplitter>
#include <QVBoxLayout>

#include "core/diff.hpp"
#include "ui/review_panel.hpp"

namespace forgestudio {
namespace {

QPlainTextEdit* readOnlyText(const char* name, const QString& placeholder, QWidget* parent) {
    auto* edit = new QPlainTextEdit(parent);
    edit->setObjectName(QLatin1String(name));
    edit->setReadOnly(true);
    edit->setPlaceholderText(placeholder);
    return edit;
}

}  // namespace

ChatPanel::ChatPanel(QWidget* parent) : QWidget(parent) {
    folder_ = new QLabel(QStringLiteral("No folder chosen"), this);
    folder_->setTextFormat(Qt::PlainText);
    choose_ = new QPushButton(QStringLiteral("Choose folder…"), this);
    clear_ = new QPushButton(QStringLiteral("New conversation"), this);
    transcript_ = readOnlyText("transcript", QStringLiteral("To begin, choose a project folder with “Choose folder…”."), this);
    toolLog_ = readOnlyText("toolLog", QStringLiteral("File actions appear here."), this);
    review_ = new ReviewPanel(this);
    review_->setObjectName(QStringLiteral("review"));
    review_->hide();
    input_ = new QPlainTextEdit(this);
    input_->setObjectName(QStringLiteral("input"));
    input_->setPlaceholderText(QStringLiteral("Ask for something (Ctrl+Enter sends)"));
    input_->setMaximumHeight(90);
    send_ = new QPushButton(QStringLiteral("Send"), this);
    send_->setObjectName(QStringLiteral("send"));

    auto* top = new QHBoxLayout;
    top->addWidget(folder_, 1);
    top->addWidget(choose_);
    top->addWidget(clear_);
    auto* views = new QSplitter(Qt::Horizontal, this);
    views->addWidget(transcript_);
    views->addWidget(toolLog_);
    views->addWidget(review_);
    views->setStretchFactor(0, 3);
    views->setStretchFactor(1, 1);
    views->setStretchFactor(2, 4);
    views->setSizes({600, 300, 600});
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(input_, 1);
    bottom->addWidget(send_);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(views, 1);
    layout->addLayout(bottom);

    connect(choose_, &QPushButton::clicked, this, &ChatPanel::chooseWorkspace);
    connect(clear_, &QPushButton::clicked, this, &ChatPanel::newConversation);
    connect(send_, &QPushButton::clicked, this, &ChatPanel::sendOrStop);
    auto* shortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), input_);
    shortcut->setContext(Qt::WidgetShortcut);
    connect(shortcut, &QShortcut::activated, this, [this] {
        if (!busy()) {
            sendOrStop();
        }
    });
    connect(input_, &QPlainTextEdit::textChanged, this, &ChatPanel::update);
    connect(review_, &ReviewPanel::decided, this, [this](bool approved) {
        review_->hide();
        toolLog_->show();
        if (agent_) {
            toolLog_->appendPlainText(approved ? QStringLiteral("  you approved")
                                               : QStringLiteral("  you rejected"));
            agent_->approve(approved);
        }
    });
    update();
}

ChatPanel::~ChatPanel() {
    if (agent_) {
        agent_->disconnect(this);
        agent_->cancel();
    }
}

bool ChatPanel::setWorkspace(const QString& path, QString* error) {
    const QString root = QDir(path).canonicalPath();
    const QString home = QDir::home().canonicalPath();
    const QString prefix = root.endsWith('/') ? root : root + '/';
    if (!root.isEmpty() && (root == home || home.startsWith(prefix))) {
        *error = QStringLiteral(
            "Choose a project folder, not your home folder or one that contains it.");
        return false;
    }
    auto workspace = std::make_unique<Workspace>(path);
    if (root.isEmpty() || !workspace->isOpen()) {
        *error = QStringLiteral("Cannot open the folder %1").arg(visible(path));
        return false;
    }
    if (agent_) {
        agent_->disconnect(this);
        agent_.reset();
    }
    workspace_ = std::move(workspace);
    folder_->setText(QStringLiteral("Folder: %1").arg(visible(workspace_->root())));
    transcript_->setPlaceholderText(QStringLiteral("Ask for something in the box below."));
    transcript_->clear();
    toolLog_->clear();
    createAgent();
    return true;
}

void ChatPanel::chooseWorkspace() {
    const QString path = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Folder the model may work in"),
        workspace_ ? workspace_->root() : QDir::homePath());
    QString error;
    if (!path.isEmpty() && !setWorkspace(path, &error)) {
        QMessageBox::warning(this, QStringLiteral("ForgeStudio"), error);
    }
}

void ChatPanel::connectModel(const QUrl& baseUrl, const QByteArray& apiKey) {
    connectEndpoint(localEndpoint(baseUrl, apiKey));
}

void ChatPanel::connectEndpoint(const Endpoint& endpoint) {
    endpoint_ = endpoint;
    connected_ = true;
    if (!transcript_->toPlainText().isEmpty()) {
        append(endpoint.online
                   ? QStringLiteral("\n— Now using %1; it has not seen the above. —\n")
                         .arg(endpoint.label)
                   : QStringLiteral("\n— The model restarted; it has forgotten the above. —\n"));
    }
    createAgent();
}

void ChatPanel::disconnectModel() {
    if (agent_) {
        agent_->cancel();  // updates the view through finished()
        agent_.reset();
    }
    connected_ = false;
    endpoint_ = {};
    update();
}

void ChatPanel::newConversation() {
    if (agent_) {
        agent_->reset();
    }
    transcript_->clear();
    toolLog_->clear();
}

void ChatPanel::createAgent() {
    agent_.reset();
    if (!workspace_ || !connected_) {
        update();
        return;
    }
    agent_ = std::make_unique<Agent>(workspace_.get(), endpoint_);
    connect(agent_.get(), &Agent::textReceived, this, &ChatPanel::append);
    connect(agent_.get(), &Agent::toolStarted, this,
            [this](const QString& name, const QString& path) {
                toolLog_->appendPlainText(visible(name + ' ' + path));
            });
    connect(agent_.get(), &Agent::toolFinished, this,
            [this](const QString&, bool ok, const QString& result) {
                toolLog_->appendPlainText(
                    ok ? QStringLiteral("  done")
                       : QStringLiteral("  ") + visible(result.left(300)));
            });
    connect(agent_.get(), &Agent::approvalRequested, this,
            [this](const QString& path, const QString& before, const QString& after) {
                toolLog_->hide();  // give the change room
                review_->show(path, before, after);
            });
    connect(agent_.get(), &Agent::finished, this, [this](bool, const QString& error) {
        review_->hide();
        toolLog_->show();
        if (!error.isEmpty()) {
            append(QStringLiteral("\n[%1]").arg(error));
        }
        append(QStringLiteral("\n"));
        update();
        emit busyChanged(false);
    });
    update();
}

void ChatPanel::sendOrStop() {
    if (!agent_) {
        return;
    }
    if (agent_->busy()) {
        agent_->cancel();
        return;
    }
    const QString text = input_->toPlainText().trimmed();
    if (text.isEmpty()) {
        return;
    }
    input_->clear();
    append(QStringLiteral("\nYou: %1\n\n").arg(text));
    agent_->send(text);
    update();
    emit busyChanged(true);
}

// Model output is plain text; it is never interpreted as markup.
void ChatPanel::append(const QString& text) {
    QScrollBar* bar = transcript_->verticalScrollBar();
    const bool atEnd = bar->value() >= bar->maximum() - 4;
    QTextCursor cursor(transcript_->document());
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(text);
    if (atEnd) {
        bar->setValue(bar->maximum());
    }
}

void ChatPanel::update() {
    const bool working = busy();
    send_->setText(working ? QStringLiteral("Stop") : QStringLiteral("Send"));
    send_->setEnabled(working || (agent_ && !input_->toPlainText().trimmed().isEmpty()));
    choose_->setEnabled(!working);
    clear_->setEnabled(!working);
    QWidget::update();
}

}  // namespace forgestudio
