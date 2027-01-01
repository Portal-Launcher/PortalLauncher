// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>

// What went wrong between two mods in the last game without ending it: a machine that stops, a screen that stays empty.
// The log says it in a line nobody reads; the files say which two mods it is between, and whether it is still so.
namespace LinkCheck {

struct PlayedGap {
    QString fromFile;
    QString from;
    QString to;
};

struct PlayedGaps {
    QString mark;  // of the log and the mods this was read from
    QList<PlayedGap> list;
};

// Reads files: on a worker. `modsMark` changes with the mods; `known` is given back when nothing has.
PlayedGaps playedGaps(const QString& logPath, const QString& modsFolder, const QString& modsMark, const PlayedGaps& known);

}  // namespace LinkCheck
