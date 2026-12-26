#include "core/endpoint.hpp"

#include <QHostAddress>

namespace forgestudio {

Endpoint localEndpoint(const QUrl& baseUrl, const QByteArray& apiKey) {
    Endpoint endpoint;
    endpoint.chatUrl = QUrl(baseUrl.toString() + "/v1/chat/completions");
    endpoint.apiKey = apiKey;
    endpoint.label = QStringLiteral("local model");
    return endpoint;
}

const QList<Provider>& providers() {
    static const QList<Provider> list = {
        {QStringLiteral("gemini"), QStringLiteral("Google Gemini"),
         QStringLiteral("https://generativelanguage.googleapis.com/v1beta/openai/chat/completions"),
         QStringLiteral("gemini-3.8-flash"),
         QStringLiteral("Needs a Gemini API key (from Google AI Studio). Uses Google's "
                        "OpenAI-compatible endpoint. Model names change; if the service says the "
                        "model is not found, type a current one.")},
        {QStringLiteral("claude"), QStringLiteral("Anthropic Claude"),
         QStringLiteral("https://api.anthropic.com/v1/chat/completions"),
         QStringLiteral("claude-sonnet-5-5"),
         QStringLiteral("Needs a Claude Developer API key from the Claude Console. A Claude chat "
                        "subscription does not include API access. Anthropic describes this "
                        "OpenAI-compatible endpoint as meant for testing and comparison, not for "
                        "production use.")},
        {QStringLiteral("custom"), QStringLiteral("Other (OpenAI-compatible)"), QString(),
         QString(),
         QStringLiteral("Any service that accepts the OpenAI chat format. Enter the full chat "
                        "address, ending in /chat/completions.")},
    };
    return list;
}

const Provider* findProvider(const QString& id) {
    for (const Provider& provider : providers()) {
        if (provider.id == id) {
            return &provider;
        }
    }
    return nullptr;
}

Endpoint onlineEndpoint(const Provider& provider, const QString& model, const QString& customUrl,
                        const QByteArray& apiKey) {
    Endpoint endpoint;
    endpoint.online = true;
    endpoint.chatUrl = QUrl(provider.chatUrl.isEmpty() ? customUrl.trimmed() : provider.chatUrl);
    endpoint.apiKey = apiKey.trimmed();
    endpoint.model = model.trimmed();
    endpoint.label = provider.name;
    return endpoint;
}

bool isLoopback(const QUrl& url) {
    const QString host = url.host();
    if (host.compare(QStringLiteral("localhost"), Qt::CaseInsensitive) == 0) {
        return true;
    }
    QHostAddress address;
    return address.setAddress(host) && address.isLoopback();
}

QString endpointProblem(const Endpoint& endpoint) {
    if (!endpoint.online) {
        return {};
    }
    const QUrl& url = endpoint.chatUrl;
    if (!url.isValid() || url.host().isEmpty()) {
        return QStringLiteral("The service address is not valid.");
    }
    if (!url.userInfo().isEmpty()) {
        return QStringLiteral("The service address must not contain a user name or password.");
    }
    const bool secure = url.scheme() == QStringLiteral("https");
    if (!secure && !(url.scheme() == QStringLiteral("http") && isLoopback(url))) {
        return QStringLiteral("The service address must start with https:// so your key and "
                              "files are encrypted on the way.");
    }
    if (endpoint.apiKey.isEmpty()) {
        return QStringLiteral("Enter your API key.");
    }
    if (endpoint.apiKey.contains('\n') || endpoint.apiKey.contains('\r')) {
        return QStringLiteral("The API key must be on one line.");
    }
    if (endpoint.model.isEmpty()) {
        return QStringLiteral("Enter a model name.");
    }
    return {};
}

}  // namespace forgestudio
