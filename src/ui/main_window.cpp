#include "ui/main_window.hpp"

#include <QLabel>
#include <QStatusBar>

namespace forgestudio {

MainWindow::MainWindow(const QString& workspace, QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("ForgeStudio"));
    resize(960, 640);

    auto* placeholder = new QLabel(QStringLiteral("ForgeStudio"), this);
    placeholder->setAlignment(Qt::AlignCenter);
    setCentralWidget(placeholder);

    statusBar()->showMessage(workspace.isEmpty()
                                 ? QStringLiteral("No workspace selected")
                                 : QStringLiteral("Workspace: %1").arg(workspace));
}

}  // namespace forgestudio
