#include "core/provider.hpp"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QSaveFile>

#include <algorithm>

namespace forgestudio {

QList<Preset> presets() {
    return {{"openrouter", "OpenRouter", "https://openrouter.ai/api/v1"},
            {"gemini", "Google Gemini",
             "https://generativelanguage.googleapis.com/v1beta/openai"},
            {"openai", "OpenAI", "https://api.openai.com/v1"},
            {"anthropic", "Anthropic", "https://api.anthropic.com/v1"},
            {"custom", "Other (type the address)", ""}};
}

bool isLoopback(const QUrl& url) {
    const QString host = url.host();
    return host == "127.0.0.1" || host == "localhost" || host == "::1";
}

bool validBaseUrl(const QString& text, QString* error) {
    const QUrl url(text, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasQuery() ||
        url.hasFragment()) {
        *error = QStringLiteral("Enter an address such as https://example.com/v1");
        return false;
    }
    if (url.scheme() != "https" && !(url.scheme() == "http" && isLoopback(url))) {
        *error = QStringLiteral(
            "The address must start with https:// (http:// only for this computer).");
        return false;
    }
    return true;
}

void prepareRequest(QNetworkRequest& request, const Endpoint& endpoint) {
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    if (!endpoint.apiKey.isEmpty()) {
        request.setRawHeader("Authorization", "Bearer " + endpoint.apiKey);
    }
    if (endpoint.provider == "anthropic") {  // needed to list models
        request.setRawHeader("x-api-key", endpoint.apiKey);
        request.setRawHeader("anthropic-version", "2023-06-01");
    }
}

QString apiError(int status, const QByteArray& body, const QString& fallback,
                 const QByteArray& apiKey) {
    const QJsonDocument document = QJsonDocument::fromJson(body);
    const QJsonObject object =
        document.isArray() ? document.array().first().toObject() : document.object();
    const QJsonValue error = object["error"];
    QString message = error.isString() ? error.toString() : error.toObject()["message"].toString();
    if (message.isEmpty()) {
        message = status >= 300 && status < 400
                      ? QStringLiteral("The server tried to redirect the request; check the address")
                      : fallback;
    }
    if (status == 401 || status == 403) {
        message = QStringLiteral("The API key was refused. ") + message;
    } else if (status == 429) {
        message = QStringLiteral("The provider's usage limit was reached. ") + message;
    }
    if (!apiKey.isEmpty()) {
        message.replace(QString::fromUtf8(apiKey), QStringLiteral("(key)"));
    }
    return message.left(600);
}

QStringList parseModelNames(const QByteArray& body) {
    QStringList names;
    for (const auto& value : QJsonDocument::fromJson(body).object()["data"].toArray()) {
        const QJsonObject model = value.toObject();
        const QJsonValue parameters = model["supported_parameters"];
        if (parameters.isArray() && !parameters.toArray().contains("tools")) {
            continue;
        }
        QString name = model["id"].toString();
        if (name.startsWith("models/")) {
            name = name.mid(7);
        }
        if (!name.isEmpty()) {
            names << name;
        }
    }
    names.sort();
    std::stable_partition(names.begin(), names.end(),
                          [](const QString& name) { return name.endsWith(":free"); });
    return names;
}

QString OnlineSettings::base() const {
    for (const Preset& preset : presets()) {
        if (preset.id == provider && !preset.base.isEmpty()) {
            return preset.base;
        }
    }
    QString text = customBase.trimmed();
    while (text.endsWith('/')) {
        text.chop(1);
    }
    return text;
}

Endpoint OnlineSettings::endpoint() const {
    return {provider, QUrl(base()), key().toUtf8(), model()};
}

OnlineSettings loadOnlineSettings(const QString& dataDir) {
    OnlineSettings settings;
    QFile file(dataDir + "/online.json");
    if (!file.open(QIODevice::ReadOnly)) {
        return settings;
    }
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    settings.enabled = object["enabled"].toBool();
    settings.provider = object["provider"].toString(settings.provider);
    settings.customBase = object["custom_base"].toString();
    const auto read = [&object](const char* name, QMap<QString, QString>* map) {
        const QJsonObject values = object[QLatin1String(name)].toObject();
        for (auto it = values.begin(); it != values.end(); ++it) {
            map->insert(it.key(), it.value().toString());
        }
    };
    read("keys", &settings.keys);
    read("models", &settings.models);
    return settings;
}

bool saveOnlineSettings(const QString& dataDir, const OnlineSettings& settings) {
    const auto write = [](const QMap<QString, QString>& map) {
        QJsonObject values;
        for (auto it = map.begin(); it != map.end(); ++it) {
            values.insert(it.key(), it.value());
        }
        return values;
    };
    QDir().mkpath(dataDir);
    QSaveFile file(dataDir + "/online.json");
    if (!file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        return false;
    }
    file.write(QJsonDocument(QJsonObject{{"enabled", settings.enabled},
                                         {"provider", settings.provider},
                                         {"custom_base", settings.customBase},
                                         {"keys", write(settings.keys)},
                                         {"models", write(settings.models)}})
                   .toJson());
    return file.commit();
}

}  // namespace forgestudio
