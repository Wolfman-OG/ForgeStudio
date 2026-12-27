#include "ui/theme.hpp"

#include <QApplication>
#include <QPalette>
#include <QStyle>
#include <QStyleFactory>

namespace forgestudio {
namespace {

QPalette palette(const QColor& window, const QColor& base, const QColor& text,
                 const QColor& button, const QColor& faded) {
    QPalette p;
    for (const auto role : {QPalette::Window, QPalette::ToolTipBase}) {
        p.setColor(role, window);
    }
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, window);
    p.setColor(QPalette::Button, button);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
                            QPalette::ToolTipText}) {
        p.setColor(role, text);
        p.setColor(QPalette::Disabled, role, faded);
    }
    p.setColor(QPalette::PlaceholderText, faded);
    p.setColor(QPalette::Highlight, QColor(0x2f, 0x6f, 0xd6));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Link, window.lightness() < 128 ? QColor(0x7a, 0xb0, 0xff)
                                                        : QColor(0x1a, 0x55, 0xb8));
    return p;
}

}  // namespace

void applyTheme(const QString& theme) {
    // What the desktop gave us, to go back to.
    static const QString systemStyle = QApplication::style()->objectName();
    static const QPalette systemPalette = QApplication::palette();
    if (theme == QStringLiteral("dark")) {
        QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
        QApplication::setPalette(palette({0x2b, 0x2d, 0x31}, {0x1e, 0x1f, 0x22},
                                         {0xe6, 0xe6, 0xe6}, {0x38, 0x3a, 0x40},
                                         {0x80, 0x83, 0x8a}));
    } else if (theme == QStringLiteral("light")) {
        QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
        QApplication::setPalette(palette({0xf2, 0xf2, 0xf2}, {0xff, 0xff, 0xff},
                                         {0x1a, 0x1a, 0x1a}, {0xe8, 0xe8, 0xe8},
                                         {0x8a, 0x8a, 0x8a}));
    } else {
        QApplication::setStyle(QStyleFactory::create(systemStyle));
        QApplication::setPalette(systemPalette);
    }
}

}  // namespace forgestudio
