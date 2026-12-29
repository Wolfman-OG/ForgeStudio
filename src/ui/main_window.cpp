#include "ui/main_window.hpp"

#include "core/server.hpp"
#include "ui/chat_panel.hpp"
#include "ui/model_panel.hpp"
#include "ui/models_dialog.hpp"
#include "ui/hub_dialog.hpp"
#include "ui/online_dialog.hpp"
#include "ui/server_panel.hpp"
#include "ui/settings_dialog.hpp"
#include "ui/theme.hpp"

#include <QAction>
#include <QActionGroup>
#include <QCoreApplication>
#include <QDialog>
#include <QFileInfo>
#include <QFile>
#include <QHBoxLayout>

#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace forgestudio {
namespace {

QString summary(const HardwareProfile& hw) {
    const auto size = [](quint64 bytes) {
        return QLocale().formattedDataSize(static_cast<qint64>(bytes));
    };
    QStringList lines{
        QStringLiteral("CPU: %1 (%2 threads)").arg(hw.cpuModel.isEmpty() ? hw.arch : hw.cpuModel)
            .arg(hw.logicalCores),
        QStringLiteral("RAM: %1 total, %2 available")
            .arg(size(hw.ramTotalBytes), size(hw.ramAvailableBytes)),
        QStringLiteral("Free disk: %1").arg(size(hw.diskFreeBytes))};
    for (const GpuInfo& gpu : hw.gpus) {
        lines << QStringLiteral("GPU: %1, %2 %3")
                     .arg(gpu.name, size(gpu.memoryBytes),
                          gpu.integrated ? QStringLiteral("shared with system RAM")
                                         : QStringLiteral("video memory"));
    }
    if (hw.gpus.isEmpty()) {
        lines << (hw.gpuError.isEmpty() ? QStringLiteral("GPU: none detected") : hw.gpuError);
    }
    return lines.join(u'\n');
}

}  // namespace

