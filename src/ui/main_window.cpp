#include "ui/main_window.hpp"

#include "ui/model_panel.hpp"
#include "ui/server_panel.hpp"

#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QStatusBar>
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
    resize(960, 640);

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

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->addStretch();
    layout->addWidget(info);
    layout->addWidget(runtimeStatus_);
    layout->addWidget(progress_);
    layout->addWidget(button_, 0, Qt::AlignCenter);
    layout->addStretch();
    layout_ = layout;
    setCentralWidget(central);

    statusBar()->showMessage(workspace.isEmpty()
                                 ? QStringLiteral("No workspace selected")
                                 : QStringLiteral("Workspace: %1").arg(workspace));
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
                    offerModels(installer->variant() == QStringLiteral("vulkan"));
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

void MainWindow::offerModels(bool vulkan) {
    if (modelPanel_ == nullptr) {
        return;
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
    HardwareProfile hardware = hardware_;
    hardware.diskFreeBytes = modelDiskBytes(hardware_, dataDir_);
    modelPanel_->setOptions(fitModels(models_, hardware, vulkan));
    modelPanel_->show();
}

void MainWindow::setServer(ServerSupervisor* server) {
    serverPanel_ = new ServerPanel(server, dataDir_, this);
    serverPanel_->hide();
    layout_->insertWidget(layout_->count() - 1, serverPanel_, 0, Qt::AlignHCenter);
    if (modelPanel_ != nullptr) {
        connect(modelPanel_, &ModelPanel::modelReady, this, &MainWindow::startModel);
    }
}

void MainWindow::startModel() {
    if (serverPanel_ != nullptr) {
        serverPanel_->show();
        serverPanel_->startServer();
    }
}

}  // namespace forgestudio
