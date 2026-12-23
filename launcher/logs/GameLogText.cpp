// SPDX-License-Identifier: GPL-3.0-only
#include "GameLogText.h"

QString gameLogText(QByteArrayView bytes)
{
    if (bytes.isValidUtf8())
        return QString::fromUtf8(bytes);
    // Line by line: a piece of a log can begin or end inside a letter, and that says nothing about the rest.
    QString text;
    text.reserve(bytes.size());
    while (!bytes.isEmpty()) {
        const qsizetype end = bytes.indexOf('\n');
        const QByteArrayView line = end < 0 ? bytes : bytes.first(end + 1);
        text += line.isValidUtf8() ? QString::fromUtf8(line) : QString::fromLocal8Bit(line);
        bytes = bytes.sliced(line.size());
    }
    return text;
}