MainWindow::MainWindow(const QString& workspace, const HardwareProfile& hardware,
                       QWidget* parent)
    : QMainWindow(parent), hardware_(hardware) {
    setWindowTitle(QStringLiteral("ForgeStudio"));
    resize(1100, 720);

    auto* info = new QLabel(summary(hardware), this);
    info->setTextFormat(Qt::PlainText);
    info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    info->setAlignment(Qt::AlignCenter);

    runtimeStatus_ = new QLabel(this);
    runtimeStatus_->setTextFormat(Qt::PlainText);
    runtimeStatus_->setAlignment(Qt::AlignCenter);
    runtimeStatus_->setWordWrap(true);
    progress_ = new QProgressBar(this);
    progress_->hide();
    button_ = new QPushButton(this);
    button_->hide();

    setupPage_ = new QWidget(this);
    auto* layout = new QVBoxLayout(setupPage_);
    layout->addStretch();
    layout->addWidget(info);
    layout->addWidget(runtimeStatus_);
    layout->addWidget(progress_);
    layout->addWidget(button_, 0, Qt::AlignCenter);
    backButton_ = new QPushButton(QStringLiteral("Back to chat"), this);
    backButton_->hide();
    layout->addWidget(backButton_, 0, Qt::AlignCenter);
    layout->addStretch();
    layout_ = layout;

    chat_ = new ChatPanel(this);
    pages_ = new QStackedWidget(this);
    pages_->addWidget(setupPage_);
    pages_->addWidget(chat_);
    modelsButton_ = new QPushButton(QStringLiteral("Models…"), this);
    modelsButton_->hide();
    header_ = new QHBoxLayout;
    header_->addStretch();
    header_->addWidget(modelsButton_);
    onlineStatus_ = new QLabel(this);
    onlineStatus_->setObjectName(QStringLiteral("onlineStatus"));
    onlineStatus_->setTextFormat(Qt::PlainText);
    onlineStatus_->setWordWrap(true);
    onlineStatus_->hide();
    header_->insertWidget(0, onlineStatus_, 1);
    auto* onlineButton = new QPushButton(QStringLiteral("Local / Online…"), this);
    onlineButton->setObjectName(QStringLiteral("onlineButton"));
    header_->addWidget(onlineButton);
    connect(onlineButton, &QPushButton::clicked, this, &MainWindow::showOnline);
    auto* fileMenu = menuBar()->addMenu(QStringLiteral("&File"));
    fileMenu->addAction(QStringLiteral("&Open folder…"), this, [this] {
        if (!chat_->busy()) {
            chat_->chooseWorkspace();
        }
    })->setShortcut(QKeySequence::Open);
    fileMenu->addAction(QStringLiteral("&New conversation"), this, [this] {
        if (!chat_->busy()) {
            chat_->newConversation();
        }
    })->setShortcut(QKeySequence::New);
    fileMenu->addSeparator();
    auto* exit = fileMenu->addAction(QStringLiteral("E&xit"), this, &QWidget::close);
    exit->setObjectName(QStringLiteral("exit"));
    exit->setShortcut(QKeySequence(QStringLiteral("Ctrl+Q")));
    auto* settingsMenu = menuBar()->addMenu(QStringLiteral("&Settings"));
    auto* preferences = settingsMenu->addAction(QStringLiteral("&Preferences…"), this,
                                                &MainWindow::showSettings);
    preferences->setObjectName(QStringLiteral("preferences"));
    preferences->setShortcut(QKeySequence(QStringLiteral("Ctrl+,")));
    auto* themeMenu = menuBar()->addMenu(QStringLiteral("&Theme"));
    themes_ = new QActionGroup(this);
    for (const auto& [label, theme] :
         {std::pair{"Same as my &desktop", "system"}, {"&Light", "light"}, {"D&ark", "dark"}}) {
        auto* action = themeMenu->addAction(QString::fromLatin1(label));
        action->setData(QString::fromLatin1(theme));
        action->setObjectName(QStringLiteral("theme-") + QString::fromLatin1(theme));
        action->setCheckable(true);
        themes_->addAction(action);
    }
    connect(themes_, &QActionGroup::triggered, this, [this](QAction* action) {
        settings_.theme = action->data().toString();
        applyTheme(settings_.theme);
        if (!dataDir_.isEmpty() && !saveSettings(dataDir_, settings_)) {
            QMessageBox::warning(this, QStringLiteral("ForgeStudio"),
                                 QStringLiteral("The settings could not be saved."));
        }
    });
    auto* helpMenu = menuBar()->addMenu(QStringLiteral("&Help"));
    auto* guide = helpMenu->addAction(QStringLiteral("&How-to guide"), this,
                                      &MainWindow::showHelp);
    guide->setObjectName(QStringLiteral("guide"));
    guide->setShortcut(QKeySequence(Qt::Key_F1));
    helpMenu->addAction(QStringLiteral("&About ForgeStudio"), this, &MainWindow::showAbout);

    auto* central = new QWidget(this);
    auto* outer = new QVBoxLayout(central);
    outer->addLayout(header_);
    outer->addWidget(pages_, 1);
    setCentralWidget(central);

    connect(modelsButton_, &QPushButton::clicked, this, &MainWindow::showModels);
    connect(backButton_, &QPushButton::clicked, this,
            [this] { pages_->setCurrentWidget(chat_); });
    connect(chat_, &ChatPanel::busyChanged, this, [this](bool busy) {
        modelsButton_->setEnabled(!busy);
        findChild<QAction*>(QStringLiteral("preferences"))->setEnabled(!busy);
        findChild<QPushButton*>(QStringLiteral("onlineButton"))->setEnabled(!busy);
        if (!busy && switchWhenIdle_) {
            switchWhenIdle_ = false;
            QMetaObject::invokeMethod(this, &MainWindow::restartModel, Qt::QueuedConnection);
        }
    });

    QString error;
    if (!workspace.isEmpty() && !chat_->setWorkspace(workspace, &error)) {
        runtimeStatus_->setText(error);
    }
}

