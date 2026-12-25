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
        "  -h, --help         Show this help.\n"
        "  -v, --version      Show the version.\n");
}

}  // namespace forgestudio
