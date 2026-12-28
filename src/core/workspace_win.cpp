#include "core/workspace.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <filesystem>

#include "core/workspace_detail.hpp"

namespace forgestudio {
namespace fs = std::filesystem;
using detail::fail;

namespace {

fs::path native(const QString& path) { return fs::path(path.toStdWString()); }
QString text(const fs::path& path) {
    return QDir::fromNativeSeparators(QString::fromStdWString(path.wstring()));
}

// A symbolic link or a junction: anything that stands for some other place.
bool isLink(const QString& path) {
    std::error_code code;
    const auto type = fs::symlink_status(native(path), code).type();
    return type == fs::file_type::symlink || type == fs::file_type::junction;
}

// Follows every link and junction. Empty if the path does not exist.
QString realPath(const QString& path) {
    std::error_code code;
    const fs::path real = fs::canonical(native(path), code);
    return code ? QString() : text(real);
}

bool within(const QString& path, const QString& root) {
    const QString prefix = root.endsWith('/') ? root : root + '/';
    return path.compare(root, Qt::CaseInsensitive) == 0 ||
           path.startsWith(prefix, Qt::CaseInsensitive);
}

bool readFile(const QString& full, QString* content, QString* why) {
    if (!QFileInfo(full).isFile()) {
        *why = QStringLiteral("not a regular file");
        return false;
    }
    QFile file(full);
    if (!file.open(QIODevice::ReadOnly)) {
        *why = file.errorString();
        return false;
    }
    const QByteArray data = file.read(Workspace::kMaxFileBytes + 1);
    if (data.size() > Workspace::kMaxFileBytes) {
        *why = QStringLiteral("file is larger than 1 MiB");
        return false;
    }
    return detail::decodeText(data, content, why);
}

QFileInfoList entries(const QString& folder) {
    return QDir(folder).entryInfoList(
        QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
}

struct Search {
    QString query;
    Listing* result;
    int files = 0;

    // Never follows links, so it cannot leave the folder it started in.
    void walk(const QString& folder, const QString& prefix, int depth) {
        for (const QFileInfo& entry : entries(folder)) {
            if (result->truncated) {
                return;
            }
            const QString full = folder + '/' + entry.fileName();
            const QString path = prefix + entry.fileName();
            if (isLink(full)) {
                continue;
            }
            if (entry.isDir()) {
                if (entry.fileName().compare(QStringLiteral(".git"), Qt::CaseInsensitive) == 0) {
                    continue;
                }
                if (depth >= detail::kMaxDepth) {
                    result->truncated = true;
                    return;
                }
                walk(full, path + '/', depth + 1);
            } else if (entry.isFile()) {
                if (++files > detail::kMaxFilesSearched) {
                    result->truncated = true;
                    return;
                }
                match(full, path);
            }
        }
    }

    void match(const QString& full, const QString& path) {
        QString content;
        QString ignored;
        if (!readFile(full, &content, &ignored)) {
            return;
        }
        const QStringList lines = content.split('\n');
        for (int i = 0; i < lines.size(); ++i) {
            if (!lines[i].contains(query)) {
                continue;
            }
            if (result->lines.size() >= Workspace::kMaxMatches) {
                result->truncated = true;
                return;
            }
            result->lines << QStringLiteral("%1:%2: %3")
                                 .arg(path)
                                 .arg(i + 1)
                                 .arg(lines[i].trimmed().left(detail::kMaxLineLength));
        }
    }
};

}  // namespace

Workspace::Workspace(const QString& root) {
    if (!root.isEmpty() && QFileInfo(root).isDir()) {
        root_ = realPath(QDir(root).absolutePath());
        rootFd_ = root_.isEmpty() ? -1 : 0;  // no descriptor here, only "open"
    }
}

Workspace::~Workspace() = default;

bool Workspace::resolve(const QStringList& parts, QString* full, bool* exists,
                        QString* why) const {
    *full = root_;
    *exists = true;
    for (const QString& part : parts) {
        const QString next = (full->endsWith('/') ? *full : *full + '/') + part;
        if (!*exists) {
            *full = next;
            continue;
        }
        std::error_code code;
        if (fs::symlink_status(native(next), code).type() == fs::file_type::not_found) {
            *exists = false;
            *full = next;
            continue;
        }
        *full = realPath(next);
        if (full->isEmpty()) {
            *why = QStringLiteral("is a link that leads nowhere");
            return false;
        }
        if (!within(*full, root_)) {
            *why = detail::outsideReason();
            return false;
        }
    }
    return true;
}

bool Workspace::read(const QString& path, QString* content, QString* error) const {
    QStringList parts;
    if (!relative(path, &parts, error)) {
        return false;
    }
    QString full;
    bool exists = false;
    QString why;
    if (!resolve(parts, &full, &exists, &why)) {
        return fail(error, path, why);
    }
    if (!exists) {
        return fail(error, path, QStringLiteral("no such file"));
    }
    return readFile(full, content, &why) || fail(error, path, why);
}

bool Workspace::current(const QString& path, QString* content, bool* exists,
                        QString* error) const {
    content->clear();
    *exists = false;
    QStringList parts;
    if (!relative(path, &parts, error)) {
        return false;
    }
    if (parts.isEmpty()) {
        return fail(error, path, QStringLiteral("not a file name"));
    }
    QString parent;
    bool found = false;
    QString why;
    if (!resolve(parts.mid(0, parts.size() - 1), &parent, &found, &why)) {
        return fail(error, path, why);
    }
    const QString target = parent + '/' + parts.last();
    std::error_code code;
    if (!found || fs::symlink_status(native(target), code).type() == fs::file_type::not_found) {
        return true;
    }
    if (isLink(target) || !QFileInfo(target).isFile()) {
        return fail(error, path, QStringLiteral("not a regular file"));
    }
    *exists = true;
    return read(path, content, error);
}

bool Workspace::write(const QString& path, const QString& content, QString* error) {
    QStringList parts;
    if (!relative(path, &parts, error)) {
        return false;
    }
    if (parts.isEmpty()) {
        return fail(error, path, QStringLiteral("not a file name"));
    }
    const QByteArray data = content.toUtf8();
    if (data.size() > kMaxFileBytes) {
        return fail(error, path, QStringLiteral("content is larger than 1 MiB"));
    }
    if (data.contains('\0')) {
        return fail(error, path, QStringLiteral("content is not text"));
    }
    QString parent;
    bool found = false;
    QString why;
    if (!resolve(parts.mid(0, parts.size() - 1), &parent, &found, &why)) {
        return fail(error, path, why);
    }
    if (!found && !QDir().mkpath(parent)) {
        return fail(error, path, QStringLiteral("cannot create the folder"));
    }
    const QString target = parent + '/' + parts.last();
    if (isLink(target)) {
        return fail(error, path, QStringLiteral("is a symbolic link; write to its target instead"));
    }
    if (QFileInfo::exists(target) && !QFileInfo(target).isFile()) {
        return fail(error, path, QStringLiteral("not a regular file"));
    }
    // Written to a temporary file and renamed over the target, so a failure changes nothing.
    QSaveFile file(target);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        return fail(error, path, file.errorString());
    }
    return true;
}

bool Workspace::checkPath(const QString& path, bool mustExist, QString* absolute,
                          QString* error) const {
    QStringList parts;
    if (!relative(path, &parts, error)) {
        return false;
    }
    if (parts.isEmpty()) {
        return fail(error, path, QStringLiteral("not a file"));
    }
    *absolute = QDir::toNativeSeparators(root_ + '/' + parts.join('/'));
    QString full;
    bool exists = false;
    QString why;
    if (!resolve(parts, &full, &exists, &why)) {
        return fail(error, path, why);
    }
    if (!exists && (mustExist || !QFileInfo(QFileInfo(full).path()).isDir())) {
        return fail(error, path, QStringLiteral("no such file or folder"));
    }
    return true;
}

bool Workspace::list(const QString& path, Listing* result, QString* error) const {
    QStringList parts;
    if (!relative(path, &parts, error)) {
        return false;
    }
    QString full;
    bool exists = false;
    QString why;
    if (!resolve(parts, &full, &exists, &why)) {
        return fail(error, path, why);
    }
    if (!exists || !QFileInfo(full).isDir()) {
        return fail(error, path, QStringLiteral("not a folder"));
    }
    *result = {};
    for (const QFileInfo& entry : entries(full)) {
        if (result->lines.size() >= kMaxEntries) {
            result->truncated = true;
            break;
        }
        QString line = entry.fileName();
        if (isLink(full + '/' + line)) {
            line += '@';
        } else if (entry.isDir()) {
            line += '/';
        }
        result->lines << line;
    }
    return true;
}

bool Workspace::search(const QString& query, const QString& path, Listing* result,
                       QString* error) const {
    if (query.isEmpty()) {
        return fail(error, path, QStringLiteral("the search text is empty"));
    }
    QStringList parts;
    if (!relative(path, &parts, error)) {
        return false;
    }
    QString full;
    bool exists = false;
    QString why;
    if (!resolve(parts, &full, &exists, &why)) {
        return fail(error, path, why);
    }
    if (!exists || !QFileInfo(full).isDir()) {
        return fail(error, path, QStringLiteral("not a folder"));
    }
    *result = {};
    Search{query, result}.walk(full, parts.isEmpty() ? QString() : parts.join('/') + '/', 0);
    return true;
}

}  // namespace forgestudio