void MainWindow::setUpRuntime(RuntimeInstaller* installer) {
    runtime_ = installer;
    const auto begin = [this, installer] {
        busy_ = true;
        progress_->setRange(0, 0);  // unknown until the first bytes arrive
        progress_->show();
        button_->setText(QStringLiteral("Cancel"));
        button_->show();
        installer->start(hardware_);
    };
    connect(installer, &RuntimeInstaller::status, runtimeStatus_, &QLabel::setText);
    connect(installer, &RuntimeInstaller::progress, this, [this](qint64 received, qint64 total) {
        progress_->setRange(0, 1000);
        progress_->setValue(total > 0 ? static_cast<int>(received * 1000 / total) : 0);
    });
    connect(installer, &RuntimeInstaller::finished, this,
            [this, installer](bool ok, const QString& error) {
                busy_ = false;
                progress_->hide();
                button_->setVisible(!ok);
                button_->setText(QStringLiteral("Try again"));
                runtimeStatus_->setText(
                    ok ? QStringLiteral("llama.cpp is ready (%1 build)").arg(installer->variant())
                       : error);
                runtimeReady_ = ok;
                if (ok) {
                    vulkan_ = installer->variant() == QStringLiteral("vulkan");
                    offerModels();
                }
            });
    connect(button_, &QPushButton::clicked, this, [this, installer, begin] {
        if (busy_) {
            installer->cancel();
        } else {
            begin();
        }
    });
    if (online_.enabled) {
        useOnline();  // llama.cpp is set up only if the user switches to local
    } else {
        begin();
    }
}

void MainWindow::setModels(const QList<ModelInfo>& models, ModelInstaller* installer,
                           const QString& dataDir) {
    models_ = models;
    dataDir_ = dataDir;
    online_ = loadOnlineSettings(dataDir);
    settings_ = loadSettings(dataDir);
    applyTheme(settings_.theme);
    for (QAction* action : themes_->actions()) {
        action->setChecked(action->data().toString() == settings_.theme);
    }
    chat_->setConnections(settings_.blender, settings_.code);
    chat_->setBlenderServer(settings_.blenderMcp);
    modelPanel_ = new ModelPanel(installer, this);
    modelPanel_->hide();
    connect(modelPanel_, &ModelPanel::browseRequested, this, &MainWindow::showHub);
    for (const ModelInfo& model : loadMyModels(dataDir)) {
        models_.append(model);
    }
    layout_->insertWidget(layout_->count() - 1, modelPanel_, 0, Qt::AlignHCenter);
}

void MainWindow::offerModels() {
    if (modelPanel_ == nullptr || online_.enabled) {
        return;
    }
    modelsButton_->show();
    const QString installed = installedModel(dataDir_);
    for (const ModelInfo& model : models_) {
        if (model.id == installed) {
            runtimeStatus_->setText(runtimeStatus_->text() +
                                    QStringLiteral("\nModel: %1").arg(model.name));
            startModel();
            return;
        }
    }
    showDownloads();
    backButton_->hide();  // there is no model to chat with yet
}

void MainWindow::showDownloads() {
    HardwareProfile hardware = hardware_;
    hardware.diskFreeBytes = modelDiskBytes(hardware_, dataDir_);
    if (!modelPanel_->busy()) {
        // The recommended picks, plus any download of the user's own left unfinished.
        QList<ModelInfo> listed;
        QList<ModelOption> mine;
        for (const ModelInfo& model : models_) {
            if (!model.fromHub()) {
                listed.append(model);
            } else if (QFileInfo::exists(dataDir_ + "/models/" + model.file + ".part")) {
                mine.append({model, rateModel(model, hardware, vulkan_) == Fit::Gpu, false, 0});
            }
        }
        modelPanel_->setOptions(fitModels(listed, hardware, vulkan_) + mine);
    }
    modelPanel_->show();
    backButton_->show();
    pages_->setCurrentWidget(setupPage_);
}

void MainWindow::showHub() {
    HardwareProfile hardware = hardware_;
    hardware.diskFreeBytes = modelDiskBytes(hardware_, dataDir_);
    auto* dialog = new HubDialog(hardware, vulkan_, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &HubDialog::chosen, this, &MainWindow::downloadFromHub);
    dialog->open();
}

