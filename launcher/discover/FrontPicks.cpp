// SPDX-License-Identifier: GPL-3.0-only
#include "FrontPicks.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>

#include <algorithm>

#include "DiscoverMatch.h"
#include "DiscoverParse.h"
#include "DiscoverQuery.h"

namespace Discovery::Front {

namespace {

// Gives the words below to the translators.
struct Words {
    Q_DECLARE_TR_FUNCTIONS(Discovery::Front)
};

Pick pickFrom(const QJsonObject& object)
{
    const QString id = object.value(QStringLiteral("id")).toString();
    const QString site = object.value(QStringLiteral("site")).toString();
    if (id.isEmpty() || (site != QLatin1String("modrinth") && site != QLatin1String("curseforge")))
        return {};
    const QString kind = object.value(QStringLiteral("kind")).toString();
    return { projectKey(site, id), object.value(QStringLiteral("line")).toString().left(140), knownType(kind) ? kind : QString() };
}

// Portal's own collections were part of the launcher first, and are translated here: the words come back in the reader's
// language for as long as nobody has rewritten them.
QString ours(const QString& words)
{
    return words.isEmpty() ? words : QCoreApplication::translate("Discovery::Front", words.toUtf8().constData());
}

// The week this day is in. The one after it comes along on its last day, for whoever's Monday begins sooner.
QJsonObject weekOf(const QJsonObject& document, const QDate& day)
{
    const QJsonObject next = document.value(QStringLiteral("next")).toObject();
    const QDate from = QDate::fromString(next.value(QStringLiteral("from")).toString(), Qt::ISODate);
    return from.isValid() && day >= from ? next : document.value(QStringLiteral("week")).toObject();
}

QString shot(const char* path)
{
    return imageUrl(QStringLiteral("https://cdn.modrinth.com/data/") + QLatin1String(path));
}

// Out from one day to another, both included; a missing end is open.
bool isOut(const QJsonObject& object, const QDate& day)
{
    const QDate from = QDate::fromString(object.value(QStringLiteral("from")).toString(), Qt::ISODate);
    const QDate to = QDate::fromString(object.value(QStringLiteral("to")).toString(), Qt::ISODate);
    return (!from.isValid() || day >= from) && (!to.isValid() || day <= to);
}

}  // namespace

QHash<QString, QStringList> Picks::keys(const QString& type) const
{
    QHash<QString, QStringList> out;
    QSet<QString> named;
    const auto add = [&](const QString& key, const QString& kind) {
        if (key.isEmpty() || named.contains(key))
            return;
        named.insert(key);
        out[kind.isEmpty() ? type : kind].append(key);
    };
    for (const Pick& pick : lead)
        add(pick.key, pick.kind);
    for (const Collection& one : collections) {
        for (const Pick& pick : one.items)
            add(pick.key, pick.kind.isEmpty() ? one.kind : pick.kind);
    }
    for (const QString& key : makerKeys)
        add(key, {});
    return out;
}

Picks picksFor(const QString& type, const QJsonObject& document, const QDate& day, const QString& service)
{
    Picks out;
    const QJsonObject kind = document.value(QStringLiteral("kinds")).toObject().value(type).toObject();
    for (const QJsonValue& value : kind.value(QStringLiteral("lead")).toArray()) {
        const QJsonObject object = value.toObject();
        const Pick pick = pickFrom(object);
        if (!pick.key.isEmpty() && isOut(object, day))
            out.lead.append(pick);
    }
    const QJsonObject week = weekOf(document, day);
    const QString star = week.value(QStringLiteral("star")).toString();
    for (const QJsonValue& value : week.value(QStringLiteral("collections")).toArray()) {
        const Collection one = collectionFrom(value.toObject(), service);
        if (one.id.isEmpty() || one.title.isEmpty() || (one.kind != type && one.id != star))
            continue;
        out.collections.insert(one.id == star ? 0 : out.collections.size(), one);
    }
    out.weekly = !out.collections.isEmpty();
    if (out.weekly) {
        out.weekTitle = week.value(QStringLiteral("title")).toString().left(80);
        out.weekText = week.value(QStringLiteral("text")).toString().left(400);
    }
    QStringList named;
    for (const QJsonValue& value : out.weekly ? QJsonArray() : kind.value(QStringLiteral("collections")).toArray()) {
        const QJsonObject object = value.toObject();
        Collection one{ object.value(QStringLiteral("id")).toString(), object.value(QStringLiteral("title")).toString().left(80), object.value(QStringLiteral("text")).toString().left(400),
                        object.value(QStringLiteral("by")).toString().left(40), {}, {}, imageUrl(object.value(QStringLiteral("cover")).toString()), {} };
        if (one.id.isEmpty() || one.title.isEmpty())
            continue;
        // One that is not out hides the launcher's own of the same name too: that is how one is taken down.
        named.append(one.id);
        if (!isOut(object, day))
            continue;
        for (const QJsonValue& item : object.value(QStringLiteral("items")).toArray()) {
            const Pick pick = pickFrom(item.toObject());
            if (!pick.key.isEmpty())
                one.items.append(pick);
        }
        out.collections.append(one);
    }
    // The page has room for three. Another one leads each day, so all of them have their turn.
    QList<Collection> own = out.weekly ? QList<Collection>() : ownCollections(type);
    if (!own.isEmpty())
        std::rotate(own.begin(), own.begin() + day.toJulianDay() % own.size(), own.end());
    for (const Collection& one : std::as_const(own)) {
        if (!named.contains(one.id))
            out.collections.append(one);
    }
    const QJsonObject maker = kind.value(QStringLiteral("creator")).toObject();
    const QString who = maker.value(QStringLiteral("id")).toString();
    if (!who.isEmpty()) {
        out.maker = { { "key", maker.value(QStringLiteral("site")).toString(QStringLiteral("modrinth")) + QLatin1Char(':') + who },
                      { "name", maker.value(QStringLiteral("name")).toString() },
                      { "about", maker.value(QStringLiteral("line")).toString() },
                      { "face", imageUrl(maker.value(QStringLiteral("face")).toString()) } };
        for (const QJsonValue& id : maker.value(QStringLiteral("items")).toArray())
            out.makerKeys.append(projectKey(maker.value(QStringLiteral("site")).toString(QStringLiteral("modrinth")), id.toString()));
    }
    return out;
}

// Each was looked at and has a reason of its own to be here. A project that is taken down drops
// out by itself; a collection with fewer than three left is not shown.
Collection collectionFrom(const QJsonObject& object, const QString& service)
{
    const QJsonObject by = object.value(QStringLiteral("by")).toObject();
    const QString cover = object.value(QStringLiteral("cover")).toString();
    Collection one;
    one.id = object.value(QStringLiteral("id")).toString();
    one.kind = object.value(QStringLiteral("kind")).toString();
    one.title = object.value(QStringLiteral("title")).toString().left(80);
    one.text = object.value(QStringLiteral("text")).toString().left(400);
    one.by = by.value(QStringLiteral("name")).toString().left(40);
    one.byId = by.value(QStringLiteral("id")).toString();
    // A cover somebody uploaded is kept by the service itself.
    one.cover = imageUrl(cover.startsWith(QLatin1Char('/')) ? (service.isEmpty() ? QString() : service + cover) : cover);
    const bool own = one.byId.isEmpty();
    if (own) {
        one.by = QStringLiteral("Portal");
        one.title = ours(one.title);
        one.text = ours(one.text);
    }
    for (const QJsonValue& item : object.value(QStringLiteral("items")).toArray()) {
        Pick pick = pickFrom(item.toObject());
        if (pick.key.isEmpty())
            continue;
        if (own)
            pick.line = ours(pick.line);
        one.items.append(pick);
    }
    return one;
}

QList<Collection> ownCollections(const QString& type)
{
    const QString by = QStringLiteral("Portal");
    if (type == QLatin1String("modpack")) {
        return {
            { "slow-days", Words::tr("Slow days"), Words::tr("Plant something, cook something, watch the seasons turn. Nothing here is in a hurry."), by, {}, {}, shot("FpghCeHO/images/1e8b7646ab69c2fdc72a5b9eed4781d58e9af459.png"),
              { { "FpghCeHO", Words::tr("Farming, animals and fishing, with Stardew Valley's heart") },
                { "TDM3I9Mu", Words::tr("Seasons, and a kitchen worth growing things for") },
                { "PednYg8E", Words::tr("A small pack that is about the farm and little else") },
                { "P3Ru12oC", Words::tr("Pretty places first, everything else second") },
                { "E8iFweGt", Words::tr("New crops, new recipes, and a reason to build the barn") },
                { "6HvKwSky", Words::tr("Quests that send you out and a home that calls you back") },
                { "wBo0dHTZ", Words::tr("A hike through the hills, and nothing chasing you") } } },
            { "one-story", Words::tr("One story to follow"), Words::tr("For when you want to know what happens next, not only what to build next."), by, {}, {}, shot("xlldJYiz/images/7bc84244c0079fccba1e2767dd6a0a89533e48f2.jpeg"),
              { { "EGs3lC8D", Words::tr("A role-playing world with its own lore and bosses") },
                { "6HvKwSky", Words::tr("Hand-made quests from the first day on") },
                { "i4XHCd7Q", Words::tr("A medieval age you climb one step at a time") },
                { "Y5UhUxAD", Words::tr("Crash, survive the heat, and find out what happened") },
                { "xlldJYiz", Words::tr("Your camp in Alaska is empty. Somebody was here") },
                { "eRZJfmoj", Words::tr("Hard exploring with a clear way forward") } } },
            { "gears", Words::tr("Gears and rails"), Words::tr("Built around Create: machines you can stand next to and watch turn."), by, {}, {}, shot("RzJa7l5M/images/a41c78408596215a1b753a4b1af2743bbab6ddc5.png"),
              { { "t1tOiUHZ", Words::tr("Close to the plain game, with Create at its center") },
                { "VUmd23oG", Words::tr("A sky island that only grows as clever as you are") },
                { "Prk1zzOq", Words::tr("Every machine leads to a harder one") },
                { "TK1lQFH6", Words::tr("As much to find as there is to build") },
                { "W1wVOCsg", Words::tr("Your base is a train. Keep it moving") },
                { "bMs2ZGmU", Words::tr("An odd, stubborn take on automation") },
                { "RzJa7l5M", Words::tr("A city, a frozen world, and coal to find") } } },
            { "lights-off", Words::tr("Leave the light on"), Words::tr("Horror packs, for one brave person or a group that screams."), by, {}, {}, shot("KHwMgdkE/images/c27e75924a3a170c000a931fed9fcb7dfe82cb60.png"),
              { { "KRCZSt8F", Words::tr("Chapters and a story, down in the dark") },
                { "KHwMgdkE", Words::tr("Rooms that go on, and something in them") },
                { "59qxFo3W", Words::tr("Made to be played together, and hard") },
                { "bItirkch", Words::tr("The crash was the easy part") },
                { "ougHSXcz", Words::tr("The world was lost before you got there") },
                { "uPkIzDYf", Words::tr("You will hear it before you see it") } } },
            { "still-minecraft", Words::tr("Still Minecraft"), Words::tr("The game you know, with the rough edges gone and a little more to find."), by, {}, {}, shot("QEDE8kRs/images/a93cd00dde4e5d331c8dc25d0d1b7446b1906642.png"),
              { { "1ocGzRHv", Words::tr("Changes a lot, and you hardly notice which parts") },
                { "tVX2TBKb", Words::tr("Chosen one at a time, and it shows") },
                { "EnFnYkUj", Words::tr("Light, and you can still join a plain server") },
                { "nWCaRO9f", Words::tr("Survival you know, thought through again") },
                { "vrkQdo9Y", Words::tr("Adds nothing new and makes everything nicer") },
                { "gn8mHy13", Words::tr("Today's game with the mood of the first one") },
                { "QEDE8kRs", Words::tr("Small, careful, and full of atmosphere") } } },
        };
    }
    if (type == QLatin1String("mod")) {
        return {
            { "bigger-world", Words::tr("A world worth walking"), Words::tr("New land and new places, made to look like they were always there."), by, {}, {}, shot("DjLobEOy/images/4e0b8fdebdb83384c96b56bc2cfd05e39d4bd3e7.png"),
              { { "8oi3bsk5", Words::tr("Almost a hundred biomes, built from the game's own blocks") },
                { "lWDHr9jE", Words::tr("Real mountains, wide valleys, rivers that lead somewhere") },
                { "tpehi7ww", Words::tr("Something behind the next hill") },
                { "DjLobEOy", Words::tr("Villages that differ from each other") },
                { "hl5OLM95", Words::tr("The biomes you know, with more care") },
                { "HSfsxuTo", Words::tr("Small ruins that belong") },
                { "fgmhI8kH", Words::tr("Villages for every kind of land") } } },
            { "at-home", Words::tr("Make it a home"), Words::tr("Furniture, food and small things to look at."), by, {}, {}, shot("pJmCFF0p/images/9833fbfd94ff08f757ad046dac1cdd9757dec3a0.png"),
              { { "R2OftAxM", Words::tr("A kitchen, and meals worth cooking") },
                { "fFEIiSDQ", Words::tr("Jars, signs, weather vanes. A hundred small ideas") },
                { "pJmCFF0p", Words::tr("Chairs, tables and shelves in every wood") },
                { "rlloIFEV", Words::tr("Pack the house and take it along") },
                { "hB899VmG", Words::tr("A real camera, and pictures for the wall") },
                { "SaCpeal4", Words::tr("Sleep anywhere, in a bag or a hammock") } } },
            { "sound-and-air", Words::tr("Close your eyes"), Words::tr("What the game sounds and feels like when somebody cared about it."), by, {}, {}, shot("nrikgvxm/images/791d2bd8057572a0745517f5adbedb957cd96aab.png"),
              { { "fM515JnW", Words::tr("Wind, birds, caves. The air has a sound now") },
                { "qyVF9oeo", Words::tr("Caves echo, and walls muffle") },
                { "rcTfTZr3", Words::tr("Every floor sounds like what it is") },
                { "iDyqnQLT", Words::tr("Rain on glass is not rain on a roof") },
                { "WhbRG4iK", Words::tr("Leaves come down in autumn colors") },
                { "nrikgvxm", Words::tr("Rain, snow and sand you can see drift") } } },
            { "company", Words::tr("Better company"), Words::tr("Animals and friends for the parts of the world that felt empty."), by, {}, {}, shot("8YcE8y4T/images/e0aceece556b55725ca5218b950c970997925d92.png"),
              { { "F8BQNPWX", Words::tr("Animals that act like animals") },
                { "2cMuAZAp", Words::tr("Strange, funny, and all with something to give") },
                { "8YcE8y4T", Words::tr("Frogs. In a band. In a swamp") },
                { "Yd4wb5wZ", Words::tr("Otters and jumping spiders you will like") },
                { "POQ2i9zu", Words::tr("The ones that lost the vote") } } },
        };
    }
    if (type == QLatin1String("shader")) {
        return {
            { "light-touch", Words::tr("Pretty on a small PC"), Words::tr("Shadows and good light, for a computer that is not new."), by, {}, {}, shot("Q6RQF9Oa/images/fa2dc46b8ce673a601142e4680b7630a62348166.jpeg"),
              { { "izsIPI7a", Words::tr("The most picture for the least work") },
                { "UaS8ROxa", Words::tr("Very small, and it still has reflections") },
                { "Q6RQF9Oa", Words::tr("Made for speed first") },
                { "WX4iF5Cj", Words::tr("The name is a joke about your computer. It works") },
                { "BrRak9pu", Words::tr("Clean light at a low cost") } } },
            { "moods", Words::tr("Another mood"), Words::tr("Not more real. More like something."), by, {}, {}, shot("EpQFjzrQ/images/ce6ca2fab6173e6fcf4454487e320c041291fecd.png"),
              { { "BUxf36AP", Words::tr("As if somebody had painted it") },
                { "BkTdFBUU", Words::tr("Everything in soft colors") },
                { "EpQFjzrQ", Words::tr("Fantasy light, with colored lamps") },
                { "a8nz2nHG", Words::tr("An old computer's idea of a world") },
                { "yhXP52S3", Words::tr("Somebody taped this in 1994") },
                { "6uJCfiCH", Words::tr("Fog, dread and long shadows") } } },
        };
    }
    if (type == QLatin1String("resourcepack")) {
        return {
            { "same-but-new", Words::tr("The same, and somehow new"), Words::tr("Packs that keep the look you know and redraw it with more care."), by, {}, {}, shot("PUUpX2qq/images/1f29ed42291ed5ae42b0720272e6ade1c39fc4f8.jpeg"),
              { { "rox3U8B6", Words::tr("The world from the trailers") },
                { "4YkvO5Rp", Words::tr("Familiar shapes with their own hand") },
                { "Srw5RQ6k", Words::tr("For people who do not like texture packs") },
                { "w0TnApzs", Words::tr("The original, with twice the pixels") },
                { "PUUpX2qq", Words::tr("Look closely at anything") },
                { "8bf2GogI", Words::tr("A hundred small repairs") } } },
            { "alive", Words::tr("Everything moves"), Words::tr("Animals, food and hands that finally move the way they should."), by, {}, {}, shot("50dA9Sha/images/cf32ff80464b5282052968004bdf9423721fbc27.png"),
              { { "50dA9Sha", Words::tr("Every creature gets a body language") },
                { "slufHzC2", Words::tr("The same for you") },
                { "UoLAbzII", Words::tr("Food you can see being eaten") },
                { "uBBepXuH", Words::tr("Things in your hand come alive") },
                { "9pR04wDX", Words::tr("Running, sneaking and falling, done well") } } },
        };
    }
    if (type == QLatin1String("datapack")) {
        return {
            { "no-mods", Words::tr("A new world without a mod"), Words::tr("New land and new places that work on a plain server too."), by, {}, {}, shot("aKCwCJlY/images/2dd55a0d1aeb2f6475e8c37dc739322f2edc76b3.jpeg"),
              { { "8oi3bsk5", Words::tr("Almost a hundred biomes") },
                { "aKCwCJlY", Words::tr("Quiet ruins with a story in them") },
                { "8Lw09aLb", Words::tr("Villages grown into cities") },
                { "EEIwvQVo", Words::tr("A village made of driftwood") },
                { "bZgeDzN8", Words::tr("The End, as it could have been") },
                { "59ypHk8x", Words::tr("Cliffs, terraces and new biomes in the plain style") } } },
        };
    }
    return {};
}

}  // namespace Discovery::Front
