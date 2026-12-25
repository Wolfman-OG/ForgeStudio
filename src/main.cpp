#include <QApplication>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkProxyFactory>
#include <QStandardPaths>
#include <QTextStream>

#include <cstdio>
#include <memory>

#include "core/app_options.hpp"
#include "core/hardware.hpp"
#include "core/runtime.hpp"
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

    // --scan and --setup-runtime must work without a display.
    std::unique_ptr<QCoreApplication> app;
    if (options.scan || options.setupRuntime) {
        app = std::make_unique<QCoreApplication>(argc, argv);
    } else {
        app = std::make_unique<QApplication>(argc, argv);
        QGuiApplication::setDesktopFileName(QStringLiteral("forgestudio"));
    }
    QCoreApplication::setApplicationName(QStringLiteral("forgestudio"));
    QCoreApplication::setApplicationVersion(QStringLiteral(FORGESTUDIO_VERSION));

    QNetworkProxyFactory::setUseSystemConfiguration(true);  // honour https_proxy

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

    QFile manifest(QStringLiteral(":/config/llama_runtime.json"));
    QString manifestError;
    const bool opened = manifest.open(QIODevice::ReadOnly);
    const auto spec = forgestudio::parseRuntimeSpec(
        opened ? manifest.readAll() : QByteArray(), &manifestError);
    if (!manifestError.isEmpty()) {
        err << manifestError << '\n';
        return 1;
    }
    forgestudio::RuntimeInstaller installer(spec, dataDir);

    if (options.setupRuntime) {
        using Installer = forgestudio::RuntimeInstaller;
        QObject::connect(&installer, &Installer::status, app.get(), [&out](const QString& text) {
            out << text << '\n';
            out.flush();
        });
        QObject::connect(&installer, &Installer::finished, app.get(),
                         [&](bool ok, const QString& error) {
                             if (ok) {
                                 out << "Ready: " << installer.serverPath() << '\n';
                             } else {
                                 err << error << '\n';
                             }
                             out.flush();
                             err.flush();
                             QCoreApplication::exit(ok ? 0 : 1);
                         });
        // Queued, so that exit() is called only once the event loop is running.
        QMetaObject::invokeMethod(
            app.get(), [&] { installer.start(hardware); }, Qt::QueuedConnection);
        return app->exec();
    }

    forgestudio::MainWindow window(options.workspace, hardware);
    window.show();
    window.setUpRuntime(&installer);
    return app->exec();
}
