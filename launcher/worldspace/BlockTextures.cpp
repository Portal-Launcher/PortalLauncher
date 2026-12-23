// SPDX-License-Identifier: GPL-3.0-only
#include "BlockTextures.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSaveFile>

#include <algorithm>

#include "Nbt.h"
#include "archive/ArchiveReader.h"

namespace WorldSpace {

namespace {

constexpr quint32 LEARNED = 1;

struct Seen {
    QRgb colour = 0;
    int rank = 0;
};

// "assets/create/textures/block/brass_casing_top.png": whose block, which one, and how much this is its top.
bool blockOf(const QString& path, QByteArray* name, int* rank)
{
    if (!path.startsWith(QLatin1String("assets/")) || !path.endsWith(QLatin1String(".png")))
        return false;
    const QStringList steps = path.split(QLatin1Char('/'));
    if (steps.size() < 5 || steps.at(2) != QLatin1String("textures") || (steps.at(3) != QLatin1String("block") && steps.at(3) != QLatin1String("blocks")))
        return false;
    QString base = steps.constLast().chopped(4);
    *rank = 2;
    if (base.endsWith(QLatin1String("_top"))) {
        base.chop(4);
        *rank = 3;
    } else {
        static const QStringList OTHER{ QStringLiteral("_side"), QStringLiteral("_bottom"), QStringLiteral("_front"), QStringLiteral("_back"),
                                        QStringLiteral("_end"), QStringLiteral("_overlay"), QStringLiteral("_n"), QStringLiteral("_s"), QStringLiteral("_e") };
        for (const QString& end : OTHER) {
            if (base.endsWith(end)) {
                base.chop(end.size());
                *rank = 1;
                break;
            }
        }
        if (base.endsWith(QLatin1String("_still")) || base.endsWith(QLatin1String("_0"))) {
            base = base.left(base.lastIndexOf(QLatin1Char('_')));
            *rank = 2;
        }
    }
    *name = (steps.at(1) + QLatin1Char(':') + base).toUtf8();
    return true;
}

// The colour a texture has from far away. Nothing for one that is mostly holes: a flower is not a colour of the land.
QRgb colourOf(const QByteArray& png)
{
    const QImage image = QImage::fromData(png, "PNG").convertToFormat(QImage::Format_ARGB32);
    if (image.isNull())
        return 0;
    // An animated one is a strip of square pictures: the first will do.
    const int side = image.width();
    const int rows = std::min(side, image.height());
    qint64 r = 0;
    qint64 g = 0;
    qint64 b = 0;
    int n = 0;
    int all = 0;
    const int step = std::max(1, side / 32);
    for (int y = 0; y < rows; y += step) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < side; x += step) {
            all++;
            if (qAlpha(line[x]) < 128)
                continue;
            r += qRed(line[x]);
            g += qGreen(line[x]);
            b += qBlue(line[x]);
            n++;
        }
    }
    if (n * 3 < all)
        return 0;
    return qRgb(static_cast<int>(r / n), static_cast<int>(g / n), static_cast<int>(b / n));
}

QHash<QByteArray, Seen> read(const QString& jar, const std::atomic_bool* stop)
{
    QHash<QByteArray, Seen> out;
    MMCZip::ArchiveReader reader(jar);
    const auto done = reader.parse([&](MMCZip::ArchiveReader::File* file) -> Result<bool> {
        // False goes on, true ends it.
        QByteArray name;
        int rank = 0;
        if (!file->isFile() || !blockOf(file->filename(), &name, &rank) || out.value(name).rank >= rank) {
            if (auto skipped = file->skip(); !skipped)
                return std::unexpected{ skipped.error() };
            return stop && stop->load(std::memory_order_relaxed);
        }
        const auto bytes = file->readAll();
        if (!bytes)
            return std::unexpected{ bytes.error() };
        if (const QRgb colour = colourOf(*bytes); colour != 0)
            out.insert(name, { colour, rank });
        return stop && stop->load(std::memory_order_relaxed);
    });
    Q_UNUSED(done)
    return out;
}

}  // namespace

