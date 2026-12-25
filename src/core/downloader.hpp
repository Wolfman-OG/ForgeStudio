#pragma once

#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QUrl>

namespace forgestudio {

struct DownloadSpec {
    QUrl url;
    QString destination;  // final file; data is collected in "<destination>.part"
    qint64 size = 0;      // expected size in bytes
    QString sha256;       // expected checksum, lower-case hex
};

// Downloads one file, resuming a partial one, and accepts it only if size and checksum match.
class Downloader : public QObject {
    Q_OBJECT
public:
    explicit Downloader(QObject* parent = nullptr);
    void start(const DownloadSpec& spec);
    void cancel();  // keeps the partial file so a later start() resumes

signals:
    void progress(qint64 received, qint64 total);
    void finished(bool ok, const QString& error);

private:
    void readData();
    void replyFinished();
    void verify();
    bool acceptResponse();

    QNetworkAccessManager network_;
    QNetworkReply* reply_ = nullptr;
    QFile part_;
    DownloadSpec spec_;
    qint64 offset_ = 0;
    bool checked_ = false;
    QString failure_;
};

QString fileSha256(const QString& path);  // empty if the file cannot be read

}  // namespace forgestudio
