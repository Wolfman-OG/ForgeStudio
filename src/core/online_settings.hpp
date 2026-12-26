#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace forgestudio {

// What the user chose last time for the online option. API keys are kept only if the user asks,
// in a file that only they can read (there is no system keychain dependency).
class OnlineSettings {
public:
    struct Saved {
        QString provider;
        QString model;
        QString customUrl;
        QStringList consented;  // provider ids the user agreed to send data to
    };

    // `dir` is the folder to use; empty means the app's config folder.
    explicit OnlineSettings(QString dir = {});

    Saved load() const;
    bool save(const Saved& saved) const;

    QByteArray key(const QString& provider) const;
    bool saveKey(const QString& provider, const QByteArray& key) const;
    void forgetKey(const QString& provider) const;

private:
    QString keyPath(const QString& provider) const;
    QString dir_;
};

}  // namespace forgestudio
