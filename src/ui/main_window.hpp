#pragma once

#include <QMainWindow>
#include <QString>

namespace forgestudio {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const QString& workspace, QWidget* parent = nullptr);
};

}  // namespace forgestudio
