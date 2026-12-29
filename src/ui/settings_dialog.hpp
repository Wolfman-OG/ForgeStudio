#pragma once

#include <QDialog>

#include "core/settings.hpp"

class QComboBox;
class QLabel;
class QLineEdit;

namespace forgestudio {

// Appearance, models, and where to find Blender and VS Code.
class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    SettingsDialog(const Settings& settings, const QString& modelSummary,
                   QWidget* parent = nullptr);
    Settings settings() const;

signals:
    void localModelsRequested();
    void onlineRequested();

private:
    struct Connection {
        QString command;  // looked up when the box is empty
        QLineEdit* path = nullptr;
        QLabel* state = nullptr;
    };
    QWidget* connectionBox(Connection& connection, const QString& title, const QString& command,
                           const QString& path);
    void refresh(const Connection& connection);
    void test(const Connection& connection);
    void testBlender(QLabel* state, const QString& blender);
    QWidget* mcpBox(const QString& command);

    QString theme_;  // chosen in the Theme menu; passed through unchanged
    Connection blender_;
    Connection code_;
    QLineEdit* mcp_ = nullptr;
};

}  // namespace forgestudio
