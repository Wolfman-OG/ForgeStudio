#pragma once

#include <QMainWindow>
#include <QString>

#include "core/endpoint.hpp"
#include "core/hardware.hpp"
#include "core/models.hpp"
#include "core/online_settings.hpp"
#include "core/runtime.hpp"

class QHBoxLayout;
class QLabel;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

namespace forgestudio {

class ChatPanel;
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
    // Where the online option keeps its settings (the app's config folder by default).
    void setOnlineSettingsDir(const QString& dir) { onlineSettings_ = OnlineSettings(dir); }
    bool usingOnline() const { return online_; }

private:
    void offerModels();
    void startModel();
    void restartModel();
    void showModels();
    void showHelp();
    void showDownloads();
    void showOnline();
    void useLocalModel();
    void updateSource();

    HardwareProfile hardware_;
    QLabel* runtimeStatus_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QPushButton* button_ = nullptr;
    bool busy_ = false;
    QVBoxLayout* layout_ = nullptr;
    ModelPanel* modelPanel_ = nullptr;
    ServerPanel* serverPanel_ = nullptr;
    ServerSupervisor* server_ = nullptr;
    ChatPanel* chat_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    QWidget* setupPage_ = nullptr;
    QHBoxLayout* header_ = nullptr;
    QPushButton* modelsButton_ = nullptr;
    QPushButton* backButton_ = nullptr;
    QPushButton* onlineButton_ = nullptr;     // header: choose an online AI
    QPushButton* localButton_ = nullptr;      // header: go back to the local model
    QPushButton* onlineSetupButton_ = nullptr;  // setup page: skip the local model
    QLabel* sourceLabel_ = nullptr;
    OnlineSettings onlineSettings_;
    bool online_ = false;
    QString onlineLabel_;
    bool vulkan_ = false;
    bool restart_ = false;  // start again once the server has stopped
    bool switchWhenIdle_ = false;  // a new model arrived during an answer
    QList<ModelInfo> models_;
    QString dataDir_;
};

}  // namespace forgestudio
