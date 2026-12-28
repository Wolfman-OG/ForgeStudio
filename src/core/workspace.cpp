#include "core/workspace.hpp"

#include <QDir>
#include <QRegularExpression>
#include <QStringDecoder>

#include "core/workspace_detail.hpp"

namespace forgestudio {
namespace detail {

QString outsideReason() { return QStringLiteral("path leads outside the workspace"); }

bool fail(QString* error, const QString& path, const QString& why) {
    *error = QStringLiteral("%1: %2").arg(path, why);
    return false;
}

bool decodeText(const QByteArray& data, QString* content, QString* why) {
    // Keep a byte-order mark, so patching a file does not remove it.
    QStringDecoder decoder(QStringDecoder::Utf8,
                           QStringDecoder::Flag::Stateless | QStringDecoder::Flag::ConvertInitialBom);
    const QString text = decoder.decode(data);
    if (data.contains('\0') || decoder.hasError()) {
        *why = QStringLiteral("not a UTF-8 text file");
        return false;
    }
    *content = text;
    return true;
}

}  // namespace detail

using detail::fail;

bool Workspace::relative(const QString& path, QStringList* parts, QString* error) const {
    if (!isOpen()) {
        return fail(error, path, QStringLiteral("no workspace is open"));
    }
    if (path.contains(QChar(0))) {
        return fail(error, path, QStringLiteral("invalid path"));
    }
#ifdef Q_OS_WIN
    const QString given = QDir::fromNativeSeparators(path);
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    const QString given = path;
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    QString inside = given;
    if (QDir::isAbsolutePath(given)) {
        const QString prefix = root_.endsWith('/') ? root_ : root_ + '/';
        if (given.compare(root_, sensitivity) == 0) {
            inside.clear();
        } else if (given.startsWith(prefix, sensitivity)) {
            inside = given.mid(prefix.size());
        } else {
            return fail(error, path, detail::outsideReason());
        }
    }
    parts->clear();
    for (const QString& part : inside.split('/', Qt::SkipEmptyParts)) {
        if (part == QStringLiteral("..")) {
            return fail(error, path, QStringLiteral("\"..\" is not allowed"));
        }
#ifdef Q_OS_WIN
        // Names Windows treats specially: streams ("a:b"), devices, and trailing dots or
        // spaces, which it silently drops.
        static const QRegularExpression device(
            QStringLiteral("^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])(\\..*)?$"),
            QRegularExpression::CaseInsensitiveOption);
        if (part != QStringLiteral(".") &&
            (part.contains(u':') || part.endsWith(u'.') || part.endsWith(u' ') ||
             device.match(part).hasMatch())) {
            return fail(error, path, QStringLiteral("that file name is not allowed on Windows"));
        }
#endif
        if (part != QStringLiteral(".")) {
            parts->append(part);
        }
    }
    return true;
}

bool Workspace::patch(const QString& path, const QString& oldText, const QString& newText,
                      QString* error) {
    if (oldText.isEmpty()) {
        return fail(error, path, QStringLiteral("the text to replace is empty"));
    }
    QString content;
    if (!read(path, &content, error)) {
        return false;
    }
    const auto first = content.indexOf(oldText);
    if (first < 0) {
        return fail(error, path, QStringLiteral("the text to replace was not found"));
    }
    if (content.indexOf(oldText, first + 1) >= 0) {
        return fail(error, path,
                    QStringLiteral("the text to replace occurs more than once; include more of it"));
    }
    content.replace(first, oldText.size(), newText);
    return write(path, content, error);
}

}  // namespace forgestudio
