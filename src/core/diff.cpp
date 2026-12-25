#include "core/diff.hpp"

#include <QStringList>

#include <algorithm>
#include <vector>

namespace forgestudio {
namespace {

constexpr qint64 kMaxCells = 4'000'000;  // beyond this, show the block as replaced

}  // namespace

QString visible(const QString& text) {
    QString out;
    out.reserve(text.size());
    for (const auto code : text.toUcs4()) {
        const auto category = QChar::category(code);
        if (code != '\t' &&
            (category == QChar::Other_Control || category == QChar::Other_Format ||
             category == QChar::Separator_Line || category == QChar::Separator_Paragraph)) {
            out += QStringLiteral("<U+%1>")
                       .arg(static_cast<uint>(code), 4, 16, QLatin1Char('0'))
                       .toUpper();
        } else {
            const char32_t one = code;
            out += QString::fromUcs4(&one, 1);
        }
    }
    return out;
}

QList<DiffLine> lineDiff(const QString& before, const QString& after) {
    const QStringList a = before.isEmpty() ? QStringList() : before.split('\n');
    const QStringList b = after.isEmpty() ? QStringList() : after.split('\n');
    int head = 0;
    while (head < a.size() && head < b.size() && a[head] == b[head]) {
        ++head;
    }
    int tail = 0;
    while (tail < a.size() - head && tail < b.size() - head &&
           a[a.size() - 1 - tail] == b[b.size() - 1 - tail]) {
        ++tail;
    }
    const int n = a.size() - head - tail;
    const int m = b.size() - head - tail;

    QList<DiffLine> out;
    for (int i = 0; i < head; ++i) {
        out.append({' ', a[i]});
    }
    int i = 0;
    int j = 0;
    if (static_cast<qint64>(n) * m <= kMaxCells) {
        // common[i][j] is the longest common subsequence of a[i..] and b[j..].
        std::vector<int> common(static_cast<size_t>(n + 1) * (m + 1), 0);
        const auto at = [&](int x, int y) -> int& {
            return common[static_cast<size_t>(x) * (m + 1) + y];
        };
        for (int x = n - 1; x >= 0; --x) {
            for (int y = m - 1; y >= 0; --y) {
                at(x, y) = a[head + x] == b[head + y] ? at(x + 1, y + 1) + 1
                                                      : std::max(at(x + 1, y), at(x, y + 1));
            }
        }
        while (i < n && j < m) {
            if (a[head + i] == b[head + j]) {
                out.append({' ', a[head + i]});
                ++i;
                ++j;
            } else if (at(i + 1, j) >= at(i, j + 1)) {
                out.append({'-', a[head + i++]});
            } else {
                out.append({'+', b[head + j++]});
            }
        }
    }
    while (i < n) {
        out.append({'-', a[head + i++]});
    }
    while (j < m) {
        out.append({'+', b[head + j++]});
    }
    for (int k = a.size() - tail; k < a.size(); ++k) {
        out.append({' ', a[k]});
    }
    return out;
}

QString diffText(const QString& before, const QString& after, int context) {
    const QList<DiffLine> lines = lineDiff(before, after);
    std::vector<bool> keep(lines.size(), false);
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i].kind != ' ') {
            const int last = std::min<int>(lines.size() - 1, i + context);
            for (int k = std::max(0, i - context); k <= last; ++k) {
                keep[k] = true;
            }
        }
    }
    QStringList out;
    int skipped = 0;
    const auto flush = [&] {
        if (skipped > 0) {
            out << QStringLiteral("@@ %1 unchanged lines @@").arg(skipped);
            skipped = 0;
        }
    };
    for (int i = 0; i < lines.size(); ++i) {
        if (keep[i]) {
            flush();
            out << QString(QLatin1Char(lines[i].kind)) + QLatin1Char(' ') + visible(lines[i].text);
        } else {
            ++skipped;
        }
    }
    flush();
    if (before.endsWith('\n') != after.endsWith('\n') && !before.isEmpty()) {
        out << (after.endsWith('\n') ? QStringLiteral("@@ adds a newline at the end @@")
                                     : QStringLiteral("@@ removes the newline at the end @@"));
    }
    return out.join('\n');
}

}  // namespace forgestudio
