#include "ui/settings_dialog.hpp"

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
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("Settings"));
    resize(640, 420);
    auto* tabs = new QTabWidget(this);
    tabs->setObjectName(QStringLiteral("tabs"));

    auto* appearance = new QWidget(tabs);
    auto* form = new QFormLayout(appearance);
    theme_ = new QComboBox(appearance);
    theme_->setObjectName(QStringLiteral("theme"));
    theme_->addItem(QStringLiteral("Same as my desktop"), QStringLiteral("system"));
    theme_->addItem(QStringLiteral("Light"), QStringLiteral("light"));
    theme_->addItem(QStringLiteral("Dark"), QStringLiteral("dark"));
    theme_->setCurrentIndex(theme_->findData(settings.theme));
    form->addRow(QStringLiteral("Theme:"), theme_);
    tabs->addTab(appearance, QStringLiteral("Appearance"));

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
    settings.theme = theme_->currentData().toString();
    settings.blender = blender_.path->text().trimmed();
    settings.code = code_.path->text().trimmed();
    return settings;
}

QWidget* SettingsDialog::connectionBox(Connection& connection, const QString& title,
                                       const QString& command, const QString& path) {
    auto* box = new QGroupBox(title, this);
    connection.command = command;
    connection.path = new QLineEdit(path, box);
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
    row->addWidget(connection.path, 1);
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
                          : QStringLiteral("It did not answer: %1").arg(found));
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
