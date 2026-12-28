#pragma once

#include <QByteArray>
#include <QString>

// Shared by the platform versions of Workspace.
namespace forgestudio::detail {

constexpr int kMaxDepth = 32;
constexpr int kMaxFilesSearched = 5000;
constexpr int kMaxLineLength = 200;

QString outsideReason();
bool fail(QString* error, const QString& path, const QString& why);
// False unless `data` is UTF-8 text.
bool decodeText(const QByteArray& data, QString* content, QString* why);

}  // namespace forgestudio::detail
