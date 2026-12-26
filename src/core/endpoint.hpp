#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>

namespace forgestudio {

// Where chat requests go: the local llama-server, or an online service that speaks the same
// OpenAI-style chat format.
struct Endpoint {
    QUrl chatUrl;
    QByteArray apiKey;
    QString model;  // sent only when not empty; llama-server does not need it
    QString label;  // shown to the user, never contains the key
    bool online = false;
};

Endpoint localEndpoint(const QUrl& baseUrl, const QByteArray& apiKey);

struct Provider {
    QString id;  // letters, digits, '-' only (used in file names)
    QString name;
    QString chatUrl;  // empty for a custom service
    QString defaultModel;
    QString note;
};

const QList<Provider>& providers();
const Provider* findProvider(const QString& id);

// Builds the endpoint for a provider. `customUrl` is used only by the custom provider.
Endpoint onlineEndpoint(const Provider& provider, const QString& model, const QString& customUrl,
                        const QByteArray& apiKey);

bool isLoopback(const QUrl& url);

// Empty if the endpoint is safe to use. Online services must use https (a loopback address may
// use http, for tests), need a key and a model, and the URL must not carry a password.
QString endpointProblem(const Endpoint& endpoint);

}  // namespace forgestudio
