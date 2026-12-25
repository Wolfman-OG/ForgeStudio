#pragma once

#include <QMainWindow>
#include <QString>

#include "core/hardware.hpp"
#include "core/models.hpp"
#include "core/runtime.hpp"

class QLabel;
class QProgressBar;
class QPushButton;
class QVBoxLayout;

namespace forgestudio {

class ModelPanel;
class ServerPanel;
class ServerSupervisor;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(const QString& workspace, const HardwareProfile& hardware,
               QWidget* parent = nullptr);

    // Starts setup and shows its progress; the installer must outlive the window.
    void setUpRuntime(RuntimeInstaller* installer);
    // Models to offer once llama.cpp is ready; call before setUpRuntime().
    void setModels(const QList<ModelInfo>& models, ModelInstaller* installer,
                   const QString& dataDir);
    // Runs the model once one is installed; call after setModels().
    void setServer(ServerSupervisor* server);

private:
    void offerModels(bool vulkan);
    void startModel();

    HardwareProfile hardware_;
    QLabel* runtimeStatus_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QPushButton* button_ = nullptr;
    bool busy_ = false;
    QVBoxLayout* layout_ = nullptr;
    ModelPanel* modelPanel_ = nullptr;
    ServerPanel* serverPanel_ = nullptr;
    QList<ModelInfo> models_;
    QString dataDir_;
};

}  // namespace forgestudio