void MainWindow::downloadFromHub(const ModelInfo& model) {
    if (modelPanel_->busy()) {
        return;
    }
    if (!saveMyModel(dataDir_, model)) {
        QMessageBox::warning(this, QStringLiteral("ForgeStudio"),
                             QStringLiteral("The model could not be added."));
        return;
    }
    models_.removeIf([&](const ModelInfo& m) { return m.id == model.id; });
    models_.append(model);
    if (isDownloaded(dataDir_, model)) {
        if (selectModel(dataDir_, model)) {
            restartModel();
        }
        return;
    }
    showDownloads();
    HardwareProfile hardware = hardware_;
    hardware.diskFreeBytes = modelDiskBytes(hardware_, dataDir_);
    QList<ModelInfo> listed;
    for (const ModelInfo& m : models_) {
        if (!m.fromHub()) {
            listed.append(m);
        }
    }
    modelPanel_->setOptions(
        fitModels(listed, hardware, vulkan_) +
        QList<ModelOption>{{model, rateModel(model, hardware, vulkan_) == Fit::Gpu, false, 0}});
    modelPanel_->download(model.id);
}

void MainWindow::setServer(ServerSupervisor* server) {
    server_ = server;
    serverPanel_ = new ServerPanel(server, dataDir_, this);
    serverPanel_->hide();
    header_->insertWidget(0, serverPanel_, 1);
    connect(server, &ServerSupervisor::ready, this, [this] {
        if (!online_.enabled) {
            chat_->connectModel(server_->baseUrl(), server_->apiKey());
        }
    });
    connect(server, &ServerSupervisor::stopped, this, [this] {
        if (!online_.enabled) {
            chat_->disconnectModel();
        }
        if (restart_) {
            restart_ = false;
            QMetaObject::invokeMethod(this, &MainWindow::startModel, Qt::QueuedConnection);
        }
    });
    if (modelPanel_ != nullptr) {
        connect(modelPanel_, &ModelPanel::modelReady, this, [this] {
            if (chat_->busy()) {
                switchWhenIdle_ = true;  // do not cut the answer off
            } else {
                restartModel();
            }
        });
    }
}

void MainWindow::startModel() {
    if (serverPanel_ != nullptr && !online_.enabled) {
        pages_->setCurrentWidget(chat_);
        serverPanel_->show();
        serverPanel_->startServer();
    }
}

void MainWindow::restartModel() {
    if (server_ == nullptr || server_->state() == ServerSupervisor::State::Stopped) {
        startModel();
        return;
    }
    pages_->setCurrentWidget(chat_);
    restart_ = true;
    server_->stop();
}

void MainWindow::showHelp() {
    auto* dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(QStringLiteral("ForgeStudio help"));
    dialog->resize(760, 640);
    auto* text = new QTextBrowser(dialog);
    text->setObjectName(QStringLiteral("help"));
    text->setSearchPaths({QStringLiteral(":/")});  // where the screenshots are
    text->setOpenExternalLinks(true);
    QFile file(QStringLiteral(":/HELP.md"));
    text->setMarkdown(file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll())
                                                     : QStringLiteral("Help is not available."));
    auto* layout = new QVBoxLayout(dialog);
    layout->addWidget(text);
    dialog->open();
}

