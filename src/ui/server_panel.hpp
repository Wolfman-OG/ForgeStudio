#pragma once

#include <QWidget>

#include "core/server.hpp"

class QLabel;
class QPushButton;

namespace forgestudio {

// Server status with a Start/Stop button.
class ServerPanel : public QWidget {
    Q_OBJECT
public:
    ServerPanel(ServerSupervisor* server, QString dataDir, QWidget* parent = nullptr);
    void startServer();

private:
    ServerSupervisor* server_;
    QString dataDir_;
    QLabel* status_;
    QPushButton* button_;
};

}  // namespace forgestudio
