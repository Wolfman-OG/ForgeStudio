#include "ui/online_dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace forgestudio {

OnlineDialog::OnlineDialog(OnlineSettings* settings, QWidget* parent)
    : QDialog(parent), settings_(settings), saved_(settings->load()) {
    setWindowTitle(QStringLiteral("Use an online AI"));
    setMinimumWidth(520);

    provider_ = new QComboBox(this);
    provider_->setObjectName(QStringLiteral("provider"));
    for (const Provider& provider : providers()) {
        provider_->addItem(provider.name, provider.id);
    }
    const int saved = provider_->findData(saved_.provider);
    provider_->setCurrentIndex(saved >= 0 ? saved : 0);

    note_ = new QLabel(this);
    note_->setWordWrap(true);
    note_->setTextFormat(Qt::PlainText);
    model_ = new QLineEdit(this);
    model_->setObjectName(QStringLiteral("model"));
    url_ = new QLineEdit(this);
    url_->setObjectName(QStringLiteral("url"));
    url_->setPlaceholderText(QStringLiteral("https://…/v1/chat/completions"));
    urlLabel_ = new QLabel(QStringLiteral("Chat address"), this);
    key_ = new QLineEdit(this);
    key_->setObjectName(QStringLiteral("key"));
    key_->setEchoMode(QLineEdit::Password);
    key_->setPlaceholderText(QStringLiteral("API key"));
    remember_ = new QCheckBox(
        QStringLiteral("Remember the key on this computer (kept in a file only you can read)"), this);
    remember_->setObjectName(QStringLiteral("remember"));
    consent_ = new QCheckBox(this);
    consent_->setObjectName(QStringLiteral("consent"));
    consent_->setText(QStringLiteral("I understand that my messages and the contents of files the "
                                     "assistant reads are sent to this service."));
    consent_->setStyleSheet(QStringLiteral("QCheckBox { font-weight: bold; }"));
    problem_ = new QLabel(this);
    problem_->setObjectName(QStringLiteral("problem"));
    problem_->setWordWrap(true);
    problem_->setTextFormat(Qt::PlainText);
    problem_->setStyleSheet(QStringLiteral("color: #b00020;"));

    auto* form = new QFormLayout;
    form->addRow(QStringLiteral("Service"), provider_);
    form->addRow(note_);
    form->addRow(QStringLiteral("Model"), model_);
    form->addRow(urlLabel_, url_);
    form->addRow(QStringLiteral("API key"), key_);

    auto* ok = new QPushButton(QStringLiteral("Use this service"), this);
    ok->setObjectName(QStringLiteral("use"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(QStringLiteral("Cancel"), this);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(ok);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(remember_);
    layout->addWidget(consent_);
    layout->addWidget(problem_);
    layout->addLayout(buttons);

    connect(provider_, &QComboBox::currentIndexChanged, this, &OnlineDialog::providerChanged);
    connect(ok, &QPushButton::clicked, this, &OnlineDialog::tryAccept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    providerChanged();
}

void OnlineDialog::providerChanged() {
    const Provider* provider = findProvider(provider_->currentData().toString());
    if (provider == nullptr) {
        return;
    }
    const bool custom = provider->chatUrl.isEmpty();
    note_->setText(provider->note);
    url_->setVisible(custom);
    urlLabel_->setVisible(custom);
    const bool last = saved_.provider == provider->id;
    model_->setText(last && !saved_.model.isEmpty() ? saved_.model : provider->defaultModel);
    url_->setText(last ? saved_.customUrl : QString());
    const QByteArray key = settings_->key(provider->id);
    key_->setText(QString::fromUtf8(key));
    remember_->setChecked(!key.isEmpty());
    consent_->setChecked(saved_.consented.contains(provider->id));
    problem_->clear();
}

void OnlineDialog::tryAccept() {
    const Provider* provider = findProvider(provider_->currentData().toString());
    if (provider == nullptr) {
        return;
    }
    const Endpoint endpoint = onlineEndpoint(*provider, model_->text(), url_->text(),
                                             key_->text().toUtf8());
    QString problem = endpointProblem(endpoint);
    if (problem.isEmpty() && !consent_->isChecked()) {
        problem = QStringLiteral("Tick the box to confirm that you agree to send your data to %1.")
                      .arg(provider->name);
    }
    if (!problem.isEmpty()) {
        problem_->setText(problem);
        return;
    }
    saved_.provider = provider->id;
    saved_.model = endpoint.model;
    saved_.customUrl = provider->chatUrl.isEmpty() ? url_->text().trimmed() : QString();
    if (!saved_.consented.contains(provider->id)) {
        saved_.consented << provider->id;
    }
    settings_->save(saved_);
    if (remember_->isChecked()) {
        settings_->saveKey(provider->id, endpoint.apiKey);
    } else {
        settings_->forgetKey(provider->id);
    }
    endpoint_ = endpoint;
    accept();
}

}  // namespace forgestudio
