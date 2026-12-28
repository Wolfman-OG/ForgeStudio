#pragma once

#include <QString>
#include <QStringList>

namespace forgestudio {

struct Listing {
    QStringList lines;
    bool truncated = false;
};

// File operations confined to one folder. On Linux every path goes through
// openat2(RESOLVE_BENEATH), so the kernel refuses "..", absolute links and symlinks that lead
// outside, including dangling ones. macOS and Windows resolve the path and check the result,
// which is just as strict unless another program changes links at the same moment. Paths are relative to the folder; absolute paths are accepted only if they are inside it.
// Each method returns false and sets `error` on failure.
class Workspace {
public:
    static constexpr qint64 kMaxFileBytes = 1024 * 1024;
    static constexpr int kMaxEntries = 500;
    static constexpr int kMaxMatches = 100;

    explicit Workspace(const QString& root);
    ~Workspace();
    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;

    bool isOpen() const { return rootFd_ >= 0; }
    QString root() const { return root_; }

    bool read(const QString& path, QString* content, QString* error) const;
    bool write(const QString& path, const QString& content, QString* error);
    // Checks that write() would be allowed and returns the current content. Changes nothing.
    bool current(const QString& path, QString* content, bool* exists, QString* error) const;
    // For programs that are given a file name: it must be inside the folder, and if it does not
    // exist yet its parent must, and nothing (such as a dangling link) may be in its place.
    bool checkPath(const QString& path, bool mustExist, QString* absolute, QString* error) const;
    // Replaces `oldText`, which must occur exactly once.
    bool patch(const QString& path, const QString& oldText, const QString& newText, QString* error);
    // Folders end in "/", symbolic links in "@".
    bool list(const QString& path, Listing* result, QString* error) const;
    // Case-sensitive text search, as "file:line: text". Skips links, binary and large files.
    bool search(const QString& query, const QString& path, Listing* result, QString* error) const;

private:
    bool relative(const QString& path, QStringList* parts, QString* error) const;
#ifdef Q_OS_WIN
    // The real path of `parts`, which need not exist, if it stays inside the folder.
    bool resolve(const QStringList& parts, QString* full, bool* exists, QString* why) const;
#else
    int openBeneath(const QStringList& parts, int flags) const;
    int openParent(const QStringList& parts, bool create) const;
#endif

    QString root_;
    int rootFd_ = -1;
};

}  // namespace forgestudio
