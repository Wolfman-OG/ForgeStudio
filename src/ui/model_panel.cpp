#include "ui/model_panel.hpp"

#include <QButtonGroup>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace forgestudio {

ModelPanel::ModelPanel(ModelInstaller* installer, QWidget* parent)
    : QWidget(parent), installer_(installer) {
    auto* layout = new QVBoxLayout(this);
    choices_ = new QVBoxLayout;
    group_ = new QButtonGroup(this);
    status_ = new QLabel(this);
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    status_->setMinimumWidth(420);
    progress_ = new QProgressBar(this);
    progress_->hide();
    button_ = new QPushButton(QStringLiteral("Download"), this);
    layout->addLayout(choices_);
    layout->addWidget(status_);
    layout->addWidget(progress_);
    layout->addWidget(button_, 0, Qt::AlignCenter);
    browse_ = new QPushButton(QStringLiteral("Browse Hugging Face…"), this);
    browse_->setObjectName(QStringLiteral("browse"));
    layout->addWidget(browse_, 0, Qt::AlignCenter);
    connect(browse_, &QPushButton::clicked, this, &ModelPanel::browseRequested);

    connect(button_, &QPushButton::clicked, this, [this] {
        if (busy_) {
            installer_->cancel();
            return;
        }
        const int index = group_->checkedId();
        if (index >= 0 && index < options_.size()) {
            setBusy(true);
            name_ = options_[index].model.name;
            firstBytes_ = -1;
            status_->setText(QStringLiteral("Downloading %1…").arg(name_));
            installer_->start(options_[index].model);
        }
    });
    connect(installer_, &ModelInstaller::progress, this, [this](qint64 received, qint64 total) {
        progress_->setRange(0, total > 0 ? 1000 : 0);
        if (total > 0) {
            progress_->setValue(static_cast<int>(received * 1000 / total));
        }
        // Speed and time left, measured from the first report (a resumed file starts part way).
        if (firstBytes_ < 0) {
            firstBytes_ = received;
            elapsed_.start();
            return;
        }
        const double seconds = elapsed_.elapsed() / 1000.0;
        if (seconds < 2 || total <= 0 || received <= firstBytes_) {
            return;
        }
        const double speed = (received - firstBytes_) / seconds;
        const qint64 left = static_cast<qint64>((total - received) / speed);
        status_->setText(
            QStringLiteral("Downloading %1: %2 of %3 GB, %4 MB/s, %5 left")
                .arg(name_)
                .arg(received / 1e9, 0, 'f', 2)
                .arg(total / 1e9, 0, 'f', 2)
                .arg(speed / 1e6, 0, 'f', 1)
                .arg(left >= 120 ? QStringLiteral("about %1 min").arg(left / 60)
                                 : QStringLiteral("%1 s").arg(left)));
    });
    connect(installer_, &ModelInstaller::verifying, this, [this] {
        progress_->setRange(0, 0);
        status_->setText(QStringLiteral("Checking the file…"));
    });
    connect(installer_, &ModelInstaller::finished, this, [this](bool ok, const QString& error) {
        setBusy(false);
        status_->setText(ok ? QStringLiteral("Model ready") : error);
        button_->setText(QStringLiteral("Try again"));
        button_->setVisible(!ok);
        if (ok) {
            emit modelReady();
        }
    });
}

void ModelPanel::setOptions(const QList<ModelOption>& options) {
    options_ = options;
    for (auto* button : group_->buttons()) {
        group_->removeButton(button);
        delete button;
    }
    for (int i = 0; i < options_.size(); ++i) {
        const ModelOption& option = options_[i];
        auto* button = new QRadioButton(
            QStringLiteral("%1 — about %2 GB, %3, runs on %4%5")
                .arg(option.model.name)
                .arg(option.model.approxBytes / 1e9, 0, 'f', 1)
                .arg(option.model.license,
                     option.onGpu ? QStringLiteral("GPU") : QStringLiteral("CPU (slower)"),
                     option.recommended ? QStringLiteral(" (recommended)") : QString()),
            this);
        button->setChecked(option.recommended);
        group_->addButton(button, i);
        choices_->addWidget(button);
    }
    button_->setText(QStringLiteral("Download"));
    button_->setVisible(!options_.isEmpty());
    status_->setText(options_.isEmpty()
                         ? QStringLiteral("None of the listed models fits this computer. "
                                          "Free some disk space or add memory.")
                         : QStringLiteral("Choose a model to download."));
}

void ModelPanel::download(const QString& id) {
    for (int i = 0; i < options_.size() && !busy_; ++i) {
        if (options_[i].model.id == id) {
            group_->button(i)->setChecked(true);
            button_->click();
            return;
        }
    }
}

void ModelPanel::setBusy(bool busy) {
    busy_ = busy;
    for (auto* button : group_->buttons()) {
        button->setEnabled(!busy);
    }
    browse_->setEnabled(!busy);
    button_->setText(busy ? QStringLiteral("Cancel") : QStringLiteral("Download"));
    button_->show();
    progress_->setRange(0, 0);
    progress_->setVisible(busy);
}

}  // namespace forgestudio
