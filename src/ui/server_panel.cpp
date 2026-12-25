#include "ui/server_panel.hpp"

#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace forgestudio {

ServerPanel::ServerPanel(ServerSupervisor* server, QString dataDir, QWidget* parent)
    : QWidget(parent), server_(server), dataDir_(std::move(dataDir)) {
    status_ = new QLabel(this);
    status_->setTextFormat(Qt::PlainText);
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    status_->setAlignment(Qt::AlignCenter);
    status_->setWordWrap(true);
    status_->setMinimumWidth(560);
    button_ = new QPushButton(QStringLiteral("Start model"), this);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(status_);
    layout->addWidget(button_, 0, Qt::AlignCenter);

    connect(button_, &QPushButton::clicked, this, [this] {
        if (server_->state() == ServerSupervisor::State::Stopped) {
            startServer();
        } else {
            server_->stop();
        }
    });
    connect(server_, &ServerSupervisor::ready, this, [this] {
        status_->setText(QStringLiteral("Model is running on %1").arg(server_->baseUrl().toString()));
        button_->setText(QStringLiteral("Stop model"));
    });
    connect(server_, &ServerSupervisor::stopped, this, [this](const QString& error) {
        status_->setText(error.isEmpty() ? QStringLiteral("Model stopped") : error);
        button_->setText(QStringLiteral("Start model"));
    });
}

void ServerPanel::startServer() {
    QString error;
    const ServerConfig config = serverConfig(dataDir_, &error);
    if (!error.isEmpty()) {
        status_->setText(error);
        return;
    }
    status_->setText(QStringLiteral("Loading the model…"));
    button_->setText(QStringLiteral("Stop model"));
    server_->start(config);
}

}  // namespace forgestudio
