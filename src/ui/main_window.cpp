#include "ui/main_window.hpp"

#include "core/server.hpp"
#include "ui/chat_panel.hpp"
#include "ui/model_panel.hpp"
#include "ui/models_dialog.hpp"
#include "ui/online_dialog.hpp"
#include "ui/server_panel.hpp"

#include <QDialog>
#include <QFile>
#include <QHBoxLayout>

#include <QLabel>
#include <QLocale>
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
    onlineSetupButton_ = new QPushButton(QStringLiteral("Computer too slow? Use an online AI instead…"), this);
    onlineSetupButton_->setObjectName(QStringLiteral("onlineSetup"));
    layout->addWidget(onlineSetupButton_, 0, Qt::AlignCenter);
    layout->addStretch();
    layout_ = layout;

    chat_ = new ChatPanel(this);
    pages_ = new QStackedWidget(this);
    pages_->addWidget(setupPage_);
    pages_->addWidget(chat_);
    modelsButton_ = new QPushButton(QStringLiteral("Models…"), this);
    modelsButton_->hide();
    header_ = new QHBoxLayout;
    sourceLabel_ = new QLabel(this);
    sourceLabel_->setObjectName(QStringLiteral("source"));
    sourceLabel_->setTextFormat(Qt::PlainText);
    sourceLabel_->hide();
    onlineButton_ = new QPushButton(QStringLiteral("Online AI…"), this);
    onlineButton_->setObjectName(QStringLiteral("online"));
    onlineButton_->setToolTip(QStringLiteral("Use Gemini, Claude or another online service instead of the model on this computer"));
    localButton_ = new QPushButton(QStringLiteral("Use local model"), this);
    localButton_->setObjectName(QStringLiteral("local"));
    localButton_->hide();
    header_->addWidget(sourceLabel_);
    header_->addStretch();
    header_->addWidget(localButton_);
    header_->addWidget(onlineButton_);
    header_->addWidget(modelsButton_);
    auto* help = new QPushButton(QStringLiteral("Help"), this);
    header_->addWidget(help);
    connect(help, &QPushButton::clicked, this, &MainWindow::showHelp);

    auto* central = new QWidget(this);
    auto* outer = new QVBoxLayout(central);
    outer->addLayout(header_);
    outer->addWidget(pages_, 1);
    setCentralWidget(central);

    connect(modelsButton_, &QPushButton::clicked, this, &MainWindow::showModels);
    connect(onlineButton_, &QPushButton::clicked, this, &MainWindow::showOnline);
    connect(onlineSetupButton_, &QPushButton::clicked, this, &MainWindow::showOnline);
    connect(localButton_, &QPushButton::clicked, this, &MainWindow::useLocalModel);
    connect(backButton_, &QPushButton::clicked, this,
            [this] { pages_->setCurrentWidget(chat_); });
    connect(chat_, &ChatPanel::busyChanged, this, [this](bool busy) {
        modelsButton_->setEnabled(!busy);
        onlineButton_->setEnabled(!busy);
        localButton_->setEnabled(!busy);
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
    begin();
}

void MainWindow::setModels(const QList<ModelInfo>& models, ModelInstaller* installer,
                           const QString& dataDir) {
    models_ = models;
    dataDir_ = dataDir;
    modelPanel_ = new ModelPanel(installer, this);
    modelPanel_->hide();
    layout_->insertWidget(layout_->count() - 1, modelPanel_, 0, Qt::AlignHCenter);
}

void MainWindow::offerModels() {
    if (modelPanel_ == nullptr) {
        return;
    }
    modelsButton_->show();
    if (online_) {
        return;  // the user chose an online AI; do not start the local model over it
    }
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
        modelPanel_->setOptions(fitModels(models_, hardware, vulkan_));
    }
    modelPanel_->show();
    backButton_->show();
    pages_->setCurrentWidget(setupPage_);
}

void MainWindow::setServer(ServerSupervisor* server) {
    server_ = server;
    serverPanel_ = new ServerPanel(server, dataDir_, this);
    serverPanel_->hide();
    header_->insertWidget(0, serverPanel_, 1);
    connect(server, &ServerSupervisor::ready, this,
            [this] {
                if (!online_) {
                    chat_->connectModel(server_->baseUrl(), server_->apiKey());
                }
            });
    connect(server, &ServerSupervisor::stopped, this, [this] {
        if (!online_) {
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
    online_ = false;
    updateSource();
    if (serverPanel_ != nullptr) {
        pages_->setCurrentWidget(chat_);
        serverPanel_->show();
        serverPanel_->startServer();
    }
}

void MainWindow::restartModel() {
    online_ = false;
    updateSource();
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
    dialog->resize(720, 600);
    auto* text = new QTextBrowser(dialog);
    text->setObjectName(QStringLiteral("help"));
    QFile file(QStringLiteral(":/HELP.md"));
    text->setMarkdown(file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll())
                                                     : QStringLiteral("Help is not available."));
    auto* layout = new QVBoxLayout(dialog);
    layout->addWidget(text);
    dialog->open();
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
        if (current) {
            showDownloads();
            backButton_->hide();
        }
    });
    dialog->open();
}

}  // namespace forgestudio

namespace forgestudio {

void MainWindow::showOnline() {
    auto* dialog = new OnlineDialog(&onlineSettings_, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, [this, dialog] {
        const Endpoint endpoint = dialog->endpoint();
        online_ = true;
        onlineLabel_ = endpoint.label;
        if (server_ != nullptr && server_->state() != ServerSupervisor::State::Stopped) {
            restart_ = false;
            server_->stop();  // free the memory the local model was using
        }
        if (serverPanel_ != nullptr) {
            serverPanel_->hide();
        }
        chat_->connectEndpoint(endpoint);
        pages_->setCurrentWidget(chat_);
        updateSource();
    });
    dialog->open();
}

void MainWindow::useLocalModel() {
    online_ = false;
    chat_->disconnectModel();
    updateSource();
    offerModels();
}

void MainWindow::updateSource() {
    sourceLabel_->setVisible(online_);
    sourceLabel_->setText(QStringLiteral("Using %1 (online). Messages and files it reads leave this computer.")
                              .arg(onlineLabel_));
    localButton_->setVisible(online_);
    if (serverPanel_ != nullptr && !online_) {
        serverPanel_->show();
    }
}

}  // namespace forgestudio
