#pragma once

#include <QMainWindow>
#include <QString>

#include "core/hardware.hpp"
#include "core/models.hpp"
#include "core/provider.hpp"
#include "core/runtime.hpp"
#include "core/settings.hpp"

class QHBoxLayout;
class QActionGroup;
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

private:
    void offerModels();
    void startModel();
    void restartModel();
    void showModels();
    void showHelp();
    void showSettings();
    void showAbout();
    void showOnline();
    void applyOnline(const OnlineSettings& chosen);
    void useOnline();
    void useLocal();
    void showDownloads();
    void showHub();
    void downloadFromHub(const ModelInfo& model);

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
    bool vulkan_ = false;
    Settings settings_;
    QActionGroup* themes_ = nullptr;
    OnlineSettings online_;  // online_.enabled says which model is in use
    RuntimeInstaller* runtime_ = nullptr;
    QLabel* onlineStatus_ = nullptr;
    bool runtimeReady_ = false;
    bool restart_ = false;  // start again once the server has stopped
    bool switchWhenIdle_ = false;  // a new model arrived during an answer
    QList<ModelInfo> models_;
    QString dataDir_;
};

}  // namespace forgestudio
