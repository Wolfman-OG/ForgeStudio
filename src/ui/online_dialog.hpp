#pragma once

#include <QDialog>
#include <QNetworkAccessManager>

#include "core/provider.hpp"

class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;

namespace forgestudio {

// Choose between the model on this computer and an online one.
class OnlineDialog : public QDialog {
    Q_OBJECT
public:
    explicit OnlineDialog(const OnlineSettings& settings, QWidget* parent = nullptr);
    OnlineSettings settings() const { return settings_; }
    void accept() override;  // checks the fields first

private:
    void providerChanged();
    void addressChanged();
    void keep();  // copies the fields into settings_
    void loadModels();

    OnlineSettings settings_;
    QString shownBase_;  // the address the key and model fields belong to
    QNetworkAccessManager network_;
    QRadioButton* local_;
    QRadioButton* online_;
    QGroupBox* fields_;
    QComboBox* provider_;
    QLineEdit* address_;
    QLineEdit* key_;
    QComboBox* model_;
    QPushButton* load_;
    QLabel* status_;
};

}  // namespace forgestudio
