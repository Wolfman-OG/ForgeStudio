#include "core/workspace.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QStringDecoder>

#include <algorithm>
#include <cerrno>

#include <dirent.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace forgestudio {
namespace {

constexpr int kMaxDepth = 32;
constexpr int kMaxFilesSearched = 5000;
constexpr int kMaxLineLength = 200;

class Fd {
public:
    explicit Fd(int fd) : fd_(fd) {}
    ~Fd() {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    int get() const { return fd_; }
    int release() {
        const int fd = fd_;
        fd_ = -1;
        return fd;
    }

private:
    int fd_;
};

QString reason(int code) {
    if (code == EXDEV) {
        return QStringLiteral("path leads outside the workspace");
    }
    return qt_error_string(code);
}

bool fail(QString* error, const QString& path, const QString& why) {
    *error = QStringLiteral("%1: %2").arg(path, why);
    return false;
}

// Reads a regular UTF-8 text file from an open descriptor.
bool readText(int fd, QString* content, QString* why) {
    struct stat info{};
    if (::fstat(fd, &info) != 0) {
        *why = reason(errno);
        return false;
    }
    if (!S_ISREG(info.st_mode)) {
        *why = QStringLiteral("not a regular file");
        return false;
    }
    if (info.st_size > Workspace::kMaxFileBytes) {
        *why = QStringLiteral("file is larger than 1 MiB");
        return false;
    }
    QByteArray data;
    char buffer[65536];
    for (;;) {
        const ssize_t count = ::read(fd, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count < 0) {
            *why = reason(errno);
            return false;
        }
        if (count == 0) {
            break;
        }
        data.append(buffer, count);
        if (data.size() > Workspace::kMaxFileBytes) {
            *why = QStringLiteral("file is larger than 1 MiB");
            return false;
        }
    }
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

// Entry names of a directory, sorted. Takes ownership of `fd`.
QList<QByteArray> entries(int fd) {
    QList<QByteArray> names;
    DIR* dir = ::fdopendir(fd);
    if (dir == nullptr) {
        ::close(fd);
        return names;
    }
    while (const dirent* entry = ::readdir(dir)) {
        const QByteArray name(entry->d_name);
        if (name != "." && name != "..") {
            names.append(name);
        }
    }
    ::closedir(dir);
    std::sort(names.begin(), names.end());
    return names;
}

struct Search {
    QString query;
    Listing* result;
    int files = 0;

    // Never follows links, so it cannot leave the folder it started in.
    void walk(int dirFd, const QString& prefix, int depth) {
        for (const QByteArray& name : entries(::dup(dirFd))) {
            if (result->truncated) {
                return;
            }
            struct stat info{};
            if (::fstatat(dirFd, name.constData(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
                continue;
            }
            const QString path = prefix + QFile::decodeName(name);
            if (S_ISDIR(info.st_mode)) {
                if (name == ".git") {
                    continue;
                }
                if (depth >= kMaxDepth) {
                    result->truncated = true;
                    return;
                }
                const Fd child(::openat(dirFd, name.constData(),
                                        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
                if (child.get() >= 0) {
                    walk(child.get(), path + '/', depth + 1);
                }
            } else if (S_ISREG(info.st_mode)) {
                if (++files > kMaxFilesSearched) {
                    result->truncated = true;
                    return;
                }
                match(dirFd, name, path);
            }
        }
    }

    void match(int dirFd, const QByteArray& name, const QString& path) {
        const Fd file(::openat(dirFd, name.constData(),
                               O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
        QString content;
        QString ignored;
        if (file.get() < 0 || !readText(file.get(), &content, &ignored)) {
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
                                 .arg(lines[i].trimmed().left(kMaxLineLength));
        }
    }
};

}  // namespace

Workspace::Workspace(const QString& root) : root_(QFileInfo(root).canonicalFilePath()) {
    if (!root.isEmpty() && !root_.isEmpty()) {
        rootFd_ = ::open(QFile::encodeName(root_).constData(),
                         O_PATH | O_DIRECTORY | O_CLOEXEC);
    }
}

Workspace::~Workspace() {
    if (rootFd_ >= 0) {
        ::close(rootFd_);
    }
}

bool Workspace::relative(const QString& path, QStringList* parts, QString* error) const {
    if (!isOpen()) {
        return fail(error, path, QStringLiteral("no workspace is open"));
    }
    if (path.contains(QChar(0))) {
        return fail(error, path, QStringLiteral("invalid path"));
    }
    QString inside = path;
    if (QDir::isAbsolutePath(path)) {
        const QString prefix = root_.endsWith('/') ? root_ : root_ + '/';
        if (path == root_) {
            inside.clear();
        } else if (path.startsWith(prefix)) {
            inside = path.mid(prefix.size());
        } else {
            return fail(error, path, reason(EXDEV));
        }
    }
    parts->clear();
    for (const QString& part : inside.split('/', Qt::SkipEmptyParts)) {
        if (part == QStringLiteral("..")) {
            return fail(error, path, QStringLiteral("\"..\" is not allowed"));
        }
        if (part != QStringLiteral(".")) {
            parts->append(part);
        }
    }
    return true;
}

int Workspace::openBeneath(const QStringList& parts, int flags) const {
    const QByteArray path =
        parts.isEmpty() ? QByteArray(".") : QFile::encodeName(parts.join('/'));
    open_how how{};
    how.flags = static_cast<unsigned long long>(flags) | O_CLOEXEC;
    how.resolve = RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS;
    for (int attempt = 0;; ++attempt) {
        const long fd = ::syscall(SYS_openat2, rootFd_, path.constData(), &how, sizeof(how));
        // EAGAIN means something was renamed during the lookup.
        if (fd >= 0 || errno != EAGAIN || attempt >= 8) {
            return static_cast<int>(fd);
        }
    }
}

// Descriptor of the folder holding the last part, creating missing folders if asked.
int Workspace::openParent(const QStringList& parts, bool create) const {
    const QStringList folders = parts.mid(0, parts.size() - 1);
    for (int depth = 1; create && depth <= folders.size(); ++depth) {
        const Fd found(openBeneath(folders.mid(0, depth), O_PATH | O_DIRECTORY));
        if (found.get() >= 0) {
            continue;
        }
        if (errno != ENOENT) {
            return -1;
        }
        const Fd above(openBeneath(folders.mid(0, depth - 1), O_PATH | O_DIRECTORY));
        if (above.get() < 0 ||
            (::mkdirat(above.get(), QFile::encodeName(folders[depth - 1]).constData(), 0777) != 0 &&
             errno != EEXIST)) {
            return -1;
        }
    }
    return openBeneath(folders, O_PATH | O_DIRECTORY);
}

bool Workspace::read(const QString& path, QString* content, QString* error) const {
    QStringList parts;
    if (!relative(path, &parts, error)) {
        return false;
    }
    // O_NONBLOCK: opening a named pipe must not hang.
    const Fd file(openBeneath(parts, O_RDONLY | O_NONBLOCK));
    if (file.get() < 0) {
        return fail(error, path, reason(errno));
    }
    QString why;
    return readText(file.get(), content, &why) || fail(error, path, why);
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
    const Fd parent(openParent(parts, false));
    if (parent.get() < 0) {
        return errno == ENOENT || fail(error, path, reason(errno));  // folder not there yet
    }
    struct stat info{};
    if (::fstatat(parent.get(), QFile::encodeName(parts.last()).constData(), &info,
                  AT_SYMLINK_NOFOLLOW) != 0) {
        return errno == ENOENT || fail(error, path, reason(errno));
    }
    if (!S_ISREG(info.st_mode)) {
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
    const Fd parent(openParent(parts, true));
    if (parent.get() < 0) {
        return fail(error, path, reason(errno));
    }
    const QByteArray name = QFile::encodeName(parts.last());
    struct stat existing{};
    const bool exists =
        ::fstatat(parent.get(), name.constData(), &existing, AT_SYMLINK_NOFOLLOW) == 0;
    if (exists && !S_ISREG(existing.st_mode)) {
        return fail(error, path,
                    S_ISLNK(existing.st_mode)
                        ? QStringLiteral("is a symbolic link; write to its target instead")
                        : QStringLiteral("not a regular file"));
    }

    // Write a temporary file, then rename it over the target, so a failure changes nothing.
    const QByteArray temporary =
        ".forgestudio-" + QByteArray::number(QRandomGenerator::system()->generate64(), 16);
    Fd file(::openat(parent.get(), temporary.constData(),
                     O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666));
    if (file.get() < 0) {
        return fail(error, path, reason(errno));
    }
    bool ok = !exists || ::fchmod(file.get(), existing.st_mode & 0777) == 0;
    for (qint64 written = 0; ok && written < data.size();) {
        const ssize_t count =
            ::write(file.get(), data.constData() + written, data.size() - written);
        if (count < 0 && errno != EINTR) {
            ok = false;
        } else if (count > 0) {
            written += count;
        }
    }
    ok = ok && ::fsync(file.get()) == 0;
    ok = ::close(file.release()) == 0 && ok;
    ok = ok && ::renameat(parent.get(), temporary.constData(), parent.get(), name.constData()) == 0;
    if (!ok) {
        const int code = errno;
        ::unlinkat(parent.get(), temporary.constData(), 0);
        return fail(error, path, reason(code));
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
    *absolute = root_ + '/' + parts.join('/');
    const Fd target(openBeneath(parts, O_PATH));
    if (target.get() >= 0) {
        return true;
    }
    if (errno != ENOENT || mustExist) {
        return fail(error, path, reason(errno));
    }
    const Fd parent(openParent(parts, false));
    if (parent.get() < 0) {
        return fail(error, path, reason(errno));
    }
    struct stat info{};
    if (::fstatat(parent.get(), QFile::encodeName(parts.last()).constData(), &info,
                  AT_SYMLINK_NOFOLLOW) == 0) {
        return fail(error, path, QStringLiteral("is a link that leads nowhere"));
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

bool Workspace::list(const QString& path, Listing* result, QString* error) const {
    QStringList parts;
    if (!relative(path, &parts, error)) {
        return false;
    }
    const int fd = openBeneath(parts, O_RDONLY | O_DIRECTORY);
    if (fd < 0) {
        return fail(error, path, reason(errno));
    }
    const Fd keep(::dup(fd));
    *result = {};
    for (const QByteArray& name : entries(fd)) {
        if (result->lines.size() >= kMaxEntries) {
            result->truncated = true;
            break;
        }
        struct stat info{};
        if (::fstatat(keep.get(), name.constData(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
            continue;
        }
        QString line = QFile::decodeName(name);
        if (S_ISDIR(info.st_mode)) {
            line += '/';
        } else if (S_ISLNK(info.st_mode)) {
            line += '@';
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
    const Fd dir(openBeneath(parts, O_RDONLY | O_DIRECTORY));
    if (dir.get() < 0) {
        return fail(error, path, reason(errno));
    }
    *result = {};
    Search{query, result}.walk(dir.get(), parts.isEmpty() ? QString() : parts.join('/') + '/', 0);
    return true;
}

}  // namespace forgestudio
