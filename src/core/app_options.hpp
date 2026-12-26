#pragma once

#include <QString>
#include <QStringList>

namespace forgestudio {

struct AppOptions {
    QString workspace;  // canonical directory path; empty if none was given
    QString error;      // empty on success
    bool help = false;
    bool version = false;
    bool scan = false;
    bool setupRuntime = false;
    bool listModels = false;
    bool checkServer = false;
    QString ask;  // prompt for one request
    bool allowWrites = false;
    QString downloadModel;  // model id
    // --ask against an online service instead of the local model.
    QString provider;    // gemini, claude or custom
    QString model;       // overrides the provider's default model
    QString chatUrl;     // the custom provider's address
    QString apiKeyEnv;   // name of the environment variable holding the key
};

// `arguments` includes the program name, as QCoreApplication::arguments() does.
AppOptions parseOptions(const QStringList& arguments);

QString helpText();

}  // namespace forgestudio
