#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QWidget>

#include "core/models.hpp"

class QButtonGroup;
class QLabel;
class QProgressBar;
class QPushButton;
class QVBoxLayout;

namespace forgestudio {

// Lets the user pick one of the fitting models; nothing downloads until they press Download.
class ModelPanel : public QWidget {
    Q_OBJECT
public:
    explicit ModelPanel(ModelInstaller* installer, QWidget* parent = nullptr);
    void setOptions(const QList<ModelOption>& options);
    bool busy() const { return busy_; }
    // Starts downloading the option with this id.
    void download(const QString& id);

signals:
    void modelReady();
    void browseRequested();

private:
    void setBusy(bool busy);

    ModelInstaller* installer_;
    QList<ModelOption> options_;
    QVBoxLayout* choices_;
    QButtonGroup* group_;
    QLabel* status_;
    QProgressBar* progress_;
    QPushButton* button_;
    QPushButton* browse_;
    QElapsedTimer elapsed_;
    qint64 firstBytes_ = -1;
    QString name_;
    bool busy_ = false;
};

}  // namespace forgestudio
