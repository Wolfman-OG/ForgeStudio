#include "ui/chat_panel.hpp"

#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSplitter>
#include <QStandardPaths>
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
    privateDir_ = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    status_ = new QLabel(this);
    status_->setObjectName(QStringLiteral("status"));
    status_->setTextFormat(Qt::PlainText);
    status_->hide();
    timer_.setInterval(1000);
    connect(&timer_, &QTimer::timeout, this, &ChatPanel::tick);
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

    allowPrograms_ = new QCheckBox(
        QStringLiteral("Let the model run builds, Blender and VS Code (you approve each one)"),
        this);
    allowPrograms_->setObjectName(QStringLiteral("allowPrograms"));
    connect(allowPrograms_, &QCheckBox::toggled, this, [this] { applyPrograms(); });

    auto* top = new QHBoxLayout;
    top->addWidget(folder_, 1);
    top->addWidget(choose_);
    top->addWidget(clear_);
    auto* openCode = new QPushButton(QStringLiteral("Open in VS Code"), this);
    openCode->setObjectName(QStringLiteral("openCode"));
    auto* openBlender = new QPushButton(QStringLiteral("Open in Blender"), this);
    openBlender->setObjectName(QStringLiteral("openBlender"));
    top->addWidget(openCode);
    top->addWidget(openBlender);
    connect(openCode, &QPushButton::clicked, this, &ChatPanel::openInCode);
    connect(openBlender, &QPushButton::clicked, this, &ChatPanel::openInBlender);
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
    quickChat_ = new QCheckBox(
        QStringLiteral("Quick chat: faster answers, but the model cannot read or change files"),
        this);
    quickChat_->setObjectName(QStringLiteral("quickChat"));
    connect(quickChat_, &QCheckBox::toggled, this, [this] {
        applyPrograms();
        update();
    });
    layout->addWidget(allowPrograms_);
    layout->addWidget(quickChat_);
    layout->addWidget(views, 1);
    layout->addWidget(status_);
    layout->addLayout(bottom);

    connect(&mcp_, &McpClient::readyChanged, this, [this] {
        toolLog_->appendPlainText(QStringLiteral("Live Blender server started."));
        if (agent_ && !agent_->busy()) {
            agent_->warmUp();  // there are more tools to read now
        }
    });
    connect(&mcp_, &McpClient::failed, this, [this](const QString& why) {
        toolLog_->appendPlainText(
            QStringLiteral("Live Blender is not available, using the background one.\n%1")
                .arg(why.left(600)));
    });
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
            showActivity(QStringLiteral("Working"));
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
    // A whole drive is refused too: on Windows another drive does not contain the home folder.
    if (!root.isEmpty() && (QDir(root).isRoot() || root == home || home.startsWith(prefix))) {
        *error = QStringLiteral(
            "Choose a project folder, not your home folder or one that contains it.");
        return false;
    }
    const QString secret = QDir(privateDir_).canonicalPath();
    if (!root.isEmpty() && !secret.isEmpty() &&
        (root == secret || root.startsWith(secret + '/') || secret.startsWith(prefix))) {
        *error = QStringLiteral("That folder holds ForgeStudio's own settings. Choose another.");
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

void ChatPanel::connectModel(const Endpoint& endpoint) {
    disconnectModel();
    endpoint_ = endpoint;
    if (!transcript_->toPlainText().isEmpty()) {
        append(QStringLiteral("\n— The model below has not seen the conversation above. —\n"));
    }
    createAgent();
}

void ChatPanel::connectModel(const QUrl& baseUrl, const QByteArray& apiKey) {
    connectModel(Endpoint{QStringLiteral("local"), QUrl(baseUrl.toString() + "/v1"), apiKey, {}});
}

void ChatPanel::disconnectModel() {
    if (agent_) {
        agent_->cancel();  // updates the view through finished()
        agent_.reset();
    }
    status_->hide();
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
    status_->hide();
    if (!workspace_ || endpoint_.base.isEmpty()) {
        update();
        return;
    }
    agent_ = std::make_unique<Agent>(workspace_.get(), endpoint_);
    connect(agent_.get(), &Agent::activity, this, &ChatPanel::showActivity);
    connect(agent_.get(), &Agent::warmUpProgress, this, [this](int percent) {
        if (busy()) {
            return;  // the question's own status is showing
        }
        status_->setVisible(percent >= 0);
        status_->setText(QStringLiteral("Getting the model ready… %1% (you can already type)")
                             .arg(percent));
    });
    connect(agent_.get(), &Agent::imageProduced, this, &ChatPanel::showImage);
    connect(agent_.get(), &Agent::commandRequested, this,
            [this](const QString& title, const QString& details) {
                toolLog_->hide();
                review_->showCommand(title, details);
                showActivity(QStringLiteral("Waiting for you to approve or reject"));
            });
    applyPrograms();
    connect(agent_.get(), &Agent::textReceived, this, &ChatPanel::append);
    connect(agent_.get(), &Agent::toolStarted, this,
            [this](const QString& name, const QString& path) {
                toolLog_->appendPlainText(visible(name + ' ' + path));
                showActivity(QStringLiteral("Working with files"));
            });
    connect(agent_.get(), &Agent::toolFinished, this,
            [this](const QString& name, bool ok, const QString& result) {
                if ((name == "run_build" || name == "blender" || name == "vscode") &&
                    (result.contains("Exit code") || !ok)) {
                    // Show how the program ended; its last lines say why.
                    QStringList lines = result.trimmed().split('\n');
                    lines = lines.mid(0, 2) + lines.mid(qMax(2, lines.size() - 8));
                    for (const QString& line : lines) {
                        toolLog_->appendPlainText(QStringLiteral("  ") + visible(line.left(200)));
                    }
                    return;
                }
                toolLog_->appendPlainText(
                    ok ? QStringLiteral("  done")
                       : QStringLiteral("  ") + visible(result.left(300)));
            });
    connect(agent_.get(), &Agent::approvalRequested, this,
            [this](const QString& path, const QString& before, const QString& after) {
                toolLog_->hide();  // give the change room
                review_->show(path, before, after);
                showActivity(QStringLiteral("Waiting for you to approve or reject"));
            });
    connect(agent_.get(), &Agent::finished, this, [this](bool, const QString& error) {
        review_->hide();
        toolLog_->show();
        timer_.stop();
        status_->hide();
        if (!error.isEmpty()) {
            append(QStringLiteral("\n[%1]").arg(error));
        }
        append(QStringLiteral("\n"));
        update();
        emit busyChanged(false);
    });
    update();
}

void ChatPanel::setPrograms(const Programs& programs) {
    programs_ = programs;
    detected_ = true;
    applyPrograms();
}

void ChatPanel::setConnections(const QString& blender, const QString& code) {
    if (blender == blenderPath_ && code == codePath_) {
        return;
    }
    blenderPath_ = blender;
    codePath_ = code;
    detected_ = false;
    applyPrograms();
}

void ChatPanel::setBlenderServer(const QString& command) {
    if (command == mcpCommand_) {
        return;
    }
    mcpCommand_ = command;
    applyMcp();
}

void ChatPanel::applyMcp() {
    const bool wanted = allowPrograms_->isChecked() && !quickChat_->isChecked() &&
                        !mcpCommand_.isEmpty();
    if (!wanted) {
        mcp_.stop();
        mcpStarted_.clear();
    } else if (mcpStarted_ != mcpCommand_ || !mcp_.running()) {
        mcpStarted_ = mcpCommand_;
        mcp_.start(mcpCommand_);
    }
    if (agent_) {
        agent_->setMcp(&mcp_);
    }
}

void ChatPanel::openInCode() {
    if (workspace_) {
        launch(findProgram(QStringLiteral("code"), codePath_), {workspace_->root()},
               QStringLiteral("VS Code"));
    }
}

void ChatPanel::openInBlender() {
    if (!workspace_) {
        return;
    }
    // The newest .blend file in the folder, with scripts inside it switched off.
    QStringList arguments{QStringLiteral("--disable-autoexec")};
    const auto files = QDir(workspace_->root())
                           .entryInfoList({QStringLiteral("*.blend")},
                                          QDir::Files | QDir::NoSymLinks, QDir::Time);
    if (!files.isEmpty()) {
        arguments << files.first().absoluteFilePath();
    }
    launch(findProgram(QStringLiteral("blender"), blenderPath_), arguments,
           QStringLiteral("Blender"));
}

void ChatPanel::launch(const QString& program, const QStringList& arguments,
                       const QString& name) {
    if (program.isEmpty() ||
        !QProcess::startDetached(program, arguments, workspace_->root())) {
        QMessageBox::warning(
            this, QStringLiteral("ForgeStudio"),
            QStringLiteral("%1 could not be started. Check Settings > Connections.").arg(name));
    }
}

void ChatPanel::applyPrograms() {
    const bool allowed = allowPrograms_->isChecked();
    if (allowed && !detected_) {
        programs_ = detectPrograms(blenderPath_, codePath_);
        detected_ = true;
    }
    applyMcp();
    if (agent_) {
        agent_->setPrograms(allowed ? programs_ : Programs(), {privateDir_});
        agent_->setToolsEnabled(!quickChat_->isChecked());
        agent_->warmUp();
    }
}

void ChatPanel::showImage(const QString& path) {
    const QPixmap image(path);
    if (image.isNull()) {
        return;
    }
    auto* dialog = new QDialog(this);
    dialog->setObjectName(QStringLiteral("preview"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(visible(path));
    auto* label = new QLabel(dialog);
    label->setPixmap(image.width() > 900 || image.height() > 600
                         ? image.scaled(900, 600, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                         : image);
    auto* layout = new QVBoxLayout(dialog);
    layout->addWidget(label);
    dialog->show();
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
    elapsed_.start();
    timer_.start();
    agent_->send(text);
    update();
    emit busyChanged(true);
}

void ChatPanel::showActivity(const QString& what) {
    activity_ = what;
    status_->show();
    tick();
}

void ChatPanel::tick() {
    const qint64 seconds = elapsed_.isValid() ? elapsed_.elapsed() / 1000 : 0;
    status_->setText(QStringLiteral("%1… %2:%3")
                         .arg(activity_)
                         .arg(seconds / 60)
                         .arg(seconds % 60, 2, 10, QLatin1Char('0')));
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
    allowPrograms_->setEnabled(!working && !quickChat_->isChecked());
    quickChat_->setEnabled(!working);
    QWidget::update();
    for (const char* name : {"openCode", "openBlender"}) {
        findChild<QPushButton*>(QLatin1String(name))->setEnabled(workspace_ != nullptr);
    }
}

}  // namespace forgestudio
