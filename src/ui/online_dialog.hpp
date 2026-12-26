#pragma once

#include <QDialog>

#include "core/endpoint.hpp"
#include "core/online_settings.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;

namespace forgestudio {

// Lets the user use an online AI service instead of the local model. Nothing is sent anywhere
// until they tick the consent box and press the button.
class OnlineDialog : public QDialog {
    Q_OBJECT
public:
    explicit OnlineDialog(OnlineSettings* settings, QWidget* parent = nullptr);

    // Valid after the dialog was accepted.
    Endpoint endpoint() const { return endpoint_; }

private:
    void providerChanged();
    void tryAccept();

    OnlineSettings* settings_;
    OnlineSettings::Saved saved_;
    Endpoint endpoint_;
    QComboBox* provider_;
    QLabel* note_;
    QLineEdit* model_;
    QLineEdit* url_;
    QLabel* urlLabel_;
    QLineEdit* key_;
    QCheckBox* remember_;
    QCheckBox* consent_;
    QLabel* problem_;
};

}  // namespace forgestudio
