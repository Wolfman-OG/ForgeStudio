#include "ui/review_panel.hpp"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSyntaxHighlighter>
#include <QVBoxLayout>

#include "core/diff.hpp"

namespace forgestudio {
namespace {

class DiffColors : public QSyntaxHighlighter {
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;

protected:
    void highlightBlock(const QString& text) override {
        QTextCharFormat format;
        if (text.startsWith('+')) {
            format.setBackground(QColor(0xd7, 0xf5, 0xd3));
        } else if (text.startsWith('-')) {
            format.setBackground(QColor(0xfa, 0xd7, 0xd7));
        } else {
            return;
        }
        format.setForeground(Qt::black);  // readable on dark themes too
        setFormat(0, text.size(), format);
    }
};

}  // namespace

ReviewPanel::ReviewPanel(QWidget* parent) : QWidget(parent) {
    title_ = new QLabel(this);
    title_->setTextFormat(Qt::PlainText);
    title_->setWordWrap(true);
    diff_ = new QPlainTextEdit(this);
    diff_->setObjectName(QStringLiteral("diff"));
    diff_->setReadOnly(true);
    diff_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    diff_->setLineWrapMode(QPlainTextEdit::WidgetWidth);  // nothing hides off to the right
    colors_ = new DiffColors(diff_->document());
    reject_ = new QPushButton(QStringLiteral("Reject"), this);
    reject_->setObjectName(QStringLiteral("reject"));
    approve_ = new QPushButton(this);
    approve_->setObjectName(QStringLiteral("approve"));

    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(reject_);
    buttons->addWidget(approve_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(title_);
    layout->addWidget(diff_, 1);
    layout->addLayout(buttons);

    connect(approve_, &QPushButton::clicked, this, [this] { emit decided(true); });
    connect(reject_, &QPushButton::clicked, this, [this] { emit decided(false); });
}

void ReviewPanel::show(const QString& path, const QString& before, const QString& after) {
    title_->setText(QStringLiteral("The model wants to change %1").arg(visible(path)));
    colors_->setDocument(diff_->document());
    approve_->setText(QStringLiteral("Approve change"));
    diff_->setPlainText(diffText(before, after));
    setVisible(true);
    reject_->setFocus();  // a stray key press must not approve
}

void ReviewPanel::showCommand(const QString& title, const QString& details) {
    title_->setText(visible(title));
    colors_->setDocument(nullptr);  // this is not a diff
    QStringList lines;
    for (const QString& line : details.split('\n')) {
        lines << visible(line);
    }
    approve_->setText(QStringLiteral("Run it"));
    diff_->setPlainText(lines.join('\n'));
    setVisible(true);
    reject_->setFocus();
}

}  // namespace forgestudio