Colours coloursFrom(const QStringList& jars, const QString& folder, const std::atomic_bool* stop)
{
    Colours out;
    QHash<QByteArray, int> ranks;
    QDir().mkpath(folder);
    for (const QString& jar : jars) {
        if (stop && stop->load(std::memory_order_relaxed))
            break;
        const QFileInfo info(jar);
        if (!info.isFile())
            continue;
        const qint64 modified = info.lastModified().toMSecsSinceEpoch();
        const QString name = QString::fromLatin1(QCryptographicHash::hash(info.absoluteFilePath().toUtf8(), QCryptographicHash::Sha1).toHex().first(20));
        const QString path = QDir(folder).filePath(name + QStringLiteral(".colours"));

        QHash<QByteArray, Seen> seen;
        bool known = false;
        if (QFile kept(path); kept.open(QIODevice::ReadOnly)) {
            QDataStream in(&kept);
            quint32 version = 0;
            qint64 size = 0;
            qint64 when = 0;
            qint32 many = 0;
            in >> version >> size >> when >> many;
            known = version == LEARNED && size == info.size() && when == modified;
            for (qint32 i = 0; known && i < many; i++) {
                QByteArray block;
                Seen one;
                in >> block >> one.colour >> one.rank;
                known = in.status() == QDataStream::Ok;
                seen.insert(block, one);
            }
        }
        if (!known) {
            seen = read(jar, stop);
            if (stop && stop->load(std::memory_order_relaxed))
                break;
            if (QSaveFile kept(path); kept.open(QIODevice::WriteOnly)) {
                QDataStream to(&kept);
                to << LEARNED << info.size() << modified << static_cast<qint32>(seen.size());
                for (auto it = seen.cbegin(); it != seen.cend(); ++it)
                    to << it.key() << it->colour << it->rank;
                kept.commit();
            }
        }
        for (auto it = seen.cbegin(); it != seen.cend(); ++it) {
            if (ranks.value(it.key()) >= it->rank)
                continue;
            ranks.insert(it.key(), it->rank);
            out.insert(it.key(), it->colour);
        }
    }
    return out;
}

QHash<int, QByteArray> numbersOf(const QString& world)
{
    QHash<int, QByteArray> out;
    QFile file(QDir(world).filePath(QStringLiteral("level.dat")));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 64LL * 1024 * 1024)
        return out;
    const auto bytes = unpackDat(file.readAll());
    if (!bytes)
        return out;
    Nbt nbt(*bytes);
    if (!nbt.enterRoot())
        return out;

    // A list of { K: name, V: number }.
    const auto pairs = [&nbt, &out](bool marked) {
        Nbt::Type of = Nbt::End;
        const qint32 many = nbt.list(&of);
        for (qint32 i = 0; i < many && nbt.ok(); i++) {
            if (of != Nbt::Compound) {
                nbt.skip(of);
                continue;
            }
            QByteArray name;
            int number = -1;
            Nbt::Type type;
            QByteArrayView what;
            while (nbt.next(&type, &what)) {
                if (what == "K" && type == Nbt::String)
                    name = nbt.text().toByteArray();
                else if (what == "V")
                    number = static_cast<int>(nbt.whole(type));
                else
                    nbt.skip(type);
            }
            // In 1.7 blocks and items share a list, and a block has a 1 in front.
            if (marked) {
                if (!name.startsWith('\x01'))
                    continue;
                name.remove(0, 1);
            }
            if (number > 0 && !name.isEmpty())
                out.insert(number, name);
        }
    };
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (type != Nbt::Compound || (name != "FML" && name != "fml")) {
            nbt.skip(type);
            continue;
        }
        while (nbt.next(&type, &name)) {
            if (name == "ItemData" && type == Nbt::List) {
                pairs(true);
            } else if (name == "Registries" && type == Nbt::Compound) {
                while (nbt.next(&type, &name)) {
                    if (name != "minecraft:blocks" || type != Nbt::Compound) {
                        nbt.skip(type);
                        continue;
                    }
                    while (nbt.next(&type, &name)) {
                        if (name == "ids" && type == Nbt::List)
                            pairs(false);
                        else
                            nbt.skip(type);
                    }
                }
            } else {
                nbt.skip(type);
            }
        }
    }
    return out;
}

}  // namespace WorldSpace
