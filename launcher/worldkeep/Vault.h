// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <optional>

#include "WorldSave.h"

// A save as it lies somewhere that is nobody's PC: in packs of sealed pieces, and a cover that says which piece is
// where. Whoever finds a pack or a cover has noise. What opens a cover is the key of the world, which only the
// launchers of people who may carry it on have; what opens a pack is in the cover.
//
// Nothing here connects to anything. What reads or seals more than a few pieces is for a worker thread.
namespace WorldKeep {

inline constexpr qsizetype kKey = 32;
// What sealing adds to anything.
inline constexpr qsizetype kTag = 16;
// Of one pack, before it is sealed. A break costs at most the part that was on its way, so this is only about how much
// has to go up again when a pack is no longer worth keeping.
inline constexpr qint64 kPackBytes = 64LL * 1024 * 1024;

QByteArray freshKey();
// What the service knows of a key: enough to tell two apart.
QByteArray printOf(const QByteArray& key);

// AES-256-GCM. `about` is not in the result and has to be the same when it is opened. A key never sees the same number
// twice: either it seals one thing only, or the number counts what it seals.
QByteArray sealed(const QByteArray& key, quint64 number, QByteArrayView about, QByteArrayView plain);
// Nothing when a single bit is another.
std::optional<QByteArray> opened(const QByteArray& key, quint64 number, QByteArrayView about, QByteArrayView bytes);
// The same for small things under a key that seals many: a fresh nonce goes with it.
QByteArray sealedAlone(const QByteArray& key, QByteArrayView about, QByteArrayView plain);
std::optional<QByteArray> openedAlone(const QByteArray& key, QByteArrayView about, QByteArrayView bytes);

// Pieces one after the other, each sealed by itself, so any of them can be fetched alone. Its key seals this pack and
// nothing else, with the place of a piece as the number: the same pack always gives the same bytes.
struct Pack {
    QString id;        // where it lies; empty until it does
    QString resource;  // what else is needed to read it by link, mostly nothing
    QByteArray key;
    QList<QByteArray> pieces;
    QList<int> sizes;  // as they were before

    qint64 bytes() const;
    // Where a piece begins.
    qint64 offset(qsizetype index) const;
    QJsonObject json() const;
    static std::optional<Pack> read(const QJsonObject& json);
    bool operator==(const Pack& other) const = default;
};

// The pieces of a save that are in none of these packs, in new packs that still have to be put somewhere.
QList<Pack> packUp(const SaveList& list, const QList<Pack>& there);
// How many bytes of these packs the save still needs.
qint64 neededOf(const SaveList& list, const QList<Pack>& packs);
// Those of the packs the save has anything in.
QList<Pack> usedBy(const SaveList& list, const QList<Pack>& packs);

// Gives a pack as it goes up, any stretch of it, straight from the saves on this PC.
class PackReader {
   public:
    PackReader(Pack pack, const QString& world, const QList<Kept>& saves);
    // Empty when a piece can't be read any more, or is not what it was.
    QByteArray read(qint64 from, qint64 length);
    // MD5, which is what the other side says it has.
    QByteArray sum(const Watch& watch = {});

   private:
    QByteArray piece(qsizetype index);
    Pack m_pack;
    QByteArray m_about;
    PieceSource m_source;
    // The one that was cut in the middle.
    qsizetype m_last = -1;
    QByteArray m_lastBytes;
};
std::optional<QByteArray> openPiece(const Pack& pack, const QString& world, qsizetype index, QByteArrayView bytes);

// What makes a save out of packs.
struct Cover {
    QByteArray list;  // as writeList() gives it
    QList<Pack> packs;
};
QByteArray writeCover(const QByteArray& worldKey, const QString& world, const QByteArray& mark, const Cover& cover);
// Whole, of this very save and with every piece of it in a pack, or nothing.
std::optional<Cover> readCover(const QByteArray& worldKey, const QString& world, const QByteArray& mark, QByteArrayView bytes);
inline constexpr qsizetype kLongestCover = 96 * 1024 * 1024;

// Where a cover lies, for the service to keep without being able to read it.
struct Place {
    QString id;
    QString resource;
    bool operator==(const Place& other) const = default;
};
QString writePlace(const QByteArray& worldKey, const QString& world, const QByteArray& mark, const Place& place);
std::optional<Place> readPlace(const QByteArray& worldKey, const QString& world, const QByteArray& mark, const QString& word);
// An ID is put into addresses.
bool isPlaceId(const QString& id);

// What has to be fetched for a save: stretches of packs, the nearest together.
struct Stretch {
    qsizetype pack = 0;
    qint64 from = 0;
    qint64 length = 0;
    QList<qsizetype> pieces;  // of the pack, in order and without a gap
};
QList<Stretch> stretches(const Cover& cover, const QList<QByteArray>& missing, qint64 most);

}  // namespace WorldKeep
