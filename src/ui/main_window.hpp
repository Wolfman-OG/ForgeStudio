#pragma once

#include <QMainWindow>
#include <QString>

#include "core/hardware.hpp"

namespace forgestudio {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(const QString& workspace, const HardwareProfile& hardware,
               QWidget* parent = nullptr);
};

}  // namespace forgestudio
