#pragma once

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>
#include <QUrl>

class QNetworkRequest;

namespace forgestudio {

// Where chat requests go. `base` ends before "/chat/completions".
struct Endpoint {
    QString provider = QStringLiteral("local");
    QUrl base;
    QByteArray apiKey;
    QString model;  // empty for the local server
    bool local() const { return provider == QStringLiteral("local"); }
};

struct Preset {
    QString id;
    QString name;
    QString base;  // empty for "custom"
};

QList<Preset> presets();
// HTTPS only, except for a server on this computer. `error` says what is wrong.
bool validBaseUrl(const QString& text, QString* error);
bool isLoopback(const QUrl& url);
// Adds the key, refuses redirects (they could carry the key elsewhere) and sets provider headers.
void prepareRequest(QNetworkRequest& request, const Endpoint& endpoint);
// A readable message from an error reply, with the key removed.
QString apiError(int status, const QByteArray& body, const QString& fallback,
                 const QByteArray& apiKey);
// Model names from a /models reply; only those that can use tools, where the reply says.
QStringList parseModelNames(const QByteArray& body);

struct OnlineSettings {
    bool enabled = false;
    QString provider = QStringLiteral("openrouter");
    QString customBase;

    // Keys and models are remembered per address, so a key is never sent to another one.
    QString base() const;
    QString key() const { return keys.value(base()); }
    QString model() const { return models.value(base()); }
    Endpoint endpoint() const;
    QMap<QString, QString> keys;
    QMap<QString, QString> models;
};

OnlineSettings loadOnlineSettings(const QString& dataDir);
// Writes online.json so that only this user can read it.
bool saveOnlineSettings(const QString& dataDir, const OnlineSettings& settings);

}  // namespace forgestudio
