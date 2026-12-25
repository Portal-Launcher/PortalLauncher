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
    one.byStaff = by.value(QStringLiteral("staff")).toBool();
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
            { "slow-days", Words::tr("Slow days"), Words::tr("Relaxed packs about farming, cooking and exploring."), by, {}, {}, shot("FpghCeHO/images/1e8b7646ab69c2fdc72a5b9eed4781d58e9af459.png"),
              { { "FpghCeHO", Words::tr("Farming, animals and fishing, inspired by Stardew Valley") },
                { "TDM3I9Mu", Words::tr("Farming with seasons and lots of cooking") },
                { "PednYg8E", Words::tr("A small pack that is mostly about farming") },
                { "P3Ru12oC", Words::tr("Beautiful landscapes and lots of building blocks") },
                { "E8iFweGt", Words::tr("New crops, recipes and building blocks") },
                { "6HvKwSky", Words::tr("Quests, exploring and building a home") },
                { "wBo0dHTZ", Words::tr("Hiking and nature") } } },
            { "one-story", Words::tr("Story modpacks"), Words::tr("Packs with quests and a story to follow."), by, {}, {}, shot("xlldJYiz/images/7bc84244c0079fccba1e2767dd6a0a89533e48f2.jpeg"),
              { { "EGs3lC8D", Words::tr("A role-playing world with its own lore and bosses") },
                { "6HvKwSky", Words::tr("Hand-made quests from the start") },
                { "i4XHCd7Q", Words::tr("Realistic medieval progression") },
                { "Y5UhUxAD", Words::tr("Crash, survive the heat, and find out what happened") },
                { "xlldJYiz", Words::tr("Survive the Alaskan wilderness from an abandoned camp") },
                { "eRZJfmoj", Words::tr("Hard survival and exploring, with balanced progression") } } },
            { "gears", Words::tr("Create modpacks"), Words::tr("Packs built around the Create mod and its machines."), by, {}, {}, shot("RzJa7l5M/images/a41c78408596215a1b753a4b1af2743bbab6ddc5.png"),
              { { "t1tOiUHZ", Words::tr("Close to vanilla, with Create added") },
                { "VUmd23oG", Words::tr("Skyblock with Create") },
                { "Prk1zzOq", Words::tr("A challenging Create pack with a long tech tree") },
                { "TK1lQFH6", Words::tr("Create, with better exploring") },
                { "W1wVOCsg", Words::tr("Live on a train and build your base on it") },
                { "bMs2ZGmU", Words::tr("An unusual take on automation") },
                { "RzJa7l5M", Words::tr("Build a city and survive in a frozen world") } } },
            { "lights-off", Words::tr("Horror modpacks"), Words::tr("Scary packs to play alone or with friends."), by, {}, {}, shot("KHwMgdkE/images/c27e75924a3a170c000a931fed9fcb7dfe82cb60.png"),
              { { "KRCZSt8F", Words::tr("Cave horror with quests and a story") },
                { "KHwMgdkE", Words::tr("Explore the Backrooms") },
                { "59qxFo3W", Words::tr("Hard co-op horror with a campaign") },
                { "bItirkch", Words::tr("Survive alone after a plane crash") },
                { "ougHSXcz", Words::tr("Fight parasites after a nuclear war") },
                { "uPkIzDYf", Words::tr("Horror in thick fog") } } },
            { "still-minecraft", Words::tr("Vanilla plus"), Words::tr("Close to vanilla, with small improvements and a little more to find."), by, {}, {}, shot("QEDE8kRs/images/a93cd00dde4e5d331c8dc25d0d1b7446b1906642.png"),
              { { "1ocGzRHv", Words::tr("Many small improvements that keep the vanilla feel") },
                { "tVX2TBKb", Words::tr("Hand-picked mods that improve vanilla") },
                { "EnFnYkUj", Words::tr("Lightweight, and works with vanilla servers") },
                { "nWCaRO9f", Words::tr("A new take on vanilla survival") },
                { "vrkQdo9Y", Words::tr("Improves the game without adding new content") },
                { "gn8mHy13", Words::tr("Modern Minecraft that feels like Beta") },
                { "QEDE8kRs", Words::tr("A small pack with a lot of atmosphere") } } },
        };
    }
    if (type == QLatin1String("mod")) {
        return {
            { "bigger-world", Words::tr("World generation"), Words::tr("New terrain, biomes and structures that fit the game."), by, {}, {}, shot("DjLobEOy/images/4e0b8fdebdb83384c96b56bc2cfd05e39d4bd3e7.png"),
              { { "8oi3bsk5", Words::tr("Almost a hundred biomes, built from the game's own blocks") },
                { "lWDHr9jE", Words::tr("Bigger mountains, valleys and rivers") },
                { "tpehi7ww", Words::tr("New dungeons, taverns and other structures") },
                { "DjLobEOy", Words::tr("New villages, pillager outposts and ships") },
                { "hl5OLM95", Words::tr("Improved vanilla biomes") },
                { "HSfsxuTo", Words::tr("Small structures that fit vanilla") },
                { "fgmhI8kH", Words::tr("New villages and pillager outposts") } } },
            { "at-home", Words::tr("Furniture and decoration"), Words::tr("Furniture, food and small decorations."), by, {}, {}, shot("pJmCFF0p/images/9833fbfd94ff08f757ad046dac1cdd9757dec3a0.png"),
              { { "R2OftAxM", Words::tr("More cooking, crops and kitchen blocks") },
                { "fFEIiSDQ", Words::tr("Jars, signposts, weather vanes and more") },
                { "pJmCFF0p", Words::tr("Chairs, tables and shelves in every wood") },
                { "rlloIFEV", Words::tr("Backpacks you can upgrade") },
                { "hB899VmG", Words::tr("A working camera, and photos to hang on the wall") },
                { "SaCpeal4", Words::tr("Sleeping bags and hammocks") } } },
            { "sound-and-air", Words::tr("Sounds and weather"), Words::tr("Better sounds, rain and falling leaves."), by, {}, {}, shot("nrikgvxm/images/791d2bd8057572a0745517f5adbedb957cd96aab.png"),
              { { "fM515JnW", Words::tr("Wind, birds and cave sounds") },
                { "qyVF9oeo", Words::tr("Realistic echoes and muffled sounds") },
                { "rcTfTZr3", Words::tr("Footsteps that sound like the block you walk on") },
                { "iDyqnQLT", Words::tr("Rain sounds different on some blocks") },
                { "WhbRG4iK", Words::tr("Leaves fall from the trees") },
                { "nrikgvxm", Words::tr("Better looking rain, snow and sandstorms") } } },
            { "company", Words::tr("More animals"), Words::tr("New animals and creatures."), by, {}, {}, shot("8YcE8y4T/images/e0aceece556b55725ca5218b950c970997925d92.png"),
              { { "F8BQNPWX", Words::tr("Realistic animals with their own behavior") },
                { "2cMuAZAp", Words::tr("More than 85 new creatures") },
                { "8YcE8y4T", Words::tr("Frogs that play music in swamp villages") },
                { "Yd4wb5wZ", Words::tr("Otters, jumping spiders and other small animals") },
                { "POQ2i9zu", Words::tr("Creatures that lost Minecraft's mob votes") } } },
        };
    }
    if (type == QLatin1String("shader")) {
        return {
            { "light-touch", Words::tr("Shaders for slower PCs"), Words::tr("Shadows and better light without a fast PC."), by, {}, {}, shot("Q6RQF9Oa/images/fa2dc46b8ce673a601142e4680b7630a62348166.jpeg"),
              { { "izsIPI7a", Words::tr("Good looks for very little performance") },
                { "UaS8ROxa", Words::tr("Very lightweight, with shadows and reflections") },
                { "Q6RQF9Oa", Words::tr("Made for speed") },
                { "WX4iF5Cj", Words::tr("Very lightweight, for slow PCs") },
                { "BrRak9pu", Words::tr("Clean light with high performance") } } },
            { "moods", Words::tr("Stylized shaders"), Words::tr("Shaders with a style of their own."), by, {}, {}, shot("EpQFjzrQ/images/ce6ca2fab6173e6fcf4454487e320c041291fecd.png"),
              { { "BUxf36AP", Words::tr("Looks like a painting") },
                { "BkTdFBUU", Words::tr("Soft pastel colors") },
                { "EpQFjzrQ", Words::tr("Fantasy light, with colored lamps") },
                { "a8nz2nHG", Words::tr("Looks like an old computer") },
                { "yhXP52S3", Words::tr("Looks like an old VHS tape") },
                { "6uJCfiCH", Words::tr("Dark and foggy, for horror") } } },
        };
    }
    if (type == QLatin1String("resourcepack")) {
        return {
            { "same-but-new", Words::tr("Vanilla-style textures"), Words::tr("Packs that keep the vanilla look and improve it."), by, {}, {}, shot("PUUpX2qq/images/1f29ed42291ed5ae42b0720272e6ade1c39fc4f8.jpeg"),
              { { "rox3U8B6", Words::tr("The look of the Minecraft trailers") },
                { "4YkvO5Rp", Words::tr("A fresh pixel art style that still feels familiar") },
                { "Srw5RQ6k", Words::tr("Small changes that stay close to vanilla") },
                { "w0TnApzs", Words::tr("The vanilla look at twice the resolution") },
                { "PUUpX2qq", Words::tr("Very detailed textures") },
                { "8bf2GogI", Words::tr("Many small fixes to the vanilla textures") } } },
            { "alive", Words::tr("Better animations"), Words::tr("Better animations for animals, food and players."), by, {}, {}, shot("50dA9Sha/images/cf32ff80464b5282052968004bdf9423721fbc27.png"),
              { { "50dA9Sha", Words::tr("New animations for animals and monsters") },
                { "slufHzC2", Words::tr("New animations for players") },
                { "UoLAbzII", Words::tr("3D food with eating animations") },
                { "uBBepXuH", Words::tr("Animated items") },
                { "9pR04wDX", Words::tr("Better running, sneaking and falling animations") } } },
        };
    }
    if (type == QLatin1String("datapack")) {
        return {
            { "no-mods", Words::tr("World generation without mods"), Words::tr("New terrain and structures that also work on vanilla servers."), by, {}, {}, shot("aKCwCJlY/images/2dd55a0d1aeb2f6475e8c37dc739322f2edc76b3.jpeg"),
              { { "8oi3bsk5", Words::tr("Almost a hundred biomes") },
                { "aKCwCJlY", Words::tr("Quiet ruins with a story in them") },
                { "8Lw09aLb", Words::tr("Big new villages") },
                { "EEIwvQVo", Words::tr("Floating villages made of driftwood") },
                { "bZgeDzN8", Words::tr("A completely new End") },
                { "59ypHk8x", Words::tr("Cliffs, terraces and new biomes in the plain style") } } },
        };
    }
    return {};
}

}  // namespace Discovery::Front
