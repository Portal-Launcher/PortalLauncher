// SPDX-License-Identifier: GPL-3.0-only
#include "RegionEdit.h"

#include <QFile>
#include <QFileInfo>
#include <QtEndian>

#include "store/StoreFiles.h"
#include "worldspace/Nbt.h"
#include "worldspace/PackTighter.h"
#include "worldspace/Region.h"

namespace ModKeep {

using namespace WorldSpace;

namespace {

// Minecraft only looks at names that end in .mca.
const QString BESIDE = QStringLiteral(".portal-keep");

QByteArray stored(const QByteArray& chunk)
{
    // qCompress puts the length in front of a plain zlib stream.
    const QByteArray packed = qCompress(chunk).mid(4);
    QByteArray out(5, '\0');
    qToBigEndian<quint32>(static_cast<quint32>(packed.size() + 1), out.data());
    out[4] = 2;
    return out + packed;
}

}  // namespace

bool putChunks(const QString& region, const QHash<int, QByteArray>& chunks)
{
    const QFileInfo before(region);
    if (before.isSymLink())
        return false;
    QByteArray old(2 * SECTOR, '\0');
    if (before.size() > 0) {
        QFile file(region);
        if (!file.open(QIODevice::ReadOnly))
            return false;
        old = file.readAll();
        if (old.size() != before.size())
            return false;
    }
    const auto head = RegionHead::from(old, old.size());
    if (!head)
        return false;
    QByteArray made = old.first(2 * SECTOR);
    made.reserve(old.size() + 64 * SECTOR);
    for (int i = 0; i < CHUNKS; i++) {
        const RegionHead::Slot& slot = head->table[static_cast<size_t>(i)];
        QByteArray bytes;
        if (const auto other = chunks.constFind(i); other != chunks.cend())
            bytes = stored(*other);
        else if (slot.there())
            bytes = storedChunk(old, slot).toByteArray();
        else if (qFromBigEndian<quint32>(old.constData() + i * 4) == 0)
            continue;
        const qint64 first = made.size() / SECTOR;
        const qint64 sectors = (bytes.size() + SECTOR - 1) / SECTOR;
        // Nothing there though the list says so, or more than a region file can hold.
        if (bytes.isEmpty() || sectors > 255)
            return false;
        qToBigEndian<quint32>(static_cast<quint32>((first << 8) | sectors), made.data() + i * 4);
        made.append(bytes);
        made.resize((first + sectors) * SECTOR, '\0');
    }

    const QString beside = region + BESIDE;
    QFile::remove(beside);
    {
        QFile file(beside);
        if (!file.open(QIODevice::WriteOnly) || file.write(made) != made.size() || !toDisk(file)) {
            file.close();
            QFile::remove(beside);
            return false;
        }
    }
    const auto right = [&] {
        QFile file(beside);
        if (!file.open(QIODevice::ReadOnly))
            return false;
        const QByteArray there = file.readAll();
        const auto now = RegionHead::from(there, there.size());
        if (!now)
            return false;
        for (int i = 0; i < CHUNKS; i++) {
            const auto at = static_cast<size_t>(i);
            if (const auto other = chunks.constFind(i); other != chunks.cend()) {
                const Unpacked chunk = unpackChunk(storedChunk(there, now->table[at]));
                if (chunk.state != Unpacked::State::Fine || chunk.bytes != *other)
                    return false;
            } else if (head->table[at].there() && storedChunk(there, now->table[at]) != storedChunk(old, head->table[at])) {
                return false;
            }
        }
        return true;
    };
    QFileInfo now(region);
    if (!right() || now.size() != before.size() || (before.exists() && now.lastModified() != before.lastModified()) || !StoreFiles::replace(beside, region)) {
        QFile::remove(beside);
        return false;
    }
    return true;
}

}  // namespace ModKeep
