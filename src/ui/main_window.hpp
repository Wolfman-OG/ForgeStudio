#pragma once

#include <QMainWindow>
#include <QString>

#include "core/hardware.hpp"
#include "core/runtime.hpp"

class QLabel;
class QProgressBar;
class QPushButton;

namespace forgestudio {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(const QString& workspace, const HardwareProfile& hardware,
               QWidget* parent = nullptr);

    // Starts setup and shows its progress; the installer must outlive the window.
    void setUpRuntime(RuntimeInstaller* installer);

private:
    HardwareProfile hardware_;
    QLabel* runtimeStatus_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QPushButton* button_ = nullptr;
    bool busy_ = false;
};

}  // namespace forgestudio
