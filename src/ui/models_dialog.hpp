#pragma once

#include <QDialog>

#include "core/models.hpp"

class QListWidget;
class QPushButton;

namespace forgestudio {

// Switch to or delete a downloaded model, or go and download another.
class ModelsDialog : public QDialog {
    Q_OBJECT
public:
    ModelsDialog(const QList<ModelInfo>& models, const QString& dataDir,
                 QWidget* parent = nullptr);

signals:
    void useRequested(const forgestudio::ModelInfo& model);
    void deleteRequested(const forgestudio::ModelInfo& model);
    void downloadRequested();

private:
    void fill();

    QList<ModelInfo> models_;
    QString dataDir_;
    QListWidget* list_;
    QPushButton* use_;
    QPushButton* delete_;
};

}  // namespace forgestudio
