#include "ui/hub_dialog.hpp"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace forgestudio {

HubDialog::HubDialog(const HardwareProfile& hardware, bool vulkan, QWidget* parent,
                     const QUrl& base)
    : QDialog(parent), hardware_(hardware), vulkan_(vulkan), client_(base) {
    setWindowTitle(QStringLiteral("Hugging Face models"));
    resize(960, 600);
    search_ = new QLineEdit(this);
    search_->setObjectName(QStringLiteral("hubSearch"));
    search_->setPlaceholderText(
        QStringLiteral("Search, for example qwen coder, llama 3.2, phi"));
    auto* find = new QPushButton(QStringLiteral("Search"), this);
    find->setAutoDefault(false);
    repos_ = new QListWidget(this);
    repos_->setObjectName(QStringLiteral("repos"));
    list_ = new QTreeWidget(this);
    list_->setObjectName(QStringLiteral("files"));
    list_->setRootIsDecorated(false);
    list_->setHeaderLabels({QStringLiteral("File"), QStringLiteral("Size"),
                            QStringLiteral("On this computer")});
    list_->header()->setStretchLastSection(false);
    list_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    list_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    list_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    about_ = new QLabel(this);
    about_->setTextFormat(Qt::PlainText);
    about_->setWordWrap(true);
    status_ = new QLabel(this);
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    download_ = new QPushButton(QStringLiteral("Download"), this);
    download_->setObjectName(QStringLiteral("hubDownload"));
    download_->setAutoDefault(false);
    download_->setEnabled(false);
    auto* close = new QPushButton(QStringLiteral("Close"), this);
    close->setAutoDefault(false);

    auto* top = new QHBoxLayout;
    top->addWidget(search_, 1);
    top->addWidget(find);
    auto* right = new QWidget(this);
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->addWidget(about_);
    rightLayout->addWidget(list_, 1);
    auto* split = new QSplitter(this);
    split->addWidget(repos_);
    split->addWidget(right);
    split->setSizes({360, 600});
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(status_, 1);
    bottom->addWidget(download_);
    bottom->addWidget(close);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(split, 1);
    layout->addLayout(bottom);

    const auto run = [this] {
        repos_->clear();
        showFiles({});
        status_->setText(QStringLiteral("Searching…"));
        client_.search(search_->text());
    };
    connect(find, &QPushButton::clicked, this, run);
    connect(search_, &QLineEdit::returnPressed, this, run);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(&client_, &HubClient::found, this, [this](const QList<HubRepo>& repos) {
        status_->setText(repos.isEmpty() ? QStringLiteral("Nothing found.")
                                         : QStringLiteral("Choose a model on the left."));
        for (const HubRepo& repo : repos) {
            auto* item = new QListWidgetItem(
                QStringLiteral("%1\n%2 downloads")
                    .arg(repo.id, QLocale().toString(repo.downloads)),
                repos_);
            item->setData(Qt::UserRole, repo.id);
        }
    });
    connect(repos_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (item != nullptr) {
            showFiles({});
            status_->setText(QStringLiteral("Loading the files…"));
            client_.open(item->data(Qt::UserRole).toString());
        }
    });
    connect(&client_, &HubClient::opened, this, &HubDialog::showFiles);
    connect(&client_, &HubClient::failed, status_, &QLabel::setText);
    const auto choose = [this] {
        auto* item = list_->currentItem();
        if (item == nullptr || !download_->isEnabled()) {
            return;
        }
        const ModelInfo model = files_.files[item->data(0, Qt::UserRole).toInt()];
        accept();
        emit chosen(model);
    };
    connect(download_, &QPushButton::clicked, this, choose);
    connect(list_, &QTreeWidget::itemDoubleClicked, this, choose);
    connect(list_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        bool usable = false;
        if (item != nullptr && !files_.gated) {
            const Fit fit = rateModel(files_.files[item->data(0, Qt::UserRole).toInt()],
                                      hardware_, vulkan_);
            usable = fit != Fit::NoMemory && fit != Fit::NoDisk;
        }
        download_->setEnabled(usable);
    });
    run();
}

void HubDialog::showFiles(const HubFiles& files) {
    files_ = files;
    list_->clear();
    download_->setEnabled(false);
    if (files.repo.isEmpty()) {
        about_->clear();
        return;
    }
    QStringList about{QStringLiteral("%1 — license: %2").arg(files.repo, files.license)};
    if (files.gated) {
        about << QStringLiteral("This model needs a Hugging Face account, which ForgeStudio "
                                "does not support yet.");
    }
    if (files.knowsTemplate && !files.tools) {
        about << QStringLiteral("Warning: this model may not be able to use tools, so it could "
                                "chat but not change files or run Blender.");
    }
    if (files.splitSkipped > 0) {
        about << QStringLiteral("%1 multi-part files are not shown.").arg(files.splitSkipped);
    }
    about_->setText(about.join(u'\n'));
    status_->setText(files.files.isEmpty()
                         ? QStringLiteral("No files here can be downloaded.")
                         : QStringLiteral("Choose a file and press Download."));
    const int suggested = suggestedFile(files.files, hardware_, vulkan_);
    for (int i = 0; i < files.files.size(); ++i) {
        const ModelInfo& model = files.files[i];
        QString fit = fitText(rateModel(model, hardware_, vulkan_));
        if (i == suggested) {
            fit += QStringLiteral(" — recommended");
        }
        auto* item = new QTreeWidgetItem(
            list_, {model.path, QStringLiteral("%1 GB").arg(model.approxBytes / 1e9, 0, 'f', 1),
                    fit});
        item->setData(0, Qt::UserRole, i);
        if (i == suggested) {
            list_->setCurrentItem(item);
        }
    }
}

}  // namespace forgestudio
