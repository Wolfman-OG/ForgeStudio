#include "ui/theme.hpp"

#include <QApplication>
#include <QEvent>
#include <QPalette>
#include <QStyle>
#include <QStyleFactory>
#include <QTimer>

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

QPalette paletteFor(const QString& theme) {
    return theme == QStringLiteral("dark")
               ? palette({0x2b, 0x2d, 0x31}, {0x1e, 0x1f, 0x22}, {0xe6, 0xe6, 0xe6},
                         {0x38, 0x3a, 0x40}, {0x80, 0x83, 0x8a})
               : palette({0xf2, 0xf2, 0xf2}, {0xff, 0xff, 0xff}, {0x1a, 0x1a, 0x1a},
                         {0xe8, 0xe8, 0xe8}, {0x8a, 0x8a, 0x8a});
}

// Desktop themes give some kinds of widget their own colours, which win over the
// application's, so those must be replaced too.
constexpr const char* kClasses[] = {
    "QAbstractButton", "QAbstractItemView", "QCheckBox",   "QComboBox",   "QDockWidget",
    "QGroupBox",       "QHeaderView",       "QLabel",      "QLineEdit",   "QListView",
    "QMenu",           "QMenuBar",          "QMessageBox", "QPushButton", "QRadioButton",
    "QTabBar",         "QTextEdit",         "QPlainTextEdit", "QToolButton", "QTreeView"};

void paint(const QString& theme) {
    const QPalette chosen = paletteFor(theme);
    QApplication::setPalette(chosen);
    for (const char* name : kClasses) {
        QApplication::setPalette(chosen, name);
    }
}

// The desktop can put its own colours back at any time (some do when a window or file
// chooser opens). Put the chosen ones back when that happens.
class Keeper : public QObject {
public:
    using QObject::QObject;
    QString theme = QStringLiteral("system");

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == qApp && theme != QStringLiteral("system") &&
            (event->type() == QEvent::ApplicationPaletteChange ||
             event->type() == QEvent::ThemeChange)) {
            QTimer::singleShot(0, this, [this] {
                const QColor wanted = paletteFor(theme).color(QPalette::Window);
                if (theme != QStringLiteral("system") &&
                    QApplication::palette().color(QPalette::Window) != wanted) {
                    paint(theme);
                }
            });
        }
        return false;
    }
};

}  // namespace

void applyTheme(const QString& theme) {
    // What the desktop gave us, to go back to.
    static const QString systemStyle = QApplication::style()->objectName();
    static const QPalette systemPalette = QApplication::palette();
    static const QList<QPalette> systemClassPalettes = [] {
        QList<QPalette> palettes;
        for (const char* name : kClasses) {
            palettes << QApplication::palette(name);
        }
        return palettes;
    }();
    static Keeper* keeper = [] {
        auto* k = new Keeper(qApp);
        qApp->installEventFilter(k);
        return k;
    }();
    keeper->theme = theme;
    if (theme == QStringLiteral("dark") || theme == QStringLiteral("light")) {
        QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
        paint(theme);
    } else {
        QApplication::setStyle(QStyleFactory::create(systemStyle));
        QApplication::setPalette(systemPalette);
        for (int i = 0; i < systemClassPalettes.size(); ++i) {
            QApplication::setPalette(systemClassPalettes[i], kClasses[i]);
        }
    }
}

}  // namespace forgestudio
