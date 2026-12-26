#include <QApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#include <QNetworkReply>
#include <QStandardPaths>
#include <QTextStream>

#include <cstdio>
#include <memory>

#include "ask.hpp"
#include "core/app_options.hpp"
#include "core/hardware.hpp"
#include "core/manifest.hpp"
#include "core/models.hpp"
#include "core/runtime.hpp"
#include "core/server.hpp"
#include "ui/main_window.hpp"

namespace {

// --check-server: load the installed model, ask one question, print the answer and stop.
int checkServer(const QString& dataDir) {
    QTextStream out(stdout);
    QTextStream err(stderr);
    QString error;
    const auto config = forgestudio::serverConfig(dataDir, &error);
    if (!error.isEmpty()) {
        err << error << '\n';
        return 1;
    }
    forgestudio::ServerSupervisor server;
    QNetworkAccessManager network;
    network.setProxy(QNetworkProxy::NoProxy);
    int result = 1;

    QObject::connect(&server, &forgestudio::ServerSupervisor::stopped, &server,
                     [&](const QString& reason) {
                         if (!reason.isEmpty()) {
                             err << reason << '\n';
                             err.flush();
                             result = 1;
                         }
                         QCoreApplication::exit(result);
                     });
    QObject::connect(&server, &forgestudio::ServerSupervisor::ready, &server, [&] {
        out << "Model loaded; asking a question...\n";
        out.flush();
        QNetworkRequest request(QUrl(server.baseUrl().toString() + "/v1/chat/completions"));
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        request.setRawHeader("Authorization", "Bearer " + server.apiKey());
        request.setTransferTimeout(15 * 60 * 1000);
        const QJsonObject body{
            {"messages", QJsonArray{QJsonObject{{"role", "user"},
                                                {"content", "Reply with the word ready."}}}},
            {"chat_template_kwargs", QJsonObject{{"enable_thinking", false}}},
            {"max_tokens", 32}};
        QNetworkReply* reply = network.post(request, QJsonDocument(body).toJson());
        QObject::connect(reply, &QNetworkReply::finished, &server, [&, reply] {
            const auto answer = QJsonDocument::fromJson(reply->readAll())
                                    .object()["choices"][0]["message"]["content"]
                                    .toString()
                                    .trimmed();
            if (reply->error() == QNetworkReply::NoError && !answer.isEmpty()) {
                out << "Answer: " << answer << '\n';
                out.flush();
                result = 0;
            } else {
                err << "No answer from the model: " << reply->errorString() << '\n';
                err.flush();
            }
            reply->deleteLater();
            server.stop();
        });
    });
    QMetaObject::invokeMethod(&server, [&] { server.start(config); }, Qt::QueuedConnection);
    return QCoreApplication::exec();
}

}  // namespace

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

    // The command-line modes must work without a display.
    std::unique_ptr<QCoreApplication> app;
    const bool headless = options.scan || options.setupRuntime || options.listModels ||
                          !options.downloadModel.isEmpty() || options.checkServer ||
                          !options.ask.isEmpty();
    if (headless) {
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

    if (!options.provider.isEmpty()) {
        const auto* provider = forgestudio::findProvider(options.provider);
        const QByteArray key = qgetenv(options.apiKeyEnv.toUtf8().constData());
        const QString model = options.model.isEmpty() ? provider->defaultModel : options.model;
        return forgestudio::runAskOnline(
            options.workspace, options.ask, options.allowWrites,
            forgestudio::onlineEndpoint(*provider, model, options.chatUrl, key));
    }
    if (!options.ask.isEmpty()) {
        return forgestudio::runAsk(dataDir, options.workspace, options.ask, options.allowWrites);
    }
    if (options.checkServer) {
        return checkServer(dataDir);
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

    QFile modelFile(QStringLiteral(":/config/models.json"));
    QString modelError;
    const auto models = forgestudio::parseModels(
        modelFile.open(QIODevice::ReadOnly) ? modelFile.readAll() : QByteArray(), &modelError);
    if (!modelError.isEmpty()) {
        err << modelError << '\n';
        return 1;
    }
    forgestudio::ModelInstaller modelInstaller(dataDir);

    if (options.listModels || !options.downloadModel.isEmpty()) {
        const auto manifestPath = dataDir + QStringLiteral("/runtime_manifest.json");
        const QString variant =
            forgestudio::readManifest(manifestPath)["variant"].toString();
        auto machine = hardware;
        machine.diskFreeBytes = forgestudio::modelDiskBytes(hardware, dataDir);
        const auto fits = forgestudio::fitModels(
            models, machine,
            variant.isEmpty() || variant == QStringLiteral("vulkan"));
        if (options.listModels) {
            for (const auto& option : fits) {
                out << option.model.id << "  " << option.model.name << "  about "
                    << QString::number(option.model.approxBytes / 1e9, 'f', 1) << " GB  "
                    << option.model.license << (option.onGpu ? "  GPU" : "  CPU")
                    << (option.recommended ? "  (recommended)" : "") << '\n';
            }
            if (fits.isEmpty()) {
                out << "No listed model fits this computer.\n";
            }
            return 0;
        }
        for (const auto& option : fits) {
            if (option.model.id != options.downloadModel) {
                continue;
            }
            using Models = forgestudio::ModelInstaller;
            int shown = -1;
            QObject::connect(&modelInstaller, &Models::progress, app.get(),
                             [&](qint64 received, qint64 total) {
                                 const int tenth = total > 0 ? int(received * 10 / total) : 0;
                                 if (tenth > shown) {
                                     shown = tenth;
                                     out << tenth * 10 << "%\n";
                                     out.flush();
                                 }
                             });
            QObject::connect(&modelInstaller, &Models::finished, app.get(),
                             [&](bool ok, const QString& error) {
                                 if (ok) {
                                     out << "Model ready\n";
                                 } else {
                                     err << error << '\n';
                                 }
                                 out.flush();
                                 err.flush();
                                 QCoreApplication::exit(ok ? 0 : 1);
                             });
            const auto chosen = option.model;
            QMetaObject::invokeMethod(
                app.get(), [&modelInstaller, chosen] { modelInstaller.start(chosen); },
                Qt::QueuedConnection);
            return app->exec();
        }
        err << "Not a model that fits this computer: " << options.downloadModel << '\n';
        return 1;
    }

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

    forgestudio::ServerSupervisor server;
    forgestudio::MainWindow window(options.workspace, hardware);
    window.show();
    window.setModels(models, &modelInstaller, dataDir);
    window.setServer(&server);
    window.setUpRuntime(&installer);
    return app->exec();
}
