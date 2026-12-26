#include "core/app_options.hpp"

#include <QCommandLineParser>
#include <QFileInfo>

namespace forgestudio {
namespace {

const QString kWorkspace = QStringLiteral("workspace");

void configure(QCommandLineParser& parser) {
    parser.addOption({kWorkspace, QStringLiteral("Folder the tools may work in."),
                      QStringLiteral("dir")});
    parser.addOption({QStringLiteral("setup-runtime"),
                      QStringLiteral("Download and test llama.cpp without opening a window.")});
    parser.addOption({QStringLiteral("list-models"),
                      QStringLiteral("List the models that fit this computer.")});
    parser.addOption({QStringLiteral("download-model"),
                      QStringLiteral("Download one of the listed models."), QStringLiteral("id")});
    parser.addOption({QStringLiteral("check-server"),
                      QStringLiteral("Load the model, ask it one question and stop.")});
    parser.addOption({QStringLiteral("ask"), QStringLiteral("Run one request in the workspace."),
                      QStringLiteral("prompt")});
    parser.addOption({QStringLiteral("allow-writes"),
                      QStringLiteral("Let --ask change files.")});
    parser.addOption({QStringLiteral("provider"),
                      QStringLiteral("Send --ask to an online service: gemini, claude or custom."),
                      QStringLiteral("name")});
    parser.addOption({QStringLiteral("api-key-env"),
                      QStringLiteral("Environment variable that holds the API key."),
                      QStringLiteral("NAME")});
    parser.addOption({QStringLiteral("model"),
                      QStringLiteral("Model name for the online service."), QStringLiteral("name")});
    parser.addOption({QStringLiteral("chat-url"),
                      QStringLiteral("Chat address for --provider custom."), QStringLiteral("url")});
    parser.addOption({QStringLiteral("scan"),
                      QStringLiteral("Scan the hardware, save and print the result.")});
}

}  // namespace

AppOptions parseOptions(const QStringList& arguments) {
    QCommandLineParser parser;
    configure(parser);
    const QCommandLineOption help = parser.addHelpOption();
    const QCommandLineOption version = parser.addVersionOption();

    AppOptions options;
    if (!parser.parse(arguments)) {
        options.error = parser.errorText();
        return options;
    }
    options.help = parser.isSet(help);
    options.version = parser.isSet(version);
    options.scan = parser.isSet(QStringLiteral("scan"));
    options.setupRuntime = parser.isSet(QStringLiteral("setup-runtime"));
    options.listModels = parser.isSet(QStringLiteral("list-models"));
    options.checkServer = parser.isSet(QStringLiteral("check-server"));
    options.ask = parser.value(QStringLiteral("ask"));
    options.allowWrites = parser.isSet(QStringLiteral("allow-writes"));
    if (parser.isSet(QStringLiteral("ask")) && options.ask.isEmpty()) {
        options.error = QStringLiteral("--ask needs a prompt");
        return options;
    }
    options.downloadModel = parser.value(QStringLiteral("download-model"));
    if (parser.isSet(QStringLiteral("download-model")) && options.downloadModel.isEmpty()) {
        options.error = QStringLiteral("--download-model needs a model id");
        return options;
    }

    options.provider = parser.value(QStringLiteral("provider"));
    options.apiKeyEnv = parser.value(QStringLiteral("api-key-env"));
    options.model = parser.value(QStringLiteral("model"));
    options.chatUrl = parser.value(QStringLiteral("chat-url"));
    if (parser.isSet(QStringLiteral("provider"))) {
        if (options.provider != QStringLiteral("gemini") &&
            options.provider != QStringLiteral("claude") &&
            options.provider != QStringLiteral("custom")) {
            options.error = QStringLiteral("--provider must be gemini, claude or custom");
            return options;
        }
        if (options.ask.isEmpty()) {
            options.error = QStringLiteral("--provider is used with --ask");
            return options;
        }
        if (options.apiKeyEnv.isEmpty()) {
            options.error = QStringLiteral(
                "--provider needs --api-key-env NAME (the key is read from that variable, "
                "never from the command line)");
            return options;
        }
        if (options.provider == QStringLiteral("custom") && options.chatUrl.isEmpty()) {
            options.error = QStringLiteral("--provider custom needs --chat-url");
            return options;
        }
    }

    if (!parser.positionalArguments().isEmpty()) {
        options.error = QStringLiteral("Unexpected argument: %1")
                            .arg(parser.positionalArguments().constFirst());
        return options;
    }

    if (parser.isSet(kWorkspace)) {
        const QString value = parser.value(kWorkspace);
        const QFileInfo info(value);
        if (value.isEmpty() || !info.isDir()) {
            options.error = QStringLiteral("Workspace is not a folder: %1").arg(value);
            return options;
        }
        options.workspace = info.canonicalFilePath();
    }
    return options;
}

QString helpText() {
    return QStringLiteral(
        "Usage: forgestudio [options]\n"
        "  --workspace <dir>  Folder the tools may work in.\n"
        "  --scan             Scan the hardware, save and print the result.\n"
        "  --setup-runtime    Download and test llama.cpp without opening a window.\n"
        "  --list-models      List the models that fit this computer.\n"
        "  --download-model <id>  Download one of the listed models.\n"
        "  --check-server     Load the model, ask it one question and stop.\n"
        "  --ask <prompt>     Run one request in the workspace.\n"
        "  --allow-writes     Let --ask change files.\n"
        "  --provider <gemini|claude|custom>  Send --ask to an online service instead.\n"
        "  --api-key-env <NAME>  Environment variable holding the API key.\n"
        "  --model <name>     Model for the online service.\n"
        "  --chat-url <url>   Chat address for --provider custom.\n"
        "  -h, --help         Show this help.\n"
        "  -v, --version      Show the version.\n");
}

}  // namespace forgestudio
