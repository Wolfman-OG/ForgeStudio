#pragma once

#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QThread>
#include <QUrl>

namespace forgestudio {

struct DownloadSpec {
    QUrl url;
    QString destination;  // final file; data is collected in "<destination>.part"
    qint64 size = 0;      // expected size in bytes; 0 if not known in advance
    QString sha256;       // expected checksum, lower-case hex
    qint64 maxSize = 0;   // upper limit when the size is not known
};

// Downloads one file, resuming a partial one, and accepts it only if the checksum (and size,
// when known) match. Hashing runs on a worker thread.
class Downloader : public QObject {
    Q_OBJECT
public:
    explicit Downloader(QObject* parent = nullptr);
    ~Downloader() override;
    void start(const DownloadSpec& spec);
    void cancel();  // keeps the partial file so a later start() resumes

signals:
    void progress(qint64 received, qint64 total);  // total is 0 if unknown
    void verifying();
    void finished(bool ok, const QString& error);

private:
    void readData();
    void replyFinished();
    void request();
    void verify();
    void hashThen(const QString& path, void (Downloader::*next)(const QString& hash));
    void existingHashed(const QString& hash);
    void partHashed(const QString& hash);
    qint64 limit() const { return spec_.size > 0 ? spec_.size : spec_.maxSize; }
    bool acceptResponse();

    QNetworkAccessManager network_;
    QNetworkReply* reply_ = nullptr;
    QFile part_;
    DownloadSpec spec_;
    qint64 offset_ = 0;
    qint64 total_ = 0;
    QThread* hasher_ = nullptr;
    bool cancelled_ = false;
    bool alreadyComplete_ = false;
    bool checked_ = false;
    QString failure_;
};

QString fileSha256(const QString& path);  // empty if the file cannot be read

}  // namespace forgestudio
