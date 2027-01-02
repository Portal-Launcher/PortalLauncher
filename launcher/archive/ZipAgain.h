// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

#include <expected>

// Makes a zip of a folder that was zipped before. Most of a world is the same from one backup to the next, and packing is
// what takes the time: a file that is in the last zip to the byte is taken over from there as it is packed. The rest is
// packed on several cores. What comes out is an ordinary zip that needs no other.
namespace ZipAgain {

struct Item {
    QString path;
    QString name;  // in the zip
    QDateTime changed;
};

struct Made {
    int files = 0;
    int taken = 0;  // from the last zip
    qint64 bytes = 0;
    qint64 takenBytes = 0;
};

// `last` can be empty, gone or broken: then everything is packed. Every file is read in any case, and compared with what
// the last zip unpacks to, so neither a wrong date nor damage in that zip is passed on.
// The error is the name of the file that could not be read, or nothing when it was the new zip that could not be written.
// `out` is left there half written then.
std::expected<Made, QString> make(const QList<Item>& items, const QString& out, const QString& last = {});

}  // namespace ZipAgain
