#pragma once

#include <QDialog>

#include "core/hub.hpp"

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTreeWidget;

namespace forgestudio {

// Browse the GGUF models on Hugging Face and pick one file to download.
class HubDialog : public QDialog {
    Q_OBJECT
public:
    HubDialog(const HardwareProfile& hardware, bool vulkan, QWidget* parent = nullptr,
              const QUrl& base = QUrl(QStringLiteral("https://huggingface.co")));

signals:
    void chosen(const forgestudio::ModelInfo& model);

private:
    void showFiles(const HubFiles& files);

    HardwareProfile hardware_;
    bool vulkan_;
    HubClient client_;
    HubFiles files_;
    QLineEdit* search_;
    QListWidget* repos_;
    QTreeWidget* list_;
    QLabel* status_;
    QLabel* about_;
    QPushButton* download_;
};

}  // namespace forgestudio
