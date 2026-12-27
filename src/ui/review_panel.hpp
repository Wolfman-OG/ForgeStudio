#pragma once

#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSyntaxHighlighter;

namespace forgestudio {

// Shows a proposed file change and waits for Approve or Reject.
class ReviewPanel : public QWidget {
    Q_OBJECT
public:
    explicit ReviewPanel(QWidget* parent = nullptr);
    void show(const QString& path, const QString& before, const QString& after);
    void showCommand(const QString& title, const QString& details);

signals:
    void decided(bool approved);

private:
    QLabel* title_;
    QPlainTextEdit* diff_;
    QPushButton* reject_;
    QPushButton* approve_;
    QSyntaxHighlighter* colors_;
};

}  // namespace forgestudio
