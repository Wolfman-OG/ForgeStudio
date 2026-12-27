#include "ui/models_dialog.hpp"

#include <QHBoxLayout>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace forgestudio {

ModelsDialog::ModelsDialog(const QList<ModelInfo>& models, const QString& dataDir, QWidget* parent)
    : QDialog(parent), models_(models), dataDir_(dataDir) {
    setWindowTitle(QStringLiteral("Models"));
    setMinimumWidth(480);
    list_ = new QListWidget(this);
    use_ = new QPushButton(QStringLiteral("Use"), this);
    delete_ = new QPushButton(QStringLiteral("Delete"), this);
    auto* download = new QPushButton(QStringLiteral("Download another…"), this);
    auto* close = new QPushButton(QStringLiteral("Close"), this);
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(use_);
    buttons->addWidget(delete_);
    buttons->addWidget(download);
    buttons->addStretch();
    buttons->addWidget(close);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(list_);
    layout->addLayout(buttons);

    const auto enable = [this] {
        const int row = list_->currentRow();
        const bool here = row >= 0 && isDownloaded(dataDir_, models_[row]);
        use_->setEnabled(here && models_[row].id != installedModel(dataDir_));
        // A model of the user's own can be removed from the list even before it is complete.
        delete_->setEnabled(here || (row >= 0 && models_[row].fromHub()));
    };
    connect(list_, &QListWidget::currentRowChanged, this, enable);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(download, &QPushButton::clicked, this, [this] {
        accept();
        emit downloadRequested();
    });
    connect(use_, &QPushButton::clicked, this, [this] {
        const ModelInfo model = models_[list_->currentRow()];
        accept();
        emit useRequested(model);
    });
    connect(delete_, &QPushButton::clicked, this, [this] {
        const ModelInfo model = models_[list_->currentRow()];
        if (QMessageBox::question(this, QStringLiteral("Delete model"),
                                  QStringLiteral("Delete %1 from this computer?").arg(model.name),
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) == QMessageBox::Yes) {
            emit deleteRequested(model);
            if (model.fromHub()) {
                models_.removeIf([&](const ModelInfo& m) { return m.id == model.id; });
            }
            fill();
        }
    });
    fill();
}

void ModelsDialog::fill() {
    const QString current = installedModel(dataDir_);
    list_->clear();
    for (const ModelInfo& model : models_) {
        const QString state = model.id == current               ? QStringLiteral("in use")
                              : isDownloaded(dataDir_, model) ? QStringLiteral("downloaded")
                                                              : QStringLiteral("not downloaded");
        list_->addItem(QStringLiteral("%1 — about %2 GB — %3")
                           .arg(model.name)
                           .arg(model.approxBytes / 1e9, 0, 'f', 1)
                           .arg(state));
    }
    list_->setCurrentRow(0);
}

}  // namespace forgestudio
