#include "core/downloader.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QNetworkRequest>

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

void Downloader::start(const DownloadSpec& spec) {
    if (reply_ != nullptr) {
        return;  // already running
    }
    spec_ = spec;
    failure_.clear();
    checked_ = false;

    if (QFileInfo::exists(spec_.destination)) {
        if (fileSha256(spec_.destination) == spec_.sha256) {
            emit finished(true, {});
            return;
        }
        QFile::remove(spec_.destination);
    }
    QDir().mkpath(QFileInfo(spec_.destination).absolutePath());
    part_.setFileName(spec_.destination + QStringLiteral(".part"));
    offset_ = part_.exists() ? part_.size() : 0;
    if (offset_ == spec_.size && offset_ > 0) {
        verify();
        return;
    }
    if (offset_ > spec_.size) {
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
    if (reply_ != nullptr) {
        failure_ = QStringLiteral("Cancelled");
        reply_->abort();
    }
}

// Decides from the status line whether the body may be appended to the partial file.
bool Downloader::acceptResponse() {
    const int status = reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 200) {
        if (offset_ > 0) {  // the server ignored the range: start over
            part_.resize(0);
            offset_ = 0;
        }
        return true;
    }
    const QByteArray expected = "bytes " + QByteArray::number(offset_) + "-";
    return status == 206 && reply_->rawHeader("Content-Range").startsWith(expected);
}

void Downloader::readData() {
    if (!failure_.isEmpty()) {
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
    if (part_.size() + data.size() > spec_.size) {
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
    emit progress(part_.size(), spec_.size);
}

void Downloader::replyFinished() {
    if (failure_.isEmpty() && reply_->bytesAvailable() > 0) {
        readData();
    }
    if (failure_.isEmpty() && reply_->error() != QNetworkReply::NoError) {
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
    if (QFileInfo(part_.fileName()).size() != spec_.size) {
        emit finished(false, QStringLiteral("Download is incomplete; try again to resume"));
        return;
    }
    if (fileSha256(part_.fileName()) != spec_.sha256) {
        part_.remove();
        emit finished(false, QStringLiteral("Checksum mismatch: the damaged download was deleted"));
        return;
    }
    if (!part_.rename(spec_.destination)) {
        emit finished(false, QStringLiteral("Cannot save %1").arg(spec_.destination));
        return;
    }
    emit finished(true, {});
}

}  // namespace forgestudio
