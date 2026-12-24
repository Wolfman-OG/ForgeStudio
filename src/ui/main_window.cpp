#include "ui/main_window.hpp"

#include <QLabel>
#include <QLocale>
#include <QStatusBar>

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
    : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("ForgeStudio"));
    resize(960, 640);

    auto* info = new QLabel(summary(hardware), this);
    info->setTextFormat(Qt::PlainText);
    info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    info->setAlignment(Qt::AlignCenter);
    setCentralWidget(info);

    statusBar()->showMessage(workspace.isEmpty()
                                 ? QStringLiteral("No workspace selected")
                                 : QStringLiteral("Workspace: %1").arg(workspace));
}

}  // namespace forgestudio