void MainWindow::showSettings() {
    const QString model =
        online_.enabled
            ? QStringLiteral("Now using the online model %1.").arg(online_.model())
            : QStringLiteral("Now using a model on this computer.");
    auto* dialog = new SettingsDialog(settings_, model, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    // Local models can be managed only once llama.cpp is set up.
    dialog->findChild<QPushButton*>(QStringLiteral("localModels"))
        ->setEnabled(!online_.enabled && !modelsButton_->isHidden());
    connect(dialog, &QDialog::accepted, this, [this, dialog] {
        const QString theme = settings_.theme;
        settings_ = dialog->settings();
        settings_.theme = theme;  // the Theme menu owns it
        chat_->setConnections(settings_.blender, settings_.code);
        chat_->setBlenderServer(settings_.blenderMcp);
        if (!saveSettings(dataDir_, settings_)) {
            QMessageBox::warning(this, QStringLiteral("ForgeStudio"),
                                 QStringLiteral("The settings could not be saved."));
        }
    });
    connect(dialog, &SettingsDialog::localModelsRequested, this, &MainWindow::showModels,
            Qt::QueuedConnection);
    connect(dialog, &SettingsDialog::onlineRequested, this, &MainWindow::showOnline,
            Qt::QueuedConnection);
    dialog->open();
}

void MainWindow::showAbout() {
    auto* box = new QMessageBox(
        QMessageBox::Information, QStringLiteral("About ForgeStudio"),
        QStringLiteral("ForgeStudio %1").arg(QCoreApplication::applicationVersion()),
        QMessageBox::Ok, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

void MainWindow::showOnline() {
    auto* dialog = new OnlineDialog(online_, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, [this, dialog] {
        const OnlineSettings chosen = dialog->settings();
        if (!chosen.enabled || (online_.enabled && online_.base() == chosen.base())) {
            applyOnline(chosen);
            return;
        }
        // Ask before anything can be sent somewhere new. The box must not block: running
        // a second event loop from inside accept() crashed on Qt 6.2.
        auto* box = new QMessageBox(
            QMessageBox::Warning, QStringLiteral("Send to an online model?"),
            QStringLiteral("Your requests, and any file the model reads in the chosen folder, "
                           "will be sent to %1, as will the output of programs it runs. That "
                           "includes passwords or keys kept in those files. Files are still "
                           "only changed after you approve.")
                .arg(QUrl(chosen.base()).host()),
            QMessageBox::Yes | QMessageBox::No, this);
        box->setDefaultButton(QMessageBox::No);
        box->setAttribute(Qt::WA_DeleteOnClose);
        connect(box, &QMessageBox::finished, this, [this, chosen](int answer) {
            if (answer == QMessageBox::Yes) {
                applyOnline(chosen);
            }
        });
        box->open();
    });
    dialog->open();
}

void MainWindow::applyOnline(const OnlineSettings& chosen) {
    const bool wasOnline = online_.enabled;
    online_ = chosen;
    if (!saveOnlineSettings(dataDir_, online_)) {
        QMessageBox::warning(this, QStringLiteral("ForgeStudio"),
                             QStringLiteral("The settings could not be saved."));
    }
    if (online_.enabled) {
        useOnline();
    } else if (wasOnline) {
        useLocal();
    }
}

void MainWindow::useOnline() {
    restart_ = false;
    switchWhenIdle_ = false;
    chat_->connectModel(online_.endpoint());
    if (server_ != nullptr) {
        server_->stop();  // frees the memory the local model used
        serverPanel_->hide();
    }
    modelsButton_->hide();
    onlineStatus_->setText(QStringLiteral("ONLINE: %1 — what you type and files the model reads "
                                          "are sent to %2")
                               .arg(online_.model(), QUrl(online_.base()).host()));
    onlineStatus_->show();
    pages_->setCurrentWidget(chat_);
}

void MainWindow::useLocal() {
    chat_->disconnectModel();
    onlineStatus_->hide();
    if (runtimeReady_) {
        if (server_ != nullptr && server_->state() != ServerSupervisor::State::Stopped) {
            restartModel();  // still shutting down from the switch to online
        } else {
            offerModels();
        }
        return;
    }
    pages_->setCurrentWidget(setupPage_);
    if (runtime_ != nullptr && !busy_) {
        button_->setText(QStringLiteral("Try again"));
        button_->click();  // begins the llama.cpp setup
    }
}

void MainWindow::showModels() {
    auto* dialog = new ModelsDialog(models_, dataDir_, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &ModelsDialog::downloadRequested, this, &MainWindow::showDownloads);
    connect(dialog, &ModelsDialog::useRequested, this, [this](const ModelInfo& model) {
        if (selectModel(dataDir_, model)) {
            restartModel();
        }
    });
    connect(dialog, &ModelsDialog::deleteRequested, this, [this](const ModelInfo& model) {
        const bool current = installedModel(dataDir_) == model.id;
        if (current && server_ != nullptr) {
            restart_ = false;
            server_->stop();
        }
        deleteModel(dataDir_, model);
        if (model.fromHub() && forgetMyModel(dataDir_, model.id)) {
            models_.removeIf([&](const ModelInfo& m) { return m.id == model.id; });
        }
        if (current) {
            showDownloads();
            backButton_->hide();
        }
    });
    dialog->open();
}

}  // namespace forgestudio
