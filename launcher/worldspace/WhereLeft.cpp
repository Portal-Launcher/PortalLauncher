// SPDX-License-Identifier: GPL-3.0-only
#include "WhereLeft.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>

#include "Nbt.h"

namespace WorldSpace {

namespace {

using Spot = WhereLeft::Spot;
using Thing = WhereLeft::Thing;

constexpr qint64 kFileAtMost = 64LL * 1024 * 1024;

QString dimensionOf(Nbt& nbt, Nbt::Type type)
{
    if (type == Nbt::String)
        return QString::fromUtf8(nbt.text());
    if (type == Nbt::Compound || type == Nbt::List) {
        nbt.skip(type);
        return {};
    }
    // A number before 1.16; the ones of mods are not known here.
    switch (nbt.whole(type)) {
        case 0:
            return QStringLiteral("minecraft:overworld");
        case -1:
            return QStringLiteral("minecraft:the_nether");
        case 1:
            return QStringLiteral("minecraft:the_end");
        default:
            return {};
    }
}

// { dimension, pos: [x, y, z] }, as the last death has been kept since 1.19 and the bed since 1.21.5.
Spot spotIn(Nbt& nbt)
{
    Spot out;
    bool placed = false;
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (name == "dimension" && type == Nbt::String) {
            out.dimension = QString::fromUtf8(nbt.text());
        } else if (name == "pos" && type == Nbt::IntArray) {
            const Nbt::Ints pos = nbt.ints();
            if (pos.count == 3) {
                out.x = pos.at(0);
                out.y = pos.at(1);
                out.z = pos.at(2);
                placed = true;
            }
        } else {
            nbt.skip(type);
        }
    }
    if (!placed)
        return {};
    if (out.dimension.isEmpty())
        out.dimension = QStringLiteral("minecraft:overworld");
    return out;
}

// A name is plain text, or the game's own way to write one: "Digger" or {"text":"Digger"}. One put together from parts
// is left out rather than shown in pieces.
QString plainName(const QString& written)
{
    const QString text = written.trimmed();
    if (text.startsWith(QLatin1Char('{'))) {
        const QJsonObject said = QJsonDocument::fromJson(text.toUtf8()).object();
        return said.contains(QLatin1String("extra")) ? QString() : said.value(QLatin1String("text")).toString().trimmed();
    }
    if (text.startsWith(QLatin1Char('[')))
        return {};
    if (text.size() > 1 && text.startsWith(QLatin1Char('"')) && text.endsWith(QLatin1Char('"')))
        return QJsonDocument::fromJson("[" + text.toUtf8() + "]")[0].toString().trimmed();
    return text;
}

QString nameIn(Nbt& nbt, Nbt::Type type)
{
    if (type == Nbt::String)
        return plainName(QString::fromUtf8(nbt.text()));
    if (type != Nbt::Compound) {
        nbt.skip(type);
        return {};
    }
    QString out;
    bool parts = false;
    Nbt::Type of;
    QByteArrayView name;
    while (nbt.next(&of, &name)) {
        if (name == "text" && of == Nbt::String) {
            out = QString::fromUtf8(nbt.text()).trimmed();
        } else {
            parts = parts || name == "extra";
            nbt.skip(of);
        }
    }
    return parts ? QString() : out;
}

Thing thingIn(Nbt& nbt, int* slot)
{
    Thing out;
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (name == "Slot") {
            *slot = static_cast<int>(nbt.whole(type));
        } else if (name == "id" && type == Nbt::String) {
            out.id = QString::fromUtf8(nbt.text());
        } else if (name == "Count" || name == "count") {
            out.count = static_cast<int>(nbt.whole(type));
        } else if (name == "components" && type == Nbt::Compound) {
            while (nbt.next(&type, &name)) {
                if (name == "minecraft:custom_name")
                    out.name = nameIn(nbt, type);
                else
                    nbt.skip(type);
            }
        } else if (name == "tag" && type == Nbt::Compound) {
            while (nbt.next(&type, &name)) {
                if (name != "display" || type != Nbt::Compound) {
                    nbt.skip(type);
                    continue;
                }
                while (nbt.next(&type, &name)) {
                    if (name == "Name")
                        out.name = nameIn(nbt, type);
                    else
                        nbt.skip(type);
                }
            }
        } else {
            nbt.skip(type);
        }
    }
    return out;
}

