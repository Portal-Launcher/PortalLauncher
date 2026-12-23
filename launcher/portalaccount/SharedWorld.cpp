// SPDX-License-Identifier: GPL-3.0-only
#include "SharedWorld.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>
#include <map>

namespace PortalAccount {

namespace {

qint64 whole(const QJsonValue& value)
{
    const double number = value.toDouble(0);
    return number >= 0 && number < 9.0e15 ? static_cast<qint64>(number) : 0;
}
QString shortText(const QJsonValue& value)
{
    return value.toString().simplified().left(80);
}
QByteArray markFrom(const QJsonValue& value)
{
    const QByteArray mark = QByteArray::fromHex(value.toString().toLatin1());
    return mark.size() == 32 ? mark : QByteArray();
}

// Far more than any pack brings, and a folder that never ends does not hold a start up.
constexpr int kMostRuleFiles = 50'000;

}  // namespace

bool isWorldId(const QString& id)
{
    static const QRegularExpression shape(QStringLiteral("^[A-Za-z0-9_-]{16,64}$"));
    return shape.match(id).hasMatch();
}

std::optional<SharedWorld> SharedWorld::read(const QJsonObject& from)
{
    SharedWorld out;
    out.id = from.value(QStringLiteral("id")).toString();
    if (!isWorldId(out.id))
        return std::nullopt;
    out.name = shortText(from.value(QStringLiteral("name")));
    out.game = Game::read(from.value(QStringLiteral("game")).toObject());
    const QJsonObject owner = from.value(QStringLiteral("owner")).toObject();
    out.ownerId = owner.value(QStringLiteral("id")).toString();
    out.ownerName = shortText(owner.value(QStringLiteral("name")));
    if (out.name.isEmpty() || out.ownerId.isEmpty())
        return std::nullopt;
    // Whatever is not known is the least.
    const QString may = from.value(QStringLiteral("may")).toString();
    out.may = may == QLatin1String("owner") ? May::Owner : may == QLatin1String("carry") ? May::Carry : May::Play;
    const QString offered = from.value(QStringLiteral("offered")).toString();
    if (offered == QLatin1String("play") || offered == QLatin1String("carry"))
        out.offered = offered;
    for (const auto& value : from.value(QStringLiteral("people")).toArray()) {
        const QJsonObject one = value.toObject();
        Member member{ one.value(QStringLiteral("id")).toString(), shortText(one.value(QStringLiteral("name"))),
                       one.value(QStringLiteral("may")).toString() == QLatin1String("carry"), one.value(QStringLiteral("agreed")).toBool() };
        if (!member.id.isEmpty())
            out.people.append(member);
    }
    out.turn = static_cast<int>(std::min<qint64>(whole(from.value(QStringLiteral("turn"))), 1 << 30));
    if (const QJsonObject held = from.value(QStringLiteral("out")).toObject(); !held.isEmpty()) {
        out.out = Out{ held.value(QStringLiteral("id")).toString(), shortText(held.value(QStringLiteral("name"))), whole(held.value(QStringLiteral("since"))),
                       held.value(QStringLiteral("connected")).toBool(), whole(held.value(QStringLiteral("heard"))), held.value(QStringLiteral("device")).toString() };
    }
    if (const QJsonObject save = from.value(QStringLiteral("save")).toObject(); !save.isEmpty()) {
        Newest newest{ static_cast<int>(std::min<qint64>(whole(save.value(QStringLiteral("number"))), 1 << 30)), markFrom(save.value(QStringLiteral("mark"))),
                       whole(save.value(QStringLiteral("bytes"))), save.value(QStringLiteral("by")).toString(), shortText(save.value(QStringLiteral("byName"))),
                       whole(save.value(QStringLiteral("at"))) };
        if (newest.number < 1 || newest.mark.isEmpty())
            return std::nullopt;
        out.save = newest;
    }
    for (const auto& value : from.value(QStringLiteral("copies")).toArray()) {
        const QJsonObject one = value.toObject();
        out.copies.append({ one.value(QStringLiteral("id")).toString(), static_cast<int>(std::min<qint64>(whole(one.value(QStringLiteral("number"))), 1 << 30)),
                            one.value(QStringLiteral("device")).toString() });
    }
    out.placed = from.value(QStringLiteral("placed")).toBool();
    out.print = markFrom(from.value(QStringLiteral("print")));
    for (const auto& value : from.value(QStringLiteral("aside")).toArray()) {
        const QJsonObject one = value.toObject();
        const SharedWorld::Aside aside{ static_cast<int>(std::min<qint64>(whole(one.value(QStringLiteral("batch"))), 1 << 30)),
                                        static_cast<int>(std::min<qint64>(whole(one.value(QStringLiteral("saves"))), 1 << 30)), whole(one.value(QStringLiteral("at"))) };
        if (aside.saves > 0)
            out.aside.append(aside);
    }
    return out;
}

bool SharedWorld::lets(const QString& account) const
{
    return !account.isEmpty()
           && (account == ownerId || std::any_of(people.cbegin(), people.cend(), [&](const Member& one) { return one.id == account; }));
}

QString SharedWorld::nameOf(const QString& account) const
{
    if (account == ownerId)
        return ownerName;
    const auto it = std::find_if(people.cbegin(), people.cend(), [&](const Member& one) { return one.id == account; });
    return it == people.cend() ? QString() : it->name;
}

WorldCard cardOf(const SharedWorld& world, const WorldHere& here, const QString& me, const QString& device, bool online, qint64 now)
{
    using Is = WorldCard::Is;
    WorldCard card;
    const auto is = [&](Is what, const QString& whoId = {}, const QString& who = {}) {
        card.is = what;
        card.whoId = whoId;
        card.who = who;
        return card;
    };
    // What this PC is in the middle of comes before anything somebody says from elsewhere.
    if (here.over)
        return is(Is::Over, world.ownerId, world.ownerName);
    if (here.doing == WorldHere::Doing::Starting)
        return is(Is::Starting);
    if (here.open)
        return is(Is::Open);
    if (here.doing == WorldHere::Doing::Saving)
        return is(Is::Saving);
    if (here.question)
        return is(Is::Question);
    if (here.unclear)
        return is(Is::Unclear);
    if (here.waiting)
        return is(online ? Is::Saving : Is::Waiting);
    if (!world.offered.isEmpty() && !world.save)
        return is(Is::Offered, world.ownerId, world.ownerName);

    const int newest = world.save ? world.save->number : 0;
    const bool haveNewest = world.save && here.mark == world.save->mark;
    // The owner can always play. Whether somebody else does is what can't be seen then.
    if (!online) {
        card.alone = world.mine() && here.place == WorldHere::Place::There && here.number > 0;
        return is(Is::Offline);
    }
    if (world.out) {
        const SharedWorld::Out& out = *world.out;
        // Somebody who appears offline, or was blocked. That it can't be opened now is all there is to say.
        if (out.id.isEmpty()) {
            // Only its owner decides that without knowing who. The service still says no while that PC is connected.
            card.without = world.mine() && here.number > 0 && here.place == WorldHere::Place::There;
            return is(Is::Played);
        }
        if (out.id == me) {
            // Not taken here, so it is another PC, or this one was interrupted before it began; that settles by itself.
            if (out.device == device)
                return is(Is::Starting);
            if (out.connected)
                return is(Is::OtherPc, out.id, out.name);
        } else if (out.connected) {
            return is(Is::Played, out.id, out.name);
        }
        // From the newest save that is here; what that PC still has becomes a world of its own there.
        card.without = world.carries() && here.number > 0 && here.place == WorldHere::Place::There;
        card.withoutFrom = world.mine() ? 0 : std::max<qint64>(0, out.heard + kWithoutWait);
        if (card.withoutFrom <= now)
            card.withoutFrom = 0;
        return is(Is::Left, out.id, out.name);
    }
    if (!world.offered.isEmpty() && world.offered == QLatin1String("carry") && !world.carries())
        return is(Is::Offered, world.ownerId, world.ownerName);
    if (!world.carries())
        return is(Is::Closed);
    if (here.driveless && !world.mine())
        return is(Is::NoDrive, world.ownerId, world.ownerName);
    if (here.place != WorldHere::Place::There)
        return is(Is::NoPlace);
    if (haveNewest)
        return is(Is::Free);
    // Also between two tries: what lies there is there.
    if (here.doing == WorldHere::Doing::Getting || here.doing == WorldHere::Doing::Checking || (world.placed && here.fetches))
        return is(Is::Getting, world.save ? world.save->by : QString(), world.save ? world.save->byName : QString());
    // Whoever has it: its maker, or anybody it went to since.
    QString whoId = world.save ? world.save->by : QString();
    if (std::none_of(world.copies.cbegin(), world.copies.cend(), [&](const SharedWorld::Copy& one) { return one.id == whoId && one.number == newest; })) {
        for (const SharedWorld::Copy& one : world.copies) {
            if (one.number == newest)
                whoId = one.id;
        }
    }
    card.sealed = world.placed && !here.lost;
    card.without = here.number > 0 && !card.sealed;
    card.withoutFrom = world.mine() || !world.save ? 0 : std::max<qint64>(0, world.save->at + kWithoutWait);
    if (card.withoutFrom <= now)
        card.withoutFrom = 0;
    return is(Is::Missing, whoId, world.nameOf(whoId));
}

// ---------------------------------------------------------------------------

QByteArray writeNeeds(const WorldNeeds& needs)
{
    const QList<QByteArray> words = tellMods(needs.mods);
    if (words.isEmpty())
        return {};
    QJsonArray mods;
    for (const QByteArray& one : words)
        mods.append(QString::fromUtf8(one));
    return QJsonDocument(QJsonObject{ { QStringLiteral("mods"), mods }, { QStringLiteral("rules"), needs.rules } }).toJson(QJsonDocument::Compact);
}

std::optional<WorldNeeds> readNeeds(const QByteArray& bytes)
{
    const QJsonObject json = QJsonDocument::fromJson(bytes).object();
    ModsHeard heard;
    for (const auto& one : json.value(QStringLiteral("mods")).toArray())
        heard.hear(one.toString().toUtf8());
    if (heard.state() != ModsHeard::State::Whole)
        return std::nullopt;
    return WorldNeeds{ heard.world(), json.value(QStringLiteral("rules")).toString().left(64) };
}

QStringList rulesFolders()
{
    return { QStringLiteral("kubejs"), QStringLiteral("scripts"), QStringLiteral("defaultconfigs"), QStringLiteral("config/openloader"), QStringLiteral("openloader") };
}

QString rulesOf(const QString& gameFolder)
{
    // By name, so the order the drive gives them in says nothing.
    std::map<QString, QByteArray> files;
    for (const QString& folder : rulesFolders()) {
        QDirIterator it(gameFolder + QLatin1Char('/') + folder, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (it.hasNext() && files.size() < kMostRuleFiles) {
            const QString path = it.next();
            const QString name = QDir(gameFolder).relativeFilePath(path);
            // Written by the game for this PC: what it logs, keeps in a cache or only shows.
            if (name.startsWith(QLatin1String("kubejs/exported")) || name.startsWith(QLatin1String("kubejs/probe")) || name.contains(QLatin1String("/.probe"))
                || name.startsWith(QLatin1String("kubejs/client_scripts")) || name.startsWith(QLatin1String("kubejs/assets")) || name.endsWith(QLatin1String(".log"))
                || name.startsWith(QLatin1String("kubejs/config/")) || name.endsWith(QLatin1String("/README.txt")))
                continue;
            QFile file(path);
            QCryptographicHash hash(QCryptographicHash::Sha256);
            if (file.open(QIODevice::ReadOnly) && hash.addData(&file))
                files.insert_or_assign(name, hash.result());
        }
    }
    if (files.empty())
        return {};
    QCryptographicHash all(QCryptographicHash::Sha256);
    for (const auto& [name, sum] : files) {
        all.addData(name.toUtf8());
        all.addData(QByteArrayView("\0", 1));
        all.addData(sum);
    }
    return QString::fromLatin1(all.result().toHex());
}

}  // namespace PortalAccount
