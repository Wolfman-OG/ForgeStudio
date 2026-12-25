#pragma once

#include <QList>
#include <QString>

namespace forgestudio {

// Makes control and invisible formatting characters visible, so that nothing in a change or a
// file name can hide from the person approving it. Tabs are kept.
QString visible(const QString& text);

struct DiffLine {
    char kind;  // ' ' unchanged, '-' removed, '+' added
    QString text;
};

QList<DiffLine> lineDiff(const QString& before, const QString& after);

// Every changed line, with long unchanged runs collapsed to `context` lines around changes.
QString diffText(const QString& before, const QString& after, int context = 3);

}  // namespace forgestudio