WhereLeft playerIn(Nbt& nbt)
{
    WhereLeft out;
    bool placed = false;
    bool sleeps = false;
    Spot bed;
    int chosen = 0;
    QList<QPair<int, Thing>> bar;
    Nbt::Type type;
    QByteArrayView name;
    while (nbt.next(&type, &name)) {
        if (name == "Pos" && type == Nbt::List) {
            Nbt::Type of = Nbt::End;
            const qint32 count = nbt.list(&of);
            double at[3] = { 0, 0, 0 };
            for (qint32 i = 0; i < count && nbt.ok(); i++) {
                const double value = nbt.real(of);
                if (i < 3)
                    at[i] = value;
            }
            placed = count == 3 && std::ranges::all_of(at, [](double value) { return std::isfinite(value) && std::abs(value) < 1e9; });
            if (placed) {
                out.here.x = static_cast<int>(std::floor(at[0]));
                out.here.y = static_cast<int>(std::floor(at[1]));
                out.here.z = static_cast<int>(std::floor(at[2]));
            }
        } else if (name == "Dimension") {
            out.here.dimension = dimensionOf(nbt, type);
        } else if (name == "SpawnX") {
            bed.x = static_cast<int>(nbt.whole(type));
            sleeps = true;
        } else if (name == "SpawnY") {
            bed.y = static_cast<int>(nbt.whole(type));
        } else if (name == "SpawnZ") {
            bed.z = static_cast<int>(nbt.whole(type));
        } else if (name == "SpawnDimension") {
            bed.dimension = dimensionOf(nbt, type);
        } else if (name == "respawn" && type == Nbt::Compound) {
            out.bed = spotIn(nbt);
        } else if (name == "LastDeathLocation" && type == Nbt::Compound) {
            out.death = spotIn(nbt);
        } else if (name == "SelectedItemSlot") {
            chosen = static_cast<int>(nbt.whole(type));
        } else if (name == "XpLevel") {
            out.level = static_cast<int>(nbt.whole(type));
        } else if (name == "Inventory" && type == Nbt::List) {
            Nbt::Type of = Nbt::End;
            const qint32 count = nbt.list(&of);
            for (qint32 i = 0; i < count && nbt.ok(); i++) {
                if (of != Nbt::Compound) {
                    nbt.skip(of);
                    continue;
                }
                int slot = -1;
                const Thing thing = thingIn(nbt, &slot);
                if (slot >= 0 && slot < 9 && !thing.id.isEmpty() && thing.id != QLatin1String("minecraft:air"))
                    bar.append({ slot, thing });
            }
        } else {
            nbt.skip(type);
        }
    }
    if (!nbt.ok() || !placed || out.here.dimension.isEmpty())
        return {};
    if (sleeps && out.bed.dimension.isEmpty()) {
        out.bed = bed;
        if (out.bed.dimension.isEmpty())
            out.bed.dimension = QStringLiteral("minecraft:overworld");
    }
    std::ranges::stable_sort(bar, {}, &QPair<int, Thing>::first);
    for (const auto& [slot, thing] : std::as_const(bar)) {
        if (slot == chosen)
            out.held = thing;
        else
            out.bar.append(thing);
    }
    out.valid = true;
    return out;
}

QByteArray bytesOf(const QString& path)
{
    QFile file(path);
    return file.size() <= kFileAtMost && file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

}  // namespace

WhereLeft whereLeftFrom(QByteArrayView player)
{
    const auto bytes = unpackDat(player);
    if (!bytes)
        return {};
    Nbt root(*bytes);
    if (!root.enterRoot())
        return {};
    // level.dat has everything under Data, and the player in there.
    Nbt::Type type;
    QByteArrayView name;
    while (root.next(&type, &name)) {
        if (name != "Data" || type != Nbt::Compound) {
            root.skip(type);
            continue;
        }
        while (root.next(&type, &name)) {
            if (name == "Player" && type == Nbt::Compound)
                return playerIn(root);
            root.skip(type);
        }
        return {};
    }
    Nbt nbt(*bytes);
    return nbt.enterRoot() ? playerIn(nbt) : WhereLeft();
}

WhereLeft readWhereLeft(const QString& worldFolder)
{
    WhereLeft out = whereLeftFrom(bytesOf(worldFolder + QStringLiteral("/level.dat")));
    if (out.valid)
        return out;
    const QUuid who = readLevel(worldFolder).player;
    if (who.isNull())
        return out;
    for (const char* folder : { "/players/data/", "/playerdata/" }) {
        out = whereLeftFrom(bytesOf(worldFolder + QLatin1String(folder) + who.toString(QUuid::WithoutBraces) + QStringLiteral(".dat")));
        if (out.valid)
            break;
    }
    return out;
}

}  // namespace WorldSpace
