// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QList>
#include <QString>

#include <functional>
#include <optional>

#include "Result.h"

// A pack's zip, put together from what an instance has of it already and the parts that were fetched. What is in a zip
// is listed at its end, with a checksum for each file, so the list alone says what is new in it. No network in here.
//
// Every file is checked against that list, size and CRC, wherever it came from. Anything odd about a zip is an error,
// and whoever asked then gets the pack as one whole file, which has its published hash.
namespace PackPieces {

// The end record and the longest comment there may be behind it.
constexpr qint64 TAIL = 22 + 65535;

struct End {
    qint64 at = 0;  // where the list starts in the file
    qint64 size = 0;
    int count = 0;
};
// `tail` is the last part of a file that is `whole` long. Nothing for the big kind of zip and for one in volumes.
std::optional<End> findEnd(QByteArrayView tail, qint64 whole);

struct Entry {
    QByteArray name;
    quint16 madeBy = 0;
    quint16 flags = 0;
    quint16 method = 0;
    quint32 stamp = 0;
    quint32 crc = 0;
    quint32 attributes = 0;
    qint64 packed = 0;
    qint64 size = 0;
    qint64 offset = 0;
    qint64 room = 0;  // up to the next one, its own header included

    // Folders, and files with nothing in them: there is nothing to fetch.
    bool empty() const { return size == 0 && crc == 0; }
};
// In the order they lie in the file. Nothing when one of them can't be followed: encrypted, packed in a way Portal
// doesn't unpack, on top of another.
std::optional<QList<Entry>> readList(QByteArrayView list, const End& end);

// Where an installed pack keeps this file, below the game's folder. Empty for what never gets there.
QString placeOf(const Entry& entry);

// A stretch of the pack to ask for, and where it goes in the file the parts are kept in.
struct Span {
    qint64 from = 0;
    qint64 size = 0;
    qint64 to = 0;
};

struct Plan {
    QList<Entry> entries;
    QHash<int, QString> here;  // entry to the file on this PC that has the same content
    QList<Span> spans;
    qint64 fetch = 0;
};

using Stopped = std::function<bool()>;
// Reads the files of the instance that have the right size, so not on the interface's thread.
Plan planFor(const QList<Entry>& entries, const QString& gameFolder, const Stopped& stopped = {});

// Writes the pack to `out`. `parts` is the file the spans were written to.
Result<> assemble(const Plan& plan, const QString& parts, const QString& out, const Stopped& stopped = {});

}  // namespace PackPieces
