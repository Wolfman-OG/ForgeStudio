#include <QApplication>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QTextStream>

#include <cstdio>
#include <memory>

#include "core/app_options.hpp"
#include "core/hardware.hpp"
#include "ui/main_window.hpp"

int main(int argc, char* argv[]) {
    // Parse before creating the GUI so --help and --version work without a display.
    QStringList arguments;
    for (int i = 0; i < argc; ++i) {
        arguments << QString::fromLocal8Bit(argv[i]);
    }
    const auto options = forgestudio::parseOptions(arguments);

    QTextStream out(stdout);
    QTextStream err(stderr);
    if (!options.error.isEmpty()) {
        err << options.error << '\n' << forgestudio::helpText();
        return 2;
    }
    if (options.help) {
        out << forgestudio::helpText();
        return 0;
    }
    if (options.version) {
        out << "ForgeStudio " << FORGESTUDIO_VERSION << '\n';
        return 0;
    }

    // --scan must work without a display, so it gets a non-GUI application.
    std::unique_ptr<QCoreApplication> app;
    if (options.scan) {
        app = std::make_unique<QCoreApplication>(argc, argv);
    } else {
        app = std::make_unique<QApplication>(argc, argv);
        QGuiApplication::setDesktopFileName(QStringLiteral("forgestudio"));
    }
    QCoreApplication::setApplicationName(QStringLiteral("forgestudio"));
    QCoreApplication::setApplicationVersion(QStringLiteral(FORGESTUDIO_VERSION));

    const QString dataDir =
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const auto hardware = forgestudio::scanHardware(dataDir);
    QString saveError;
    const bool saved = forgestudio::saveProfile(
        hardware, dataDir + QStringLiteral("/hardware_baseline.json"), &saveError);
    if (!saved) {
        err << saveError << '\n';
        err.flush();
    }

    if (options.scan) {
        out << QJsonDocument(forgestudio::toJson(hardware)).toJson();
        return saved ? 0 : 1;
    }

    forgestudio::MainWindow window(options.workspace, hardware);
    window.show();
    return app->exec();
}
