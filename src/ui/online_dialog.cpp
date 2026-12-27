#include "ui/online_dialog.hpp"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace forgestudio {

OnlineDialog::OnlineDialog(const OnlineSettings& settings, QWidget* parent)
    : QDialog(parent), settings_(settings) {
    setWindowTitle(QStringLiteral("Local or online model"));
    setMinimumWidth(560);
    local_ = new QRadioButton(QStringLiteral("Model on this computer (private)"), this);
    online_ = new QRadioButton(QStringLiteral("Online model"), this);
    online_->setObjectName(QStringLiteral("useOnline"));
    local_->setObjectName(QStringLiteral("useLocal"));

    fields_ = new QGroupBox(this);
    provider_ = new QComboBox(fields_);
    provider_->setObjectName(QStringLiteral("provider"));
    for (const Preset& preset : presets()) {
        provider_->addItem(preset.name, preset.id);
    }
    address_ = new QLineEdit(fields_);
    address_->setObjectName(QStringLiteral("address"));
    key_ = new QLineEdit(fields_);
    key_->setObjectName(QStringLiteral("key"));
    key_->setEchoMode(QLineEdit::Password);
    model_ = new QComboBox(fields_);
    model_->setObjectName(QStringLiteral("model"));
    model_->setEditable(true);
    model_->setInsertPolicy(QComboBox::NoInsert);
    load_ = new QPushButton(QStringLiteral("Load list"), fields_);
    load_->setObjectName(QStringLiteral("load"));
    auto* modelRow = new QHBoxLayout;
    modelRow->addWidget(model_, 1);
    modelRow->addWidget(load_);
    auto* form = new QFormLayout(fields_);
    form->addRow(QStringLiteral("Provider"), provider_);
    form->addRow(QStringLiteral("Address"), address_);
    form->addRow(QStringLiteral("API key"), key_);
    form->addRow(QStringLiteral("Model"), modelRow);

    auto* note = new QLabel(
        QStringLiteral("With an online model, what you type and any file the model reads in your "
                       "folder are sent to the provider. It may charge for this. Your key is saved "
                       "on this computer, readable only by your user account."),
        this);
    note->setWordWrap(true);
    status_ = new QLabel(this);
    status_->setObjectName(QStringLiteral("dialogStatus"));
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    auto* buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(local_);
    layout->addWidget(online_);
    layout->addWidget(fields_);
    layout->addWidget(note);
    layout->addWidget(status_);
    layout->addWidget(buttons);

    provider_->setCurrentIndex(qMax(0, provider_->findData(settings_.provider)));
    (settings_.enabled ? online_ : local_)->setChecked(true);
    fields_->setEnabled(settings_.enabled);
    connect(online_, &QRadioButton::toggled, fields_, &QWidget::setEnabled);
    connect(provider_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &OnlineDialog::providerChanged);
    connect(address_, &QLineEdit::editingFinished, this, [this] {
        addressChanged();
    });
    connect(load_, &QPushButton::clicked, this, &OnlineDialog::loadModels);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    providerChanged();
}

// A key belongs to one address: changing the address shows that address's key, or none.
void OnlineDialog::providerChanged() {
    const QString id = provider_->currentData().toString();
    const bool custom = id == "custom";
    if (settings_.provider == "custom" && address_->isModified()) {
        settings_.customBase = address_->text().trimmed();
    }
    settings_.provider = id;
    address_->setReadOnly(!custom);
    address_->setText(custom ? settings_.customBase : settings_.base());
    address_->setModified(false);
    shownBase_ = settings_.base();
    key_->setText(settings_.key());
    model_->clear();
    model_->setEditText(settings_.model());
    status_->clear();
}

// A typed custom address: keep what was typed, but never carry the old address's key across.
void OnlineDialog::addressChanged() {
    if (settings_.provider != "custom") {
        return;
    }
    settings_.customBase = address_->text().trimmed();
    const QString base = settings_.base();
    if (base == shownBase_) {
        return;
    }
    if (!key_->isModified()) {
        key_->setText(settings_.keys.value(base));
    } else if (!shownBase_.isEmpty()) {
        key_->clear();
    }
    if (model_->currentText().isEmpty() ||
        model_->currentText() == settings_.models.value(shownBase_)) {
        model_->setEditText(settings_.models.value(base));
    }
    shownBase_ = base;
}

void OnlineDialog::keep() {
    settings_.enabled = online_->isChecked();
    addressChanged();  // typed, but the field may not have lost focus yet
    const QString base = settings_.base();
    settings_.keys.insert(base, key_->text().trimmed());
    settings_.models.insert(base, model_->currentText().trimmed());
}

void OnlineDialog::loadModels() {
    keep();
    QString error;
    if (!validBaseUrl(settings_.base(), &error)) {
        status_->setText(error);
        return;
    }
    const Endpoint endpoint = settings_.endpoint();
    QNetworkRequest request(QUrl(settings_.base() + "/models"));
    prepareRequest(request, endpoint);
    request.setTransferTimeout(30000);
    network_.setProxy(isLoopback(endpoint.base) ? QNetworkProxy(QNetworkProxy::NoProxy)
                                                : QNetworkProxy(QNetworkProxy::DefaultProxy));
    load_->setEnabled(false);
    status_->setText(QStringLiteral("Asking for the list…"));
    QNetworkReply* reply = network_.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, endpoint] {
        reply->deleteLater();
        load_->setEnabled(true);
        if (settings_.base() != endpoint.base.toString()) {
            return;  // the provider was changed meanwhile
        }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QStringList names = parseModelNames(body);
        if (reply->error() != QNetworkReply::NoError || names.isEmpty()) {
            status_->setText(apiError(status, body,
                                      QStringLiteral("No list available; type the model name."),
                                      endpoint.apiKey));
            return;
        }
        const QString chosen = model_->currentText();
        model_->clear();
        model_->addItems(names);
        model_->setEditText(chosen.isEmpty() ? names.first() : chosen);
        status_->setText(QStringLiteral("%1 models. Pick one from the Model box.")
                             .arg(names.size()));
    });
}

void OnlineDialog::accept() {
    keep();
    if (settings_.enabled) {
        QString error;
        if (!validBaseUrl(settings_.base(), &error)) {
            status_->setText(error);
            return;
        }
        if (settings_.model().isEmpty()) {
            status_->setText(QStringLiteral("Choose or type a model name."));
            return;
        }
        if (settings_.key().isEmpty() && !isLoopback(QUrl(settings_.base()))) {
            status_->setText(QStringLiteral("Paste your API key."));
            return;
        }
    }
    QDialog::accept();
}

}  // namespace forgestudio
