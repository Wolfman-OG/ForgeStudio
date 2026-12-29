#include "ui/settings_dialog.hpp"

#include "core/locate.hpp"
#include "core/mcp_client.hpp"
#include "core/programs.hpp"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

#include <memory>

namespace forgestudio {

SettingsDialog::SettingsDialog(const Settings& settings, const QString& modelSummary,
                               QWidget* parent)
    : QDialog(parent), theme_(settings.theme) {
    setWindowTitle(QStringLiteral("Settings"));
    resize(660, 600);
    auto* tabs = new QTabWidget(this);
    tabs->setObjectName(QStringLiteral("tabs"));

    auto* models = new QWidget(tabs);
    auto* modelLayout = new QVBoxLayout(models);
    auto* current = new QLabel(modelSummary, models);
    current->setTextFormat(Qt::PlainText);
    current->setWordWrap(true);
    auto* local = new QPushButton(QStringLiteral("Local models…"), models);
    local->setObjectName(QStringLiteral("localModels"));
    auto* online = new QPushButton(QStringLiteral("Local or online…"), models);
    modelLayout->addWidget(current);
    modelLayout->addWidget(local, 0, Qt::AlignLeft);
    modelLayout->addWidget(online, 0, Qt::AlignLeft);
    modelLayout->addStretch();
    tabs->addTab(models, QStringLiteral("Models"));
    connect(local, &QPushButton::clicked, this, [this] {
        accept();
        emit localModelsRequested();
    });
    connect(online, &QPushButton::clicked, this, [this] {
        accept();
        emit onlineRequested();
    });

    auto* connections = new QWidget(tabs);
    auto* connectionLayout = new QVBoxLayout(connections);
    auto* note = new QLabel(
        QStringLiteral("Both run in the background: nothing opens unless you press an “Open” "
                       "button. Leave a box empty to find the program automatically."),
        connections);
    note->setWordWrap(true);
    connectionLayout->addWidget(note);
    connectionLayout->addWidget(
        connectionBox(blender_, QStringLiteral("Blender"), QStringLiteral("blender"),
                      settings.blender));
    connectionLayout->addWidget(connectionBox(code_, QStringLiteral("VS Code"),
                                              QStringLiteral("code"), settings.code));
    connectionLayout->addWidget(mcpBox(settings.blenderMcp));
    connectionLayout->addStretch();
    tabs->addTab(connections, QStringLiteral("Connections"));

    auto* buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    layout->addWidget(buttons);
}

Settings SettingsDialog::settings() const {
    Settings settings;
    settings.theme = theme_;
    settings.blender = blender_.path->text().trimmed();
    settings.code = code_.path->text().trimmed();
    settings.blenderMcp = mcp_->text().trimmed();
    return settings;
}

QWidget* SettingsDialog::connectionBox(Connection& connection, const QString& title,
                                       const QString& command, const QString& path) {
    auto* box = new QGroupBox(title, this);
    connection.command = command;
    // Every copy found on this computer; empty means the first of them.
    auto* choices = new QComboBox(box);
    choices->setEditable(true);
    choices->setInsertPolicy(QComboBox::NoInsert);
    choices->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    choices->addItem(QString());
    choices->addItems(findAllPrograms(command));
    choices->setCurrentText(path);
    connection.path = choices->lineEdit();
    connection.path->setObjectName(command + QStringLiteral("Path"));
    connection.path->setPlaceholderText(QStringLiteral("Automatic"));
    connection.state = new QLabel(box);
    connection.state->setObjectName(command + QStringLiteral("State"));
    connection.state->setTextFormat(Qt::PlainText);
    connection.state->setWordWrap(true);
    auto* browse = new QPushButton(QStringLiteral("Browse…"), box);
    auto* check = new QPushButton(QStringLiteral("Test"), box);
    check->setObjectName(command + QStringLiteral("Test"));
    auto* row = new QHBoxLayout;
    row->addWidget(choices, 1);
    row->addWidget(browse);
    row->addWidget(check);
    auto* layout = new QVBoxLayout(box);
    layout->addLayout(row);
    layout->addWidget(connection.state);
    Connection* c = &connection;
    connect(connection.path, &QLineEdit::textChanged, this, [this, c] { refresh(*c); });
    connect(browse, &QPushButton::clicked, this, [this, c, title] {
        const QString chosen =
            QFileDialog::getOpenFileName(this, QStringLiteral("Choose %1").arg(title));
        if (!chosen.isEmpty()) {
            c->path->setText(chosen);
        }
    });
    connect(check, &QPushButton::clicked, this, [this, c] { test(*c); });
    refresh(connection);
    return box;
}

QWidget* SettingsDialog::mcpBox(const QString& command) {
    auto* box = new QGroupBox(QStringLiteral("Live Blender (MCP)"), this);
    auto* note = new QLabel(
        QStringLiteral("Optional. Works in the Blender you have open, through its MCP add-on. "
                       "Leave empty to use only the background Blender."),
        box);
    note->setWordWrap(true);
    mcp_ = new QLineEdit(command, box);
    mcp_->setObjectName(QStringLiteral("mcpCommand"));
    mcp_->setPlaceholderText(QStringLiteral("Command that starts the MCP server"));
    auto* state = new QLabel(box);
    state->setObjectName(QStringLiteral("mcpState"));
    state->setTextFormat(Qt::PlainText);
    state->setWordWrap(true);
    auto* folder = new QPushButton(QStringLiteral("Server folder…"), box);
    auto* check = new QPushButton(QStringLiteral("Test"), box);
    check->setObjectName(QStringLiteral("mcpTest"));
    auto* row = new QHBoxLayout;
    row->addWidget(mcp_, 1);
    row->addWidget(folder);
    row->addWidget(check);
    auto* layout = new QVBoxLayout(box);
    layout->addWidget(note);
    layout->addLayout(row);
    layout->addWidget(state);
    connect(folder, &QPushButton::clicked, this, [this] {
        QString chosen = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Choose the downloaded blender_mcp folder"));
        if (chosen.isEmpty()) {
            return;
        }
        if (QFileInfo::exists(chosen + "/mcp/pyproject.toml")) {
            chosen += QStringLiteral("/mcp");
        }
        mcp_->setText(QStringLiteral("uv --directory \"%1\" run blender-mcp")
                          .arg(QDir::toNativeSeparators(chosen)));
    });
    connect(check, &QPushButton::clicked, this, [this, state] {
        if (mcp_->text().trimmed().isEmpty()) {
            state->setText(QStringLiteral("Enter the command first."));
            return;
        }
        state->setText(QStringLiteral("Starting the server…"));
        auto* client = new McpClient(this);
        connect(client, &McpClient::failed, this, [client, state](const QString& why) {
            state->setText(why);
            client->deleteLater();
        });
        connect(client, &McpClient::readyChanged, this, [client, state] {
            // The server can run while Blender is closed, so ask it about the scene too.
            QString probe;
            for (const auto& entry : client->tools()) {
                const QString name = entry.toObject()["name"].toString();
                if (name == "get_objects_summary" ||
                    (probe.isEmpty() && !name.endsWith("_for_cli") &&
                     name.contains("summary"))) {
                    probe = name;
                }
            }
            const auto count = client->tools().size();
            if (probe.isEmpty()) {
                state->setText(QStringLiteral("The server started and offers %1 tools. Whether "
                                              "it reaches Blender was not checked.")
                                   .arg(count));
                client->deleteLater();
                return;
            }
            connect(client, &McpClient::called, client,
                    [client, state, count](bool ok, const QString& text) {
                        state->setText(
                            ok ? QStringLiteral("The server answers (%1 tools). Blender "
                                                "replied:\n%2")
                                     .arg(count)
                                     .arg(text.left(300))
                               : QStringLiteral("The server started, but not Blender. Is it open "
                                                "with the add-on running?\n%1")
                                     .arg(text.left(600)));
                        client->deleteLater();
                    });
            client->call(probe, {}, 30000);
        });
        client->start(mcp_->text().trimmed());
    });
    return box;
}

void SettingsDialog::refresh(const Connection& connection) {
    const QString found = findProgram(connection.command, connection.path->text().trimmed());
    connection.state->setText(found.isEmpty() ? QStringLiteral("Not found")
                                              : QStringLiteral("Found: %1").arg(found));
}

// Not just "does it start": create and save a file, and show Blender's own words if it fails.
void SettingsDialog::testBlender(QLabel* state, const QString& blender) {
    auto folder = std::make_shared<QTemporaryDir>(QDir::homePath() + "/.forgestudio-test-XXXXXX");
    const QString bwrap = findProgram(QStringLiteral("bwrap"));
    const bool sandbox = CommandRunner::sandboxWorks(bwrap);
    auto* runner = new CommandRunner(this);
    connect(runner, &CommandRunner::finished, this,
            [runner, state, folder, blender](int code, const QString& output) {
                const bool made = QFileInfo::exists(folder->filePath("check.blend"));
                state->setText(
                    code == 0 && made
                        ? QStringLiteral("Works: Blender created a test file (%1)").arg(blender)
                        : QStringLiteral("Blender could not create a file. It said:\n%1")
                              .arg(output.trimmed().right(900)));
                runner->deleteLater();
            });
    runner->start(blenderCheck(blender, folder->path()), sandbox ? bwrap : QString(), {}, 90000);
}

void SettingsDialog::test(const Connection& connection) {
    const QString found = findProgram(connection.command, connection.path->text().trimmed());
    if (found.isEmpty()) {
        refresh(connection);
        return;
    }
    QLabel* state = connection.state;
    state->setText(QStringLiteral("Testing…"));
    if (connection.command == QStringLiteral("blender")) {
        testBlender(state, found);
        return;
    }
    auto* process = new QProcess(this);
    const auto report = [process, state, found] {
        const QString version =
            QString::fromUtf8(process->readAllStandardOutput()).section(u'\n', 0, 0).trimmed();
        const bool ok = process->exitStatus() == QProcess::NormalExit &&
                        process->exitCode() == 0 && !version.isEmpty() &&
                        process->error() == QProcess::UnknownError;
        state->setText(ok ? QStringLiteral("Works: %1 (%2)").arg(version, found)
                          : QStringLiteral("It did not answer: %1\n%2")
                                .arg(found, QString::fromUtf8(process->readAllStandardError())
                                                .trimmed()
                                                .right(600)));
        process->deleteLater();
    };
    connect(process, &QProcess::finished, this, report);
    connect(process, &QProcess::errorOccurred, this, [report](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            report();
        }
    });
    QTimer::singleShot(30000, process, &QProcess::kill);
    process->start(found, {QStringLiteral("--version")});
}

}  // namespace forgestudio
