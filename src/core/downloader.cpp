#include "core/downloader.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QNetworkRequest>

#include <memory>

namespace forgestudio {

QString fileSha256(const QString& path) {
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) {
        return {};
    }
    return QString::fromLatin1(hash.result().toHex());
}

Downloader::Downloader(QObject* parent) : QObject(parent) {}

Downloader::~Downloader() {
    if (hasher_ != nullptr) {
        hasher_->disconnect(this);
        hasher_->wait();
        delete hasher_;
    }
}

void Downloader::start(const DownloadSpec& spec) {
    if (reply_ != nullptr || hasher_ != nullptr) {
        return;  // already running
    }
    spec_ = spec;
    failure_.clear();
    checked_ = false;
    cancelled_ = false;
    alreadyComplete_ = false;
    total_ = spec_.size;
    QDir().mkpath(QFileInfo(spec_.destination).absolutePath());
    part_.setFileName(spec_.destination + QStringLiteral(".part"));

    if (QFileInfo::exists(spec_.destination)) {
        hashThen(spec_.destination, &Downloader::existingHashed);
        return;
    }
    request();
}

void Downloader::existingHashed(const QString& hash) {
    if (hash == spec_.sha256) {
        emit finished(true, {});
        return;
    }
    QFile::remove(spec_.destination);
    request();
}

void Downloader::request() {
    offset_ = part_.exists() ? part_.size() : 0;
    if (spec_.size > 0 && offset_ == spec_.size) {
        verify();
        return;
    }
    if (limit() > 0 && offset_ > limit()) {
        part_.remove();
        offset_ = 0;
    }
    if (!part_.open(QIODevice::WriteOnly | QIODevice::Append)) {
        emit finished(false, QStringLiteral("Cannot write %1: %2")
                                 .arg(part_.fileName(), part_.errorString()));
        return;
    }

    QNetworkRequest request(spec_.url);
    request.setTransferTimeout(60000);  // abort if nothing arrives for a minute
    request.setRawHeader("Accept-Encoding", "identity");
    if (offset_ > 0) {
        request.setRawHeader("Range", "bytes=" + QByteArray::number(offset_) + "-");
    }
    reply_ = network_.get(request);
    connect(reply_, &QNetworkReply::readyRead, this, &Downloader::readData);
    connect(reply_, &QNetworkReply::finished, this, &Downloader::replyFinished);
}

void Downloader::cancel() {
    cancelled_ = true;
    if (reply_ != nullptr) {
        failure_ = QStringLiteral("Cancelled");
        reply_->abort();
    }
}

// Decides from the status line whether the body may be appended to the partial file.
bool Downloader::acceptResponse() {
    const int status = reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const qint64 length = reply_->header(QNetworkRequest::ContentLengthHeader).toLongLong();
    if (status == 200) {
        if (offset_ > 0) {  // the server ignored the range: start over
            part_.resize(0);
            offset_ = 0;
        }
        if (spec_.size == 0) {
            total_ = length;
        }
        return true;
    }
    if (spec_.size == 0 && length > 0) {
        total_ = offset_ + length;
    }
    const QByteArray expected = "bytes " + QByteArray::number(offset_) + "-";
    return status == 206 && reply_->rawHeader("Content-Range").startsWith(expected);
}

void Downloader::readData() {
    if (!failure_.isEmpty()) {
        return;
    }
    // 416 to a resume request: there is nothing left to fetch. The checksum decides.
    if (offset_ > 0 &&
        reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 416) {
        alreadyComplete_ = true;
        reply_->readAll();
        return;
    }
    if (!checked_) {
        if (!acceptResponse()) {
            failure_ = QStringLiteral("Server returned an unexpected response (HTTP %1)")
                           .arg(reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt());
            reply_->abort();
            return;
        }
        checked_ = true;
    }
    const QByteArray data = reply_->readAll();
    if (limit() > 0 && part_.size() + data.size() > limit()) {
        failure_ = QStringLiteral("Download is larger than expected");
        part_.close();
        part_.remove();
        reply_->abort();
        return;
    }
    if (part_.write(data) != data.size()) {
        failure_ = QStringLiteral("Cannot write the download: %1").arg(part_.errorString());
        reply_->abort();
        return;
    }
    emit progress(part_.size(), total_);
}

void Downloader::replyFinished() {
    const int status = reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (failure_.isEmpty() && (reply_->bytesAvailable() > 0 || status == 416)) {
        readData();
    }
    if (failure_.isEmpty() && !alreadyComplete_ && reply_->error() != QNetworkReply::NoError) {
        failure_ = QStringLiteral("Download failed: %1").arg(reply_->errorString());
    }
    reply_->deleteLater();
    reply_ = nullptr;

    const bool flushed = !part_.isOpen() || part_.flush();
    part_.close();
    if (failure_.isEmpty() && !flushed) {
        failure_ = QStringLiteral("Cannot write the download: %1").arg(part_.errorString());
    }
    if (!failure_.isEmpty()) {
        emit finished(false, failure_);
        return;
    }
    verify();
}

void Downloader::verify() {
    if (spec_.size > 0 && QFileInfo(part_.fileName()).size() != spec_.size) {
        emit finished(false, QStringLiteral("Download is incomplete; try again to resume"));
        return;
    }
    hashThen(part_.fileName(), &Downloader::partHashed);
}

// Model files are several gigabytes, so hashing must not block the event loop.
void Downloader::hashThen(const QString& path, void (Downloader::*next)(const QString&)) {
    emit verifying();
    auto result = std::make_shared<QString>();
    hasher_ = QThread::create([path, result] { *result = fileSha256(path); });
    connect(hasher_, &QThread::finished, this, [this, result, next] {
        hasher_->wait();
        hasher_->deleteLater();
        hasher_ = nullptr;
        if (cancelled_) {
            emit finished(false, QStringLiteral("Cancelled"));
            return;
        }
        (this->*next)(*result);
    });
    hasher_->start();
}

void Downloader::partHashed(const QString& hash) {
    if (hash != spec_.sha256) {
        part_.remove();
        emit finished(false, QStringLiteral("Checksum mismatch: the damaged download was deleted"));
        return;
    }
    if (!part_.rename(spec_.destination)) {
        emit finished(false, QStringLiteral("Cannot save %1").arg(spec_.destination));
        return;
    }
    part_.setFileName(spec_.destination + QStringLiteral(".part"));
    emit finished(true, {});
}

}  // namespace forgestudio
