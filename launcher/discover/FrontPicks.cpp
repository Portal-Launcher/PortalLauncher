// SPDX-License-Identifier: GPL-3.0-only
#include "FrontPicks.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QVersionNumber>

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

// One that is part of the launcher, for a holiday or not.
Collection builtIn(const QString& id)
{
    for (const char* kind : { "modpack", "mod", "resourcepack", "shader", "datapack" }) {
        for (Collection one : ownCollections(QLatin1String(kind))) {
            if (one.id != id)
                continue;
            one.kind = QLatin1String(kind);
            return one;
        }
    }
    return {};
}

// The same for all of a collection. The service may have it from before or after this launcher, with a sentence that is
// not translated here: then the launcher's own words for the same thing are.
void inOurWords(Collection& one)
{
    const Collection mine = builtIn(one.id);
    // Whether anything is translated at all: in English the service's words are the ones to show.
    const QString test = QStringLiteral("Farming modpacks");
    const bool foreign = !mine.id.isEmpty() && ours(test) != test;
    const auto put = [foreign](QString& words, const QString& instead) {
        const QString said = ours(words);
        words = foreign && said == words && !instead.isEmpty() ? instead : said;
    };
    put(one.title, mine.title);
    put(one.text, mine.text);
    for (Pick& pick : one.items) {
        const auto same = std::find_if(mine.items.cbegin(), mine.items.cend(), [&pick](const Pick& own) { return own.key == pick.key; });
        put(pick.line, same == mine.items.cend() ? QString() : same->line);
    }
}

// The week this day is in. The one after it comes along on its last day, for whoever's Monday begins sooner.
QJsonObject weekOf(const QJsonObject& document, const QDate& day)
{
    const QJsonObject next = document.value(QStringLiteral("next")).toObject();
    const QDate from = QDate::fromString(next.value(QStringLiteral("from")).toString(), Qt::ISODate);
    return from.isValid() && day >= from ? next : document.value(QStringLiteral("week")).toObject();
}

// What is for Christmas is there on December 25 alone, and what is for winter from the day after to January 3, as the
// service has them. The highlighted one of the day; empty for the rest of the year.
QString holidayStar(const QDate& day)
{
    if (day.month() == 12 && day.day() == 25)
        return QStringLiteral("xmas-mods");
    return (day.month() == 12 && day.day() > 25) || (day.month() == 1 && day.day() <= 3) ? QStringLiteral("xmas-winter") : QString();
}

bool isForHolidays(const QString& id)
{
    return id.startsWith(QLatin1String("xmas-")) || id.startsWith(QLatin1String("winter-"));
}

bool isForChristmas(const QString& id)
{
    static const QStringList ids{ QStringLiteral("xmas-mods"), QStringLiteral("xmas-packs"), QStringLiteral("xmas-textures"), QStringLiteral("xmas-data") };
    return ids.contains(id);
}

// All of a holiday's collections, whatever they are for: the highlighted one, then those for this page.
QList<Collection> holidayCollections(const QString& type, const QString& star)
{
    QList<Collection> out;
    QStringList kinds{ type };
    for (const char* kind : { "modpack", "mod", "resourcepack", "shader", "datapack" }) {
        if (type != QLatin1String(kind))
            kinds.append(QLatin1String(kind));
    }
    for (const QString& kind : std::as_const(kinds)) {
        for (Collection one : ownCollections(kind)) {
            if (!isForHolidays(one.id) || isForChristmas(one.id) != isForChristmas(star))
                continue;
            one.kind = kind;
            one.by = QStringLiteral("ZambieD");
            one.byId = QStringLiteral("0a096e2acdd74737aaeefde876360886");
            one.byStaff = true;
            out.insert(one.id == star ? 0 : out.size(), one);
        }
    }
    return out;
}

// What Christmas and the days after it are called, here and by the service.
const char* const christmasWords[] = { QT_TRANSLATE_NOOP("Discovery::Front", "Happy holidays"), QT_TRANSLATE_NOOP("Discovery::Front", "ZambieD's picks for today") };
const char* const winterWords[] = { QT_TRANSLATE_NOOP("Discovery::Front", "ZambieD's winter picks"), QT_TRANSLATE_NOOP("Discovery::Front", "Until January 3") };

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

// The collections the document has for one kind that are out on this day. `named` gets the IDs of all of them: one that is
// not out hides the launcher's own of the same name too, which is how one is taken down.
QList<Collection> written(const QJsonObject& kind, const QDate& day, QStringList* named)
{
    QList<Collection> out;
    for (const QJsonValue& value : kind.value(QStringLiteral("collections")).toArray()) {
        const QJsonObject object = value.toObject();
        Collection one{ object.value(QStringLiteral("id")).toString(), object.value(QStringLiteral("title")).toString().left(80), object.value(QStringLiteral("text")).toString().left(400),
                        object.value(QStringLiteral("by")).toString().left(40), {}, {}, imageUrl(object.value(QStringLiteral("cover")).toString()), {} };
        if (one.id.isEmpty() || one.title.isEmpty())
            continue;
        named->append(one.id);
        if (!isOut(object, day))
            continue;
        for (const QJsonValue& item : object.value(QStringLiteral("items")).toArray()) {
            const Pick pick = pickFrom(item.toObject());
            if (!pick.key.isEmpty())
                one.items.append(pick);
        }
        out.append(one);
    }
    return out;
}

QStringList wordsOf(const QString& text)
{
    static const QRegularExpression between(QStringLiteral("[^\\p{L}\\p{N}]+"), QRegularExpression::UseUnicodePropertiesOption);
    return text.toLower().split(between, Qt::SkipEmptyParts);
}

// Whether something in `text` begins with this word. Chinese and Japanese have no spaces, so there it only has to be in it.
bool begins(const QString& text, const QString& word)
{
    if (word.at(0).unicode() >= 0x2e80)
        return text.toLower().contains(word);
    const QStringList words = wordsOf(text);
    return std::any_of(words.cbegin(), words.cend(), [&word](const QString& one) { return one.startsWith(word); });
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
        // The weeks Portal planned itself come in the reader's language too; anybody's own words are not found and stay.
        out.weekTitle = ours(week.value(QStringLiteral("title")).toString().left(80));
        out.weekText = ours(week.value(QStringLiteral("text")).toString().left(400));
    }
    QStringList named;
    if (!out.weekly)
        out.collections = written(kind, day, &named);
    // The page has room for three. Another one leads each day, so all of them have their turn.
    QList<Collection> own = out.weekly ? QList<Collection>() : ownCollections(type);
    if (const QString holiday = holidayStar(day); !own.isEmpty() && !holiday.isEmpty()) {
        // Christmas and winter have the page to themselves.
        const auto& words = isForChristmas(holiday) ? christmasWords : winterWords;
        own = holidayCollections(type, holiday);
        out.weekTitle = ours(QString::fromLatin1(words[0]));
        out.weekText = ours(QString::fromLatin1(words[1]));
    } else {
        own.removeIf([](const Collection& one) { return isForHolidays(one.id); });
        if (!own.isEmpty())
            std::rotate(own.begin(), own.begin() + day.toJulianDay() % own.size(), own.end());
    }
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
    if (one.byId.isEmpty())
        one.by = QStringLiteral("Portal");
    for (const QJsonValue& item : object.value(QStringLiteral("items")).toArray()) {
        const Pick pick = pickFrom(item.toObject());
        if (!pick.key.isEmpty())
            one.items.append(pick);
    }
    // Those for Christmas and winter have a maker, and are part of the launcher too.
    if (one.byId.isEmpty() || isForHolidays(one.id))
        inOurWords(one);
    return one;
}

QList<Collection> standingCollections(const QString& type, const QJsonObject& document, const QDate& day)
{
    QStringList named;
    QList<Collection> out = written(document.value(QStringLiteral("kinds")).toObject().value(type).toObject(), day, &named);
    for (const Collection& one : ownCollections(type)) {
        if (!isForHolidays(one.id) && !named.contains(one.id))
            out.append(one);
    }
    return out;
}

Collection ownCollection(const QString& id)
{
    return isForHolidays(id) ? Collection{} : builtIn(id);
}

bool names(const QJsonObject& document, const QString& id)
{
    const QJsonObject kinds = document.value(QStringLiteral("kinds")).toObject();
    for (const QJsonValue& kind : kinds) {
        for (const QJsonValue& one : kind.toObject().value(QStringLiteral("collections")).toArray()) {
            if (one.toObject().value(QStringLiteral("id")).toString() == id)
                return true;
        }
    }
    return false;
}

QString pictureOf(const QString& key)
{
    static const QHash<QString, QString> better{ { QStringLiteral("6HvKwSky"), shot("6HvKwSky/images/7811b43e81618b05220b9194d4f9e2acea60bed7_350.webp") },
                                                 { QStringLiteral("atxUWJdN"), shot("atxUWJdN/images/246aa4540e066ddd06add202a5db7a2fb59286cc_350.webp") } };
    return better.value(key);
}

Facts factsOf(const Collection& one, const QList<QVariantMap>& hits)
{
    // Those that say "one at a time" in their text. The cover of some would lose what it shows when it is cut narrow.
    static const QSet<QString> alone{ QStringLiteral("same-but-new"), QStringLiteral("fantasy"), QStringLiteral("for-shaders"), QStringLiteral("menus"),
                                      QStringLiteral("in-3d"), QStringLiteral("new-terrain"), QStringLiteral("challenges") };
    // Of these one of the first few is, and what comes after them goes along.
    static const QHash<QString, int> first{ { QStringLiteral("old-look"), 4 }, { QStringLiteral("xmas-textures"), 4 }, { QStringLiteral("winter-textures"), 3 } };
    static const QSet<QString> fresh{ QStringLiteral("no-mods"), QStringLiteral("new-terrain"), QStringLiteral("challenges") };
    static const QHash<QString, double> places{ { QStringLiteral("gears"), 0.78 } };
    const bool own = one.byId.isEmpty() || isForHolidays(one.id);
    int mods = 0, shaders = 0, others = 0;
    for (const QVariantMap& hit : hits) {
        const QString type = hit.value(QStringLiteral("type")).toString();
        (type == QLatin1String("mod") ? mods : type == QLatin1String("shader") ? shaders : others)++;
    }
    Facts out;
    out.single = shaders > mods + others || (own && alone.contains(one.id));
    if (out.single) {
        out.oneOf = static_cast<int>(hits.size());
    } else if (own) {
        // Some of them may be gone from their site.
        for (int i = 0; i < first.value(one.id) && i < one.items.size(); i++) {
            const QString& key = one.items.at(i).key;
            out.oneOf += std::any_of(hits.cbegin(), hits.cend(), [&key](const QVariantMap& hit) { return hit.value(QStringLiteral("id")).toString() == key; }) ? 1 : 0;
        }
    }
    out.newWorld = own && fresh.contains(one.id);
    out.focus = own ? places.value(one.id, 0.5) : 0.5;
    if (own && mods > shaders + others) {
        out.game = QStringLiteral("1.21.1");
        out.loader = QStringLiteral("neoforge");
        return out;
    }
    // The newest release most of them are there for, with one loader where one of them needs any.
    static const QRegularExpression release(QStringLiteral("^\\d+(\\.\\d+)+$"));
    const QStringList loaders = mods > 0 ? QStringList{ QStringLiteral("fabric"), QStringLiteral("neoforge"), QStringLiteral("forge"), QStringLiteral("quilt") } : QStringList{ QString() };
    int best = 0;
    for (const QString& loader : loaders) {
        QHash<QString, int> fits;
        for (const QVariantMap& hit : hits) {
            const QString type = hit.value(QStringLiteral("type")).toString();
            if (type == QLatin1String("modpack") || (type == QLatin1String("mod") && !hit.value(QStringLiteral("loaders")).toStringList().contains(loader)))
                continue;
            for (const QString& version : hit.value(QStringLiteral("gameVersions")).toStringList()) {
                if (release.match(version).hasMatch())
                    fits[version]++;
            }
        }
        for (auto it = fits.cbegin(); it != fits.cend(); ++it) {
            if (it.value() < best || (it.value() == best && QVersionNumber::fromString(it.key()) <= QVersionNumber::fromString(out.game)))
                continue;
            best = it.value();
            out.game = it.key();
            out.loader = loader;
        }
    }
    // A shader needs Iris, and Iris needs a loader.
    if (out.loader.isEmpty() && shaders > 0 && !out.game.isEmpty())
        out.loader = QStringLiteral("fabric");
    return out;
}

bool answers(const Collection& one, const QString& typed)
{
    const QStringList words = wordsOf(typed);
    if (words.isEmpty() || std::all_of(words.cbegin(), words.cend(), [](const QString& word) { return word.size() < (word.at(0).unicode() >= 0x2e80 ? 2 : 3); }))
        return false;
    bool named = false;
    for (const QString& word : words) {
        const bool here = begins(one.title, word);
        if (!here && !begins(one.text, word))
            return false;
        named = named || here;
    }
    return named;
}

QList<Collection> ownCollections(const QString& type)
{
    const QString by = QStringLiteral("Portal");
    if (type == QLatin1String("modpack")) {
        return {
            { "slow-days", Words::tr("Farming modpacks"), Words::tr("Grow crops, cook and keep animals at your own speed."), by, {}, {}, shot("FpghCeHO/images/1e8b7646ab69c2fdc72a5b9eed4781d58e9af459.png"),
              { { "6HvKwSky", Words::tr("Hundreds of quests about farming, cooking and building") },
                { "FpghCeHO", Words::tr("Like Stardew Valley. Asks for a few extra mods at first start") },
                { "TDM3I9Mu", Words::tr("Crops follow the seasons, and there is countryside to explore") },
                { "pbF84hgG", Words::tr("Slower progress, with adventures between harvests") },
                { "PednYg8E", Words::tr("The mods from Sniff's 100 days on a farm video") } } },
            { "one-story", Words::tr("Adventure modpacks"), Words::tr("Big worlds with quests, bosses and gear to earn."), by, {}, {}, shot("BbqhcIra/images/d7f719fc986c3e9b5b372e347ed665d067403073.jpeg"),
              { { "EGs3lC8D", Words::tr("A fantasy RPG with its own story and talent tree") },
                { "i4XHCd7Q", Words::tr("Start with flint tools in a realistic medieval world") },
                { "MdznSbKA", Words::tr("Follow quests through huge landscapes") },
                { "BbqhcIra", Words::tr("More than 250 quests, with dragons and new bosses") },
                { "MQkboJhx", Words::tr("Tame and ride dragons, like in How to Train Your Dragon") },
                { "cad6ZNtm", Words::tr("Magic dimensions, and a kingdom of your own to build") },
                { "shFhR8Vx", Words::tr("More than 280 mods with new bosses, dungeons and quests") },
                { "QEDE8kRs", Words::tr("A longer early game with bronze and steel, and no villagers") } } },
            { "gears", Words::tr("Create modpacks"), Words::tr("Machines, trains and factories built with the Create mod."), by, {}, {}, shot("RzJa7l5M/images/a41c78408596215a1b753a4b1af2743bbab6ddc5.png"),
              { { "t1tOiUHZ", Words::tr("Vanilla with Create added, and an easy place to start") },
                { "TK1lQFH6", Words::tr("Create with more of the world to explore") },
                { "rs3WgJvM", Words::tr("From Shalz's video series, with trains and airships") },
                { "W1wVOCsg", Words::tr("Live on a train while the tracks appear ahead of you") },
                { "RzJa7l5M", Words::tr("Relaxed Create building in the snow") },
                { "bMs2ZGmU", Words::tr("Automation on a small, dead planet") } } },
            { "lights-off", Words::tr("Horror modpacks"), Words::tr("Made to scare you, alone or with friends."), by, {}, {}, shot("5rDdTb9b/images/0ca7c500e388ab227af3c7e2864c853a5469bb18.png"),
              { { "KRCZSt8F", Words::tr("A horror story in chapters, with quests") },
                { "KHwMgdkE", Words::tr("Explore the Backrooms with a flashlight and voice chat") },
                { "59qxFo3W", Words::tr("A difficult campaign made for co-op") },
                { "5rDdTb9b", Words::tr("The Cave Dweller, the Man from the Fog and Herobrine") },
                { "uPkIzDYf", Words::tr("Famous horror mods, and guns to defend yourself") },
                { "mvnoIGxi", Words::tr("One-block survival with monsters around you") } } },
            { "still-minecraft", Words::tr("Vanilla, but better"), Words::tr("The Minecraft you know, with better looks and small new features."), by, {}, {}, shot("1ocGzRHv/images/60856cd3ea67a71b73b8ffa9b706c719836b861d.png"),
              { { "1ocGzRHv", Words::tr("Higher FPS, animated mobs and nicer menus") },
                { "39X4pv9r", Words::tr("More than 100 mods, with new biomes and jobs") },
                { "tVX2TBKb", Words::tr("Hand-picked mods that all fit the normal game") },
                { "lz3ryGPQ", Words::tr("More than 75 new biomes and no quest book") },
                { "EnFnYkUj", Words::tr("You can remove it later and keep playing your world") },
                { "gn8mHy13", Words::tr("New Minecraft that looks like the old beta") },
                { "ICQPO4fX", Words::tr("Smooth animations everywhere. Needs a good PC") } } },
            { "survival", Words::tr("Hard survival modpacks"), Words::tr("For players who find normal survival too easy."), by, {}, {}, shot("xlldJYiz/images/7bc84244c0079fccba1e2767dd6a0a89533e48f2.jpeg"),
              { { "R2PHNAyg", Words::tr("RLCraft remade for a newer Minecraft") },
                { "7zBMp9RO", Words::tr("Realistic survival with thirst, warmth and new combat") },
                { "xlldJYiz", Words::tr("Stay warm and fed in the wild of Alaska") },
                { "Y5UhUxAD", Words::tr("Crash on a desert planet with little water") },
                { "UeU522Qh", Words::tr("Zombies that learn to break and place blocks") },
                { "ougHSXcz", Words::tr("Survive in a world overrun by parasites") },
                { "aYYSB5Qo", Words::tr("Start on a raft in the middle of the ocean") },
                { "l9m9tuPN", Words::tr("Like Forge Labs' 100 days in a zombie apocalypse") } } },
            { "cobblemon", Words::tr("Cobblemon modpacks"), Words::tr("Catch, train and battle Pokémon in Minecraft."), by, {}, {}, shot("5FFgwNNP/images/43765359395bb8216a238d18c02a045106d7bad4.png"),
              { { "5FFgwNNP", Words::tr("The official pack, and the best one to start with") },
                { "Jkb29YJU", Words::tr("A full Pokémon adventure with all 1,025 of them") },
                { "Xa8qdzPz", Words::tr("Sail to new places as a Pokémon Ranger") },
                { "FgPj3nlF", Words::tr("Cobblemon and the Create mod in one pack") },
                { "Y5Ycp99C", Words::tr("Pokémon cities, gyms and more than 1,500 trainers") },
                { "cgxCkrbh", Words::tr("Farm with your Pokémon. Asks for a few extra mods at first start") },
                { "C9FChyZ3", Words::tr("Runs well on slower PCs") } } },
            { "fast-packs", Words::tr("Modpacks for more FPS"), Words::tr("Normal Minecraft that runs faster."), by, {}, {}, shot("1KVo5zza/images/138d3005f4a24798f172200d0c99aeec75f7e61c.png"),
              { { "1KVo5zza", Words::tr("The best known, and the one to start with") },
                { "ch7UHY2J", Words::tr("More FPS and a few useful extras") },
                { "BYN9yKrV", Words::tr("Only makes the game faster, and looks the same") },
                { "paoFU4Vl", Words::tr("A replacement for OptiFine with shaders, zoom and capes") },
                { "MNW3LUwK", Words::tr("Only the OptiFine features most players use") } } },
            { "tech-and-magic", Words::tr("Tech and magic modpacks"), Words::tr("Machines and spells, from light packs to very big ones."), by, {}, {}, shot("p87Jiw2q/images/ef6cc7e6467e5d4e61a34e773c54f1da9ef5632c.png"),
              { { "4BV47HRn", Words::tr("More than 270 mods, with quests, bosses and the Aether") },
                { "SfTr5hl1", Words::tr("More than 330 mods, with jobs and nine new dimensions") },
                { "p87Jiw2q", Words::tr("184 mods on Minecraft 1.7.10, and it runs on older PCs") },
                { "PmwWNPV6", Words::tr("Relaxed and light, with over 130 tech and magic mods") },
                { "2YgbLnog", Words::tr("More than 1,000 quests, and five planets to explore") },
                { "ItIhxk5J", Words::tr("Build with Create, then go to space with Ad Astra") },
                { "eqbP6Ycz", Words::tr("A cozy pack about Spectrum and Create, with its own quests") } } },
            { "xmas-packs", Words::tr("Christmas modpacks"), Words::tr("Snowy worlds with holiday decorations."), by, {}, {}, shot("6ekak1Su/images/b4eae036e4b73a7046a8ecf60f268017e3dedac4.png"),
              { { "Sxz6jXVF", Words::tr("A snowy world with holiday decorations everywhere") },
                { "knlS3mwQ", Words::tr("Relaxed winter survival with a little Christmas") },
                { "En9BqjIO", Words::tr("Sleds, snow and holiday decorations") },
                { "6ekak1Su", Words::tr("Lots of decorations in a world full of snow") } } },
            { "winter-packs", Words::tr("Winter modpacks"), Words::tr("Quiet snowy worlds, and hard winters to survive."), by, {}, {}, shot("En9BqjIO/images/4d460d66a3095b013f8c9f0ed8364351eb806e5d.png"),
              { { "En9BqjIO", Words::tr("Sleds, snow and quiet building") },
                { "bwm9wBOK", Words::tr("Your train crashes in Siberia. Stay warm") },
                { "2DkXelqF", Words::tr("Find shelter before the storms come") },
                { "xwDvlaZl", Words::tr("Hard winter survival, with animals that attack") },
                { "YZ19RdHE", Words::tr("Survive in a ruined world of extreme heat and cold") },
                { "5Rf6PLOA", Words::tr("Zombies that don't mind the cold") } } },
        };
    }
    if (type == QLatin1String("mod")) {
        return {
            { "bigger-world", Words::tr("Better world generation"), Words::tr("New land, villages and ruins to explore."), by, {}, {}, shot("DjLobEOy/images/4e0b8fdebdb83384c96b56bc2cfd05e39d4bd3e7.png"),
              { { "8oi3bsk5", Words::tr("Almost 100 new biomes made with vanilla blocks") },
                { "lWDHr9jE", Words::tr("Huge mountains and deep oceans, with Terralith support") },
                { "uCdwusMi", Words::tr("See the land from much farther away") },
                { "tpehi7ww", Words::tr("Dungeons, taverns and other places to find") },
                { "DjLobEOy", Words::tr("New villages, pillager outposts and ships") },
                { "aKCwCJlY", Words::tr("Quiet ruins with small stories in them") },
                { "HjmxVlSr", Words::tr("Replaces mineshafts with much better ones") },
                { "Ht4BfYp6", Words::tr("Bridges that cross rivers in the wild") },
                { "LPjGiSO4", Words::tr("Turns the End into strange alien land") },
                { "wXiGiyGX", Words::tr("A Nether that is twice as tall") },
                { "JtifUr64", Words::tr("Shows the name of each biome you enter") } } },
            { "dungeons", Words::tr("Dungeons and bosses"), Words::tr("Harder places to explore and better weapons for them. For NeoForge 1.21.1."), by, {}, {}, shot("BFbX9xcm/images/8ab59f2868b4c112b7a75dd0a813aab70a15d055.png"),
              { { "46KJle7n", Words::tr("Hard dungeons with big boss fights") },
                { "8DfbfASn", Words::tr("Huge buildings full of enemies and loot") },
                { "o1C1Dkj5", Words::tr("Bigger dungeons instead of small spawner rooms") },
                { "q2bV1Tm1", Words::tr("Five bosses, each with its own arena") },
                { "BFbX9xcm", Words::tr("Strange creatures and a few bosses") },
                { "5sy6g3kz", Words::tr("Better sword fighting, with attack animations") },
                { "bK3Ubu9p", Words::tr("Katanas, spears, glaives and other weapons") },
                { "P0Mu4wcQ", Words::tr("Treasures that give you special abilities") },
                { "Z2mXHnxP", Words::tr("Bigger Nether fortresses") },
                { "kidLKymU", Words::tr("Strongholds with more rooms to search") } } },
            { "at-home", Words::tr("Furniture and decoration"), Words::tr("Everything you need to finish a house. For NeoForge 1.21.1."), by, {}, {}, shot("pJmCFF0p/images/9833fbfd94ff08f757ad046dac1cdd9757dec3a0.png"),
              { { "pJmCFF0p", Words::tr("More than 250 pieces of furniture") },
                { "fFEIiSDQ", Words::tr("Jars, signposts, weather vanes and much more") },
                { "dtWC90iB", Words::tr("Wardrobes, desks, couches and kitchen counters") },
                { "BAscRYKm", Words::tr("Many new versions of the blocks you build with") },
                { "C7I0BCni", Words::tr("Windows, blinds and curtains") },
                { "B8jaH3P1", Words::tr("Proper roofs in many materials") },
                { "6txNkua3", Words::tr("Hang up your own pictures as paintings") },
                { "6iTJugQR", Words::tr("Improves lanterns, cauldrons and other vanilla blocks") },
                { "hB899VmG", Words::tr("Take photos with a camera and hang them up") } } },
            { "kitchen", Words::tr("Farming and cooking"), Words::tr("Built around Farmer's Delight, with add-ons for it. For NeoForge 1.21.1."), by, {}, {}, shot("LTTvOp5L/images/0cb63c76f8e9629cb750061f2a933518f64867c8.png"),
              { { "R2OftAxM", Words::tr("A kitchen, new crops and proper meals") },
                { "znHQQtuU", Words::tr("More meals and more kinds of knives") },
                { "foa4fGIH", Words::tr("New crops, and food to make with them") },
                { "DGiq4ZSW", Words::tr("Seafood meals from ocean creatures") },
                { "LTTvOp5L", Words::tr("Cabinets and shelves for the kitchen") },
                { "pvcsfne4", Words::tr("Villagers who work as cooks") },
                { "e0bNACJD", Words::tr("Seasons that change how crops grow") },
                { "Cnejf5xM", Words::tr("Right-click a crop to harvest and replant it") },
                { "die1AF7i", Words::tr("More than 100 new fish and better fishing") } } },
            { "create-mods", Words::tr("Create and its add-ons"), Words::tr("Create with add-ons that are worth having. For NeoForge 1.21.1."), by, {}, {}, shot("oWaK0Q19/images/b0f37794880f9da33cb27db1f8782ef40a6611df.png"),
              { { "LNytGWDc", Words::tr("The mod itself: moving machines made of gears and belts") },
                { "oWaK0Q19", Words::tr("Build airships, planes and cars that really move") },
                { "ResbpANg", Words::tr("Drill for ore with your machines") },
                { "Vg5TIO6d", Words::tr("Extra parts you often wish Create had") },
                { "kU1G12Nn", Words::tr("Adds electricity and connects Create to other mods") },
                { "JWGBpFUP", Words::tr("Automatic enchanting with your machines") },
                { "sMvUb4Rb", Words::tr("Lamps, railings and other factory decoration") },
                { "r4Knci2k", Words::tr("Seats and furniture for trains and factories") },
                { "UT2M39wf", Words::tr("Slabs, steps and panels that copy any block") },
                { "UbFnAd4l", Words::tr("A jetpack made with Create") } } },
            { "technology", Words::tr("Machines and automation"), Words::tr("Factories, power and storage that sorts itself. For NeoForge 1.21.1."), by, {}, {}, shot("3ufwT9JF/images/73a9eb7c59f84a0689bacf8874b84b625f2c161d.png"),
              { { "Ce6I4WUE", Words::tr("Machines that get more metal out of every ore") },
                { "XxWD5pD3", Words::tr("Keep all your items in one searchable network") },
                { "tIm2nV03", Words::tr("Big machines, power lines and windmills") },
                { "3ufwT9JF", Words::tr("Build a rocket and fly to other planets") },
                { "hMlaZH8f", Words::tr("Chests and barrels with upgrades that sort items") },
                { "yPlaLxD1", Words::tr("Furnaces that get faster with each upgrade") },
                { "gu7yAYhd", Words::tr("Computers and robots that you program") },
                { "edU0NbZZ", Words::tr("Hammers that mine a whole wall at once") } } },
            { "sound-and-air", Words::tr("Better sounds and weather"), Words::tr("Makes the world feel more alive and changes nothing else. For NeoForge 1.21.1."), by, {}, {}, shot("gPCdW0Wr/images/356029a0a199dc059384dd30982769925a2b28ec.png"),
              { { "fM515JnW", Words::tr("Wind, birds and other sounds for each biome") },
                { "qyVF9oeo", Words::tr("Caves echo and walls block sound") },
                { "nrikgvxm", Words::tr("Better rain, snow and sandstorms") },
                { "4q8UOK1d", Words::tr("Many small effects you notice while playing") },
                { "2JAUNCL4", Words::tr("Leaves fall from the trees") },
                { "JIEwmDVI", Words::tr("Footsteps that match the ground you walk on") },
                { "gPCdW0Wr", Words::tr("Bubbles float up and pop") } } },
            { "company", Words::tr("More animals and mobs"), Words::tr("New animals to find and better versions of old mobs. For NeoForge 1.21.1."), by, {}, {}, shot("F8BQNPWX/images/5cf9a1c39d047fc844aa487e58dd15a503addecc.png"),
              { { "F8BQNPWX", Words::tr("47 real animals, from deer to elephants") },
                { "Yd4wb5wZ", Words::tr("Otters, red pandas and other small animals") },
                { "HH4FjUqN", Words::tr("Fish and other life for empty oceans") },
                { "BOCJKD49", Words::tr("Mobs that lost the official votes, and a few others") },
                { "8YcE8y4T", Words::tr("Frog people who play music in swamp villages") },
                { "MI1LWe93", Words::tr("A different creeper for each biome") },
                { "Lq6ojcWv", Words::tr("More than 20 new kinds of endermen") },
                { "qEYs2G9A", Words::tr("Nine new golems with their own abilities") },
                { "bRFWnJ87", Words::tr("A trough that feeds your animals for you") } } },
            { "magic", Words::tr("Magic mods"), Words::tr("Spells, rituals and magical dimensions. For NeoForge 1.21.1."), by, {}, {}, shot("XvcfUGfB/images/1ae02b0df79edad8e5d81fe2eed0459e6d4e7b6f.png"),
              { { "s4OWxYQQ", Words::tr("Classic RPG spells you find and cast from books") },
                { "TKB6INcv", Words::tr("Design your own spells and automate with magic") },
                { "sbJh4AZw", Words::tr("Summon spirits that work for you") },
                { "YhmgMVyu", Words::tr("The classic dimension of floating islands") },
                { "XvcfUGfB", Words::tr("A dark dimension lit by stars, with bosses") },
                { "jVZ0F1wn", Words::tr("Become a vampire, or hunt them") },
                { "ePv85y52", Words::tr("Choose the enchantments you want") },
                { "UVtY3ZAC", Words::tr("Explains what every enchantment does") } } },
            { "friends", Words::tr("Mods to play with friends"), Words::tr("Good for a shared world or a small server. For NeoForge 1.21.1."), by, {}, {}, shot("9dzLWnmZ/images/1fbd0450d3af184b5e686af821224180f314ae58.png"),
              { { "qANg5Jrr", Words::tr("Let friends join your world without a server") },
                { "9eGKb6K1", Words::tr("Talk to players who are near you") },
                { "LOpKHB2A", Words::tr("Teleport between waystones you have found") },
                { "pZ2wrerK", Words::tr("Wave, dance and make your own emotes") },
                { "9dzLWnmZ", Words::tr("Take pictures and show them to each other") },
                { "TaSmHw8V", Words::tr("Play songs on real instruments") },
                { "joEfVgkn", Words::tr("Pick up and carry chests and animals") },
                { "WrpuIfhw", Words::tr("Your items stay with your body when you die") },
                { "Wb5oqrBJ", Words::tr("Shows who is talking in chat by their face") },
                { "dw7LChq9", Words::tr("Pat your pets and your friends") } } },
            { "handy", Words::tr("Useful everyday mods"), Words::tr("Maps, recipes and faster sorting for any world."), by, {}, {}, shot("u6dRKJwZ/images/f281af132332942e0739d557d6608e9263273fbb.jpeg"),
              { { "u6dRKJwZ", Words::tr("Look up the recipe for anything") },
                { "nvQzSEkH", Words::tr("Shows the name of what you look at") },
                { "1bokaNcj", Words::tr("A minimap in the corner of your screen") },
                { "NcUtCpym", Words::tr("A full map of everywhere you have been") },
                { "aC3cM3Vq", Words::tr("Move items around faster with the mouse") },
                { "O7RBXm3n", Words::tr("Sorts your inventory and chests") },
                { "2M01OLQq", Words::tr("See inside a shulker box without placing it") },
                { "EsAfCjCV", Words::tr("Shows how much hunger each food restores") },
                { "8shC1gFX", Words::tr("A cleaner F3 screen you can customize") },
                { "xv94TkTM", Words::tr("Search your controls and find duplicate keys") } } },
            { "faster", Words::tr("Mods for more FPS"), Words::tr("Put these in any instance to make it run better."), by, {}, {}, shot("uCdwusMi/images/8a194aa0cdd60a695550eb53110a6f61d880db57.jpeg"),
              { { "AANobbMI", Words::tr("Draws the world much faster") },
                { "gvQqBUqZ", Words::tr("Speeds up mobs, physics and the rest of the game") },
                { "uXXizFIs", Words::tr("Uses less memory") },
                { "nmDcB62a", Words::tr("Loads faster, uses less memory and fixes bugs") },
                { "NNAgCjsB", Words::tr("Skips drawing things you can't see") },
                { "5ZwdcRci", Words::tr("Draws menus, text and items faster") },
                { "51shyZVL", Words::tr("Skips hidden sides of leaves and other blocks") },
                { "g96Z4WVZ", Words::tr("Many small speedups that add up") },
                { "LQ3K71Q1", Words::tr("Saves power while you're in another window") },
                { "Wnxd13zP", Words::tr("Joins XP orbs together so they don't cause lag") } } },
            { "travel", Words::tr("Travel and camping"), Words::tr("More ways to get around and sleep outside. For NeoForge 1.21.1."), by, {}, {}, shot("9qdTHi0q/images/06c89b2f7e801a2f874c20d083d37bed6f7ab8bd.png"),
              { { "rGWEHQrP", Words::tr("Sailing ships with cannons") },
                { "x3HZvrj6", Words::tr("Simple aircraft you can build and fly") },
                { "9qdTHi0q", Words::tr("More planes for Immersive Aircraft") },
                { "rlloIFEV", Words::tr("A backpack with tanks, tools and upgrades") },
                { "esqWA0aQ", Words::tr("Glide down from high places") },
                { "uJXTNuf0", Words::tr("Tents, grills and other things for a camp") },
                { "fPetb5Kh", Words::tr("A compass that finds any biome") },
                { "RV1qfVQ8", Words::tr("A compass that finds any structure") },
                { "6FtRfnLg", Words::tr("Fly an elytra like a real plane") },
                { "BdKIyOLe", Words::tr("See what you're holding while you row") } } },
            { "gems", Words::tr("Small mods worth trying"), Words::tr("Good mods that few players know yet. For NeoForge 1.21.1."), by, {}, {}, shot("iwLuXny2/images/1a14b336e7d5939e3f2f2136a95d0cd70f91b92f.png"),
              { { "iwLuXny2", Words::tr("Run your own cafe or restaurant") },
                { "h2jXvxNR", Words::tr("Lots of new fish, and a better way to catch them") },
                { "bINSbhYK", Words::tr("Send letters and packages by pigeon") },
                { "74oZhrEe", Words::tr("Paths appear where you walk often") },
                { "kwpTgbCk", Words::tr("A map that looks like a small model of your world") },
                { "Iawrz1d2", Words::tr("Leaf piles you can wade through and rake") },
                { "WpXfePbg", Words::tr("Many new birds for your world") },
                { "XlUm5I57", Words::tr("Bond with your horse and breed better ones") },
                { "Q5xngUCT", Words::tr("Clothes you can design yourself") },
                { "V3QHTHDA", Words::tr("High-five your friends. The strongest ones break blocks") } } },
            { "cobblemon-mods", Words::tr("Cobblemon and its add-ons"), Words::tr("Catch Pokémon, then add raids, breeding and more trainers. For Minecraft 1.21.1."), by, {}, {}, shot("MdwFAVRL/images/2872cd4d6d0a7dfa419e247a8e9e9b94d1d8e3e8.png"),
              { { "MdwFAVRL", Words::tr("The mod itself: over 800 Pokémon to catch and battle") },
                { "SszvX85I", Words::tr("Adds more than 90 Mega Evolutions, and Z-Moves") },
                { "bI8Nt3uA", Words::tr("Tells you which Pokémon can appear where you are") },
                { "lRwTUnD7", Words::tr("More than 1,500 trainers to battle around the world") },
                { "ItmVb4zY", Words::tr("Breed Pokémon in a pasture and wait for an egg") },
                { "AXY1OO9m", Words::tr("Furniture for every room, with Pokémon chairs and statues") },
                { "m6RyHSbV", Words::tr("Look for legendary Pokémon instead of waiting for them") },
                { "GebWh45l", Words::tr("Fight strong raid Pokémon together with your friends") },
                { "cTdIg5HZ", Words::tr("Wild Pokémon fight back or run, and yours defend you") },
                { "s7N7AsqL", Words::tr("Earn money in battles and spend it at merchants") },
                { "LBl4Qguc", Words::tr("Your team also gets XP when you catch a Pokémon") } } },
            { "animations", Words::tr("Better animations and visuals"), Words::tr("Better movement and small effects for players, mobs and blocks."), by, {}, {}, shot("zrzYrlm0/images/f4f6e44a35b78d74b63044eb07bf14ae6bd9bedf.png"),
              { { "MPCX6s5C", Words::tr("See players eat, drink and read their maps") },
                { "zV5r3pPn", Words::tr("Gives hats and jackets on player skins real depth") },
                { "Xy8aRQKS", Words::tr("Blocks crumble into pieces, and mobs fall like ragdolls") },
                { "H5XMjpHi", Words::tr("See your own body when you look down") },
                { "yBW8D80W", Words::tr("A torch in your hand lights up the dark") },
                { "kYuIpRLv", Words::tr("Capes that bend and sway as you move") },
                { "IAzUFvS6", Words::tr("Doors, levers and lanterns move smoothly") },
                { "zrzYrlm0", Words::tr("Zombies and other mobs dig out of the ground") },
                { "m0oRwcZx", Words::tr("The camera tilts as you run, turn and jump") },
                { "kfqD1JRw", Words::tr("Shows what lies on a crafting table, and keeps it there") },
                { "XYnKrsxH", Words::tr("Small particles around items in your inventory") } } },
            { "xmas-mods", Words::tr("Christmas mods"), Words::tr("Trees, lights, presents and holiday food. For NeoForge 1.21.1."), by, {}, {}, shot("7COzXwtc/images/34fa72f7630edcbc0984d73eb36c56eb80ef5974.png"),
              { { "rH20L2Lp", Words::tr("More than 250 decorations, from trees to garlands") },
                { "UiFDlI7w", Words::tr("Ride a sled, or let your wolves pull it") },
                { "7COzXwtc", Words::tr("Build snowmen that help you, and fight a snowman boss") },
                { "AsUUCoXX", Words::tr("Bake gingerbread and make Christmas tea") },
                { "93UfVKfq", Words::tr("Wrap presents for your friends with Create machines") },
                { "vks2kfb2", Words::tr("Giant Christmas trees in the snow, with small gifts inside") },
                { "R2OftAxM", Words::tr("The kitchen that the holiday food is made in") } } },
            { "xmas-winter", Words::tr("Winter mods"), Words::tr("Deep snow, cold nights and northern lights. For NeoForge 1.21.1."), by, {}, {}, shot("5M97aUS6/images/a4f4de22f38f3bb1c6423e6c3343a7bda80a1e95.png"),
              { { "iJNje1E8", Words::tr("Snow piles up and covers stairs, slabs and fences") },
                { "atxUWJdN", Words::tr("Northern lights over cold places, and tools made from them") },
                { "cDeqYJrP", Words::tr("Snowflakes in the air and frost on windows") },
                { "Q3vyMuj2", Words::tr("Snow under the trees too") },
                { "5M97aUS6", Words::tr("Snow golems with new faces, hats and abilities") },
                { "uXhSmPjd", Words::tr("Dress warmly, or you freeze") },
                { "dxqKAraL", Words::tr("Small tents in the snow, with loot inside") },
                { "l0h5MtkA", Words::tr("New cold biomes, plants and enemies") },
                { "dC08F5P8", Words::tr("Snow leopards you can tame") },
                { "ETKe9DNz", Words::tr("Freeze mobs with a snowball") },
                { "R2OftAxM", Words::tr("The kitchen that the holiday food is made in") },
                { "7IxJ2L3l", Words::tr("Food and decorations for Japanese New Year") } } },
        };
    }
    if (type == QLatin1String("shader")) {
        return {
            { "all-round", Words::tr("Best shaders to start with"), Words::tr("Popular shaders that look good everywhere. Install Iris, then use one shader at a time."), by, {}, {}, shot("R6NEzAwj/images/633d43e76597db2a2e07e40777dd8b60f37136b1.png"),
              { { "HVnmMxH1", Words::tr("Keeps the Minecraft style, with great light and water") },
                { "R6NEzAwj", Words::tr("The same shader with a more realistic look") },
                { "Q1vvjJYV", Words::tr("Bright and colorful, and a favorite for years") },
                { "lLqFfGNs", Words::tr("Soft, natural light and beautiful skies") },
                { "EpQFjzrQ", Words::tr("Fantasy colors, with lamps that cast colored light") },
                { "ZvMtQlho", Words::tr("A different mood for every place and weather") },
                { "LMIZZNxZ", Words::tr("Like the Super Duper Graphics Pack that never came out") },
                { "YL57xq9U", Words::tr("The mod that loads all of these"), "mod" } } },
            { "light-touch", Words::tr("Shaders for slower PCs"), Words::tr("Shadows and better light without losing too much FPS. Use one at a time."), by, {}, {}, shot("izsIPI7a/images/74ba2f7928155d65f601f60cec903979e39588b8.jpeg"),
              { { "izsIPI7a", Words::tr("Turn each effect on or off to fit your PC") },
                { "UaS8ROxa", Words::tr("Very light, and still has shadows and reflections") },
                { "Q6RQF9Oa", Words::tr("Made for speed, with higher settings if you want them") },
                { "LTvf5Tji", Words::tr("A fancier version of MakeUp that is still fast") },
                { "2jvH1Rcl", Words::tr("Vanilla with shadows and reflections added") },
                { "McUqXQ0J", Words::tr("Colored light from torches and lamps") },
                { "DoODk4HD", Words::tr("Improves the vanilla look instead of replacing it") },
                { "z8EjLYqN", Words::tr("A classic that runs on almost any PC") } } },
            { "moods", Words::tr("Shaders with a special style"), Words::tr("Make Minecraft look like a painting or an old video. Use one at a time."), by, {}, {}, shot("C8Sy7Xye/images/59d9a3fda10f806750b9c1ed041c691b73ab0545.jpeg"),
              { { "BUxf36AP", Words::tr("Looks painted, and runs well") },
                { "C8Sy7Xye", Words::tr("Brush strokes and drawn outlines") },
                { "BkTdFBUU", Words::tr("Soft pastel colors with several presets") },
                { "yhXP52S3", Words::tr("Looks like an old VHS tape") },
                { "jiOSfcba", Words::tr("Looks like a PlayStation 1 game") },
                { "a8nz2nHG", Words::tr("Line graphics like a computer from the 80s") } } },
            { "realistic", Words::tr("Realistic shaders"), Words::tr("The most lifelike light, water and skies. You need a good graphics card. Use one at a time."), by, {}, {}, shot("sclYVqbt/images/bb77f8d2c9e788455f2f944739038f106e136809.png"),
              { { "bvDpxd8c", Words::tr("High quality, with realistic light and clouds") },
                { "sclYVqbt", Words::tr("Realistic, with a good balance of looks and speed") },
                { "Y8161YLz", Words::tr("Realistic with a style of its own, up to 1.21.4") },
                { "frac8sks", Words::tr("Warm, foggy and a bit dreamy") },
                { "by2i3tnt", Words::tr("Looks like video from a body camera") },
                { "kmwfVOoi", Words::tr("Every torch and lamp casts sharp, colored shadows, up to 1.21.10") } } },
            { "dark", Words::tr("Horror shaders"), Words::tr("Fog and darkness for horror packs and scary maps. Use one at a time."), by, {}, {}, shot("6uJCfiCH/images/4207cac0d317adb4877531e6fd7641d016798524.png"),
              { { "6uJCfiCH", Words::tr("A spooky version of Complementary") },
                { "EQWX2WiO", Words::tr("The shader made for the Fear Nightfall modpack") },
                { "iHC8BZn4", Words::tr("A newer shader by the maker of Insanity") },
                { "sAZ9WsJP", Words::tr("Thick fog that hides what is coming") },
                { "xJNabPID", Words::tr("Gives you a flashlight") },
                { "IGWHPfOD", Words::tr("Old beta Minecraft, but eerie") } } },
            { "vanilla-shaders", Words::tr("Shaders close to vanilla"), Words::tr("Better light and shadows, and it still looks like Minecraft. Use one at a time."), by, {}, {}, shot("EPsIYDj1/images/ebb49fd99867317ff309a25e8d643e9c6bfcad11.jpeg"),
              { { "l6Uqs2fS", Words::tr("Made to look like Vibrant Visuals from Bedrock") },
                { "BrRak9pu", Words::tr("Very light, and made for newer graphics cards") },
                { "MVFwE4xD", Words::tr("Colored shadows and waving leaves without much FPS loss") },
                { "EPsIYDj1", Words::tr("Soft shadows and thick vanilla-style clouds, up to 1.21.4") },
                { "BS9T99lD", Words::tr("Turn on shadows and colored light as you like, up to 1.21.4") },
                { "CiFGzRV9", Words::tr("Super Duper Vanilla with more settings") },
                { "7FjF4us6", Words::tr("Colored light and patches of drifting fog") } } },
            { "far-shaders", Words::tr("Shaders for Distant Horizons"), Words::tr("These also work on the far land that Distant Horizons shows. Use one at a time."), by, {}, {}, shot("Q6RQF9Oa/images/fa2dc46b8ce673a601142e4680b7630a62348166.jpeg"),
              { { "lLqFfGNs", Words::tr("Detailed clouds and a different sky every day") },
                { "1BZ68dI8", Words::tr("Vanilla, cartoon or fantasy style, and fast on low settings") },
                { "chKtnjkM", Words::tr("Close to vanilla, and you can turn each effect off") },
                { "Q6RQF9Oa", Words::tr("Gives the far land shadows too") },
                { "PgdT4v4a", Words::tr("Can show ocean past the edge of your view") },
                { "LypdYQ63", Words::tr("Complementary with a bluer sky and brighter blocks") },
                { "ch1yZBko", Words::tr("Runs well even on laptops more than five years old") },
                { "uCdwusMi", Words::tr("The mod itself, which shows land from much farther away"), "mod" } } },
            { "fantasy-shaders", Words::tr("Fantasy shaders"), Words::tr("Bright colors and dreamy skies. Use one at a time."), by, {}, {}, shot("w8N6pbsN/images/c0f9d57d55d785608f848f8cc54d4d8715808709.jpeg"),
              { { "RphJSnEs", Words::tr("Many effects to switch on, like shooting stars and planets") },
                { "iZBu2k8u", Words::tr("Falling leaves, birds and wind that moves the grass") },
                { "68DAChCV", Words::tr("Fresh, soft colors like a day in spring") },
                { "PYhc7nNa", Words::tr("Half natural and half fantasy, up to 1.21.7") },
                { "w8N6pbsN", Words::tr("Fantasy mood with natural colors, based on BSL") },
                { "4A1AZFli", Words::tr("Soft light and warm sunsets, in four color schemes") },
                { "reghUXdy", Words::tr("Complementary in pink, from the clouds to the water") },
                { "AZs0ahDh", Words::tr("A sky with nebulae and northern lights, up to 1.21.5") } } },
            { "one-effect", Words::tr("Motion blur and other single effects"), Words::tr("Each one adds a single effect and leaves the rest as it is. Use one at a time."), by, {}, {}, shot("m7MuMYfZ/images/39daea59b8928a7213fe696148ccb2cf0f35a5c7.png"),
              { { "rinvvngy", Words::tr("No darkness and no fog, for caves and nights") },
                { "aE6ouBYi", Words::tr("Smoother edges for only 3 to 6% less FPS") },
                { "5aFJgbak", Words::tr("Motion blur that you set as strong as you like") },
                { "bNFqrJXS", Words::tr("A light motion blur when you move or turn") },
                { "MEwabHnq", Words::tr("One slider that goes from gray to very colorful") },
                { "HPkbgOtW", Words::tr("Smoother edges, with a fast mode and a more exact one") },
                { "m7MuMYfZ", Words::tr("Film colors with a soft glow, up to 1.21.1") } } },
            { "xmas-shaders", Words::tr("Winter shaders"), Words::tr("Snow on the ground and lights in the sky. Use one shader at a time."), by, {}, {}, shot("EpQFjzrQ/images/ce6ca2fab6173e6fcf4454487e320c041291fecd.png"),
              { { "HVnmMxH1", Words::tr("Turn on winter in its settings with Euphoria Patches") },
                { "4H6sumDB", Words::tr("Adds the winter setting to Complementary"), "mod" },
                { "RC7Z2EaZ", Words::tr("Covers the whole world in snow, up to 1.21.6") },
                { "TKpehqLE", Words::tr("Northern lights every night") },
                { "ZuJPfLHp", Words::tr("Northern lights and glowing fireflies") },
                { "EpQFjzrQ", Words::tr("Northern lights and lamps in many colors") },
                { "YL57xq9U", Words::tr("Loads all of these shaders"), "mod" } } },
        };
    }
    if (type == QLatin1String("resourcepack")) {
        return {
            { "same-but-new", Words::tr("Texture packs close to vanilla"), Words::tr("Fresh textures that still look like Minecraft. Use one at a time."), by, {}, {}, shot("w0TnApzs/images/7fc775faf88489b70851f961b1d4b17fe726f297.jpeg"),
              { { "w0TnApzs", Words::tr("The original textures with twice the detail") },
                { "rox3U8B6", Words::tr("Simple and colorful, like the trailers") },
                { "4YkvO5Rp", Words::tr("Crisp pixel art with brighter colors") },
                { "bpCFbDTV", Words::tr("Every texture redrawn in a playful style") },
                { "8bf2GogI", Words::tr("Many small fixes and improvements to vanilla") },
                { "r4GILswZ", Words::tr("Faithful with four times the detail") } } },
            { "fantasy", Words::tr("Medieval and fantasy textures"), Words::tr("Good for castles, villages and RPG worlds. Use one at a time."), by, {}, {}, shot("hJAzl1Bs/images/73cf43bc51509324648fc7455cabad4f15e3c13f.jpeg"),
              { { "LSmohupN", Words::tr("A medieval fantasy look for the whole game") },
                { "hJAzl1Bs", Words::tr("Made for kingdoms and villages") },
                { "PUUpX2qq", Words::tr("Detailed textures inspired by RPGs and magic") },
                { "E4PmmlqX", Words::tr("A warm, rustic take on classic Minecraft") },
                { "kFbEIMmd", Words::tr("The fantasy pack from the console edition") },
                { "NuCC06Ep", Words::tr("Painted medieval textures, around since 2012") },
                { "29CObK6J", Words::tr("A magical look that is still being finished") } } },
            { "for-shaders", Words::tr("Textures made for shaders"), Words::tr("With a shader on, these get depth and real reflections. Use one texture pack at a time."), by, {}, {}, shot("olO1TaXd/images/642a0d2e88f4f38abe468e9e8dda61525290fc5c.jpeg"),
              { { "olO1TaXd", Words::tr("Realistic textures in vanilla colors") },
                { "A8aBf1Xa", Words::tr("Detailed, and still looks like vanilla") },
                { "aNcOVoD7", Words::tr("Keeps the 16x textures and adds depth") },
                { "E8fGzGhh", Words::tr("Extra detail with a pixel look") },
                { "7junW3B9", Words::tr("Free sample of a realistic pack in 128x") },
                { "leIFWh7a", Words::tr("Vanilla style with connected textures") },
                { "EpQFjzrQ", Words::tr("A shader that supports these textures"), "shader" },
                { "1IjD5062", Words::tr("Connects textures, which Patrix and Vanilla Mashup need"), "mod" },
                { "YL57xq9U", Words::tr("Loads the shader"), "mod" } } },
            { "alive", Words::tr("Animated mobs and 3D items"), Words::tr("These all work together. The two mods are needed for the animations."), by, {}, {}, shot("YAVTU8mK/images/36ed58b6640ad7cd45665a0cd02f44d03e86996f.png"),
              { { "50dA9Sha", Words::tr("New animations for mobs all over the game") },
                { "YAVTU8mK", Words::tr("Official add-ons with more details and variants") },
                { "TAIMVZCL", Words::tr("The same style of animation for players") },
                { "UoLAbzII", Words::tr("Food in 3D that you can see being eaten") },
                { "Sb5mtr2w", Words::tr("Buckets in 3D") },
                { "wyzOam9h", Words::tr("Flowers and plants in 3D in your hand") },
                { "4I1XuqiY", Words::tr("Lets packs change the shape of mobs"), "mod" },
                { "BVzZfTc1", Words::tr("Lets packs change the textures of mobs"), "mod" } } },
            { "small-packs", Words::tr("Small packs to combine"), Words::tr("Each one changes a single thing, so you can use them all."), by, {}, {}, shot("PGGrfcvL/images/44a3d8e75a253801ac61a5f37d2feb1e00e0aefb.png"),
              { { "uvpymuxq", Words::tr("Fuller, bushier leaves") },
                { "UGEVQ6t9", Words::tr("Prettier crops, also with Farmer's Delight") },
                { "PGGrfcvL", Words::tr("Lanterns and chains in 3D") },
                { "jKa9Ievs", Words::tr("Rails in 3D") },
                { "Uupo7yGf", Words::tr("Ladders in 3D") },
                { "g4bSYbrU", Words::tr("A square sun and moon in 3D") },
                { "tPtjib62", Words::tr("See armor trims in your inventory") },
                { "6udpuGCH", Words::tr("A different book for each enchantment") },
                { "RRxvWKNC", Words::tr("Fire that doesn't cover your screen") },
                { "dspVZXKP", Words::tr("Grass blocks are green on every side") } } },
            { "menus", Words::tr("Better-looking menus"), Words::tr("New looks for the inventory and other screens. Use one at a time."), by, {}, {}, shot("3sV1gvyJ/images/abed9b1f336d06deb0b05235c25e26230855ba29.png"),
              { { "6SLU7tS5", Words::tr("The normal menus in dark mode") },
                { "BaY1UdGV", Words::tr("Dark, with a different look for each block") },
                { "3sV1gvyJ", Words::tr("A small pixel scene in every menu") },
                { "lewweaHO", Words::tr("Menus in the colors of the block you open") },
                { "G5rf50k2", Words::tr("Clean and modern, and covers many mods") },
                { "IUJGdLaw", Words::tr("Menus covered in vines and flowers") } } },
            { "pvp-packs", Words::tr("PvP texture packs"), Words::tr("Small packs that keep your screen clear in a fight. You can use them all together."), by, {}, {}, shot("A32gwfe8/images/cbb56e803c4176c47dff0662df6cff1b810a361b.png"),
              { { "1jZGHJ05", Words::tr("Fire on your screen is more than a third lower") },
                { "CZrLuVQo", Words::tr("Holds the shield lower, so you see more") },
                { "ItHr72Fy", Words::tr("See in the dark without torches. Doesn't work with shaders") },
                { "A32gwfe8", Words::tr("An outline around enchanted tools. Needs a mod before 1.21.4") },
                { "uFGhGxal", Words::tr("A crosshair that many PvP players used years ago") },
                { "YSKIEHWP", Words::tr("Makes the totem animation smaller and lower") },
                { "bAO2sCFV", Words::tr("A smaller totem in your hand") },
                { "NITh4Uod", Words::tr("The slot marker no longer covers your item") },
                { "MdzUEeJ6", Words::tr("See clearly under water and in lava") },
                { "akF2aZYV", Words::tr("An outline that makes cobwebs easy to spot") } } },
            { "in-3d", Words::tr("3D texture packs"), Words::tr("Blocks and items with real depth instead of flat pictures. Use one at a time."), by, {}, {}, shot("405SacPR/images/749a33ec29ee7cacb58f3b6ef6c47fe7c80fd373.jpeg"),
              { { "pUsTu0Hi", Words::tr("Tools in 3D in your hand, still flat in your inventory") },
                { "1MyOrwfu", Words::tr("3D doors, rails and other blocks in the vanilla style") },
                { "5aPp18Lx", Words::tr("Lightweight 3D models with a vanilla look") },
                { "405SacPR", Words::tr("Most items in 3D, inspired by Actions & Stuff") },
                { "jZM0fp9Q", Words::tr("Every item in the game as a 3D model") },
                { "GkQMxGSm", Words::tr("3D items that also work with Hold My Items and Punchy") } } },
            { "old-look", Words::tr("Old Minecraft textures"), Words::tr("How Minecraft looked before version 1.14. Pick one of the first four, then add the small ones."), by, {}, {}, shot("GalExSh7/images/70c4722b291b67482e3caa824794e9666259d0a5.png"),
              { { "d1nRD7RG", Words::tr("Fills the gaps in Programmer Art. Turn that pack on too") },
                { "BFzJ6aQL", Words::tr("Beta textures, light and sounds. Turn on Programmer Art too") },
                { "gx2HeuWD", Words::tr("Newer blocks and items drawn in the style of 1.8 to 1.12") },
                { "bkFF9W8s", Words::tr("The old textures with twice the detail") },
                { "GalExSh7", Words::tr("Grass colors from Alpha, on top of Golden Days") },
                { "c0BFQzvR", Words::tr("The stronger enchantment glow from 1.19.3") } } },
            { "xmas-textures", Words::tr("Christmas textures"), Words::tr("Pick one of the first four, then add the small ones. Most are for 1.21.1 to 1.21.11."), by, {}, {}, shot("GVW3MpmB/images/2e0bbb3cbe783845b6148a9d23e12804a29d8384.png"),
              { { "GVW3MpmB", Words::tr("Christmas in the normal Minecraft style") },
                { "BXBRe04Q", Words::tr("Candy canes, gift bundles and gingerbread cookies") },
                { "Llt3fMqo", Words::tr("Christmas leaves, chests and signs") },
                { "pE8Ji9UH", Words::tr("The festive pack from the console edition, with its music") },
                { "DjNTMDAN", Words::tr("Santa hats for almost every mob") },
                { "6HjegJsz", Words::tr("Frosty menus, with baubles for hearts") },
                { "xyvNPcNe", Words::tr("Christmas chests, all year long") },
                { "4I1XuqiY", Words::tr("Needed for the Santa hats and some full packs"), "mod" },
                { "BVzZfTc1", Words::tr("Needed for the Santa hats and some full packs"), "mod" } } },
            { "winter-textures", Words::tr("Winter textures"), Words::tr("Pick one of the first three, then add the small ones. For 1.21 to 1.21.11."), by, {}, {}, shot("4he19j3A/images/87c3ff39604433a2f7962ee461a99b82334d510a.jpeg"),
              { { "PFPUNiJp", Words::tr("Covers everything in snow. With Sodium it needs one more mod") },
                { "kqygRbcY", Words::tr("White and blue grass, trees and flowers") },
                { "4he19j3A", Words::tr("Snowy grass and plants, even where no snow lies") },
                { "VgQ6I3po", Words::tr("Winter sweaters for your dogs") },
                { "CJsIL8D4", Words::tr("Snow on your hotbar") },
                { "ScxwaXQI", Words::tr("Snowy menus and inventories") } } },
        };
    }
    if (type == QLatin1String("datapack")) {
        return {
            { "no-mods", Words::tr("A new world without mods"), Words::tr("Biomes, villages and dungeons that also work on a vanilla server. Made to be used together."), by, {}, {}, shot("8oi3bsk5/images/be7daf4d0023204165ab00cfa7815f8068bc951b.jpeg"),
              { { "8oi3bsk5", Words::tr("Almost 100 new biomes") },
                { "3L2L6sWL", Words::tr("Huge mountains, in the version made for Terralith") },
                { "tpehi7ww", Words::tr("Dungeons, taverns and other places to find") },
                { "DjLobEOy", Words::tr("New villages, pillager outposts and ships") },
                { "aKCwCJlY", Words::tr("Quiet ruins with small stories in them") },
                { "HSfsxuTo", Words::tr("Small structures in a vanilla style") },
                { "EEIwvQVo", Words::tr("Villages that float on the ocean") },
                { "LPjGiSO4", Words::tr("Turns the End into strange alien land") },
                { "wXiGiyGX", Words::tr("A Nether that is twice as tall") } } },
            { "plain-survival", Words::tr("Survival extras without mods"), Words::tr("Handy features for a world with friends. You can use them all together."), by, {}, {}, shot("gWO6Zqey/images/57b2de165a7bfee276da7280500248b506de7ff9.png"),
              { { "gWO6Zqey", Words::tr("More than 30 small improvements") },
                { "OhduvhIc", Words::tr("Mine a whole ore vein at once") },
                { "dLucfkDg", Words::tr("Cut down a whole tree at once") },
                { "UKUcgltR", Words::tr("Travel quickly between waystones") },
                { "7YjclEGc", Words::tr("Torches light the way while you hold them") },
                { "VoVJ47kN", Words::tr("More than 1,000 new advancements") },
                { "DuUMFIfX", Words::tr("More than 500 new stonecutter recipes") },
                { "QuDyXDNw", Words::tr("Call your horse with a goat horn") },
                { "HJR6V0I2", Words::tr("New looks for zombies, skeletons and more") } } },
            { "harder", Words::tr("Tougher mobs and dungeons"), Words::tr("More danger and more reasons to go looking for it. You can use them all together."), by, {}, {}, shot("QIt10I7z/images/7de731093c837e2dd2ec622962f66415ff3c58e7.png"),
              { { "MCnBYP0b", Words::tr("A longer and harder Ender Dragon fight") },
                { "ku4JD9TH", Words::tr("Mobs get stronger the longer you play") },
                { "nHORcEHd", Words::tr("More than 30 underground dungeons") },
                { "rYocd2LE", Words::tr("A better stronghold to search") },
                { "DNuNq5bb", Words::tr("A better ancient city to sneak through") },
                { "QIt10I7z", Words::tr("Bigger pillager outposts to raid") },
                { "z6GJ3ycD", Words::tr("Ocean monuments with new rooms and loot") } } },
            { "builders", Words::tr("Decoration without mods"), Words::tr("Furniture and details for your builds. You can use them all together."), by, {}, {}, shot("7OgRKPcG/images/7c65b07ac1ea4cb5ee332b10c591fb4bd9dc2038.png"),
              { { "7OgRKPcG", Words::tr("Furniture in a vanilla style") },
                { "zJIYJfn8", Words::tr("Hanging chains and ropes, also used as ziplines") },
                { "cCStmVIN", Words::tr("Hang banners like flags") },
                { "pcN1B3cK", Words::tr("Bed covers made from your banners") },
                { "cPfmk5E3", Words::tr("Put any plant in a pot") },
                { "Ws2vw51R", Words::tr("Racks to show off tools and weapons") },
                { "GWFnD2zx", Words::tr("Armor stands with arms") },
                { "2k6aLirX", Words::tr("More than 100 new paintings") } } },
            { "structures", Words::tr("More structures to explore"), Words::tr("Hundreds of new places to find in your world."), by, {}, {}, shot("YWVAO3wq/images/939b6a632ab491ca831564966c1e31a721773cdf.jpeg"),
              { { "h2jngREY", Words::tr("More than 150 structures, from camps to flying islands") },
                { "j3FONRYr", Words::tr("Towers for many biomes, also in the Nether and the End") },
                { "YWVAO3wq", Words::tr("56 medieval and fantasy buildings, above and below ground") },
                { "9IxCUYAP", Words::tr("New kinds of mineshafts next to the normal ones") },
                { "hIpLSyga", Words::tr("Ruined portals with piglin ruins and better loot") },
                { "3GfxWFCy", Words::tr("A woodland mansion with 184 rooms and a basement") },
                { "V6LLU8Gf", Words::tr("More than 30 structures, from villages to dungeons") },
                { "ibnDR6oc", Words::tr("More than 80 structures, with villages in the jungle and the End") },
                { "Xtpwas3W", Words::tr("Villages for the Cherry Grove biome") } } },
            { "new-terrain", Words::tr("Terrain and biome data packs"), Words::tr("Each one changes how the whole Overworld looks. Pick one for a new world."), by, {}, {}, shot("CHh9WEKT/images/8d65c7bfe31cd7e374d44537a2ed0d9f69d5e8f3.png"),
              { { "hl5OLM95", Words::tr("Small changes to the normal biomes, like fallen trees") },
                { "bQ5TJA1E", Words::tr("Continents with large oceans and small islands between them") },
                { "1NnAVIR5", Words::tr("Mountains up to 1,900 blocks tall, and deep oceans") },
                { "7qSJGSHp", Words::tr("Realistic mountains, coasts and rivers, up to 1.21.4") },
                { "59ypHk8x", Words::tr("New biomes in the vanilla style, and wide beaches") },
                { "Ds9FyUc7", Words::tr("More detail in every biome, and seven new ones") },
                { "4pbhwMQz", Words::tr("Realistic biomes with their own sky and water colors") },
                { "CHh9WEKT", Words::tr("Floating islands with rivers and mountains") },
                { "IuVnevHX", Words::tr("Better trees, and ponds in most biomes") } } },
            { "challenges", Words::tr("Skyblock, manhunt and other challenges"), Words::tr("New rules for a new world, alone or with friends. Pick one for each world."), by, {}, {}, shot("YVMr2l79/images/689fd64921426ecce0c12d579346fc499a9e7802.png"),
              { { "bbtyQ1Po", Words::tr("Classic skyblock, with a second island in the Nether") },
                { "YVMr2l79", Words::tr("Skyblock with islands that fit the biome you are in") },
                { "AERXRGP7", Words::tr("Start on one block that changes as you break it") },
                { "LjiQ2pB2", Words::tr("One small island in an endless ocean") },
                { "ZtICh1u8", Words::tr("Random drops from blocks and mobs, and random recipes") },
                { "LfV3RCjF", Words::tr("Hunters follow the runners with a tracking compass") },
                { "tDER9MJ9", Words::tr("Swap places every five minutes and trap the others") },
                { "EuPEjBVU", Words::tr("Every chunk you step into becomes one random block") } } },
            { "for-servers", Words::tr("Data packs for servers"), Words::tr("Homes, graves and other things players ask for on a server."), by, {}, {}, shot("gNPj0UDg/images/8aac150da8ef88849b0a6fbfdd87507770bd73cc.png"),
              { { "WTzuSu8P", Words::tr("One sleeping player is enough to skip the night") },
                { "kieAM9Us", Words::tr("A grave keeps your things safe when you die") },
                { "6h6n9XJ9", Words::tr("Ask other players if you may teleport to them") },
                { "2khkV8xP", Words::tr("Save your home and teleport back to it") },
                { "ss02V75k", Words::tr("Endermen no longer pick up blocks") },
                { "gNPj0UDg", Words::tr("Sit on stairs, slabs or any other block") },
                { "hxaUKE37", Words::tr("Shows the health of other players by their name") },
                { "NU7qMnLN", Words::tr("Players drop their head when another player kills them") } } },
            { "recipes", Words::tr("New crafting recipes"), Words::tr("Craft things you normally have to find, or skip a few steps. You can use them all together."), by, {}, {}, shot("bSKJNoQF/images/732af31ea985f820387045539ac9e79a96592efe.png"),
              { { "BLG002oq", Words::tr("Craft bells and coral blocks, and dye terracotta again") },
                { "sjUk6lfU", Words::tr("319 recipes, many of them quicker, like chests from logs") },
                { "RWf9UJdD", Words::tr("Mix dyes, and turn slabs back into blocks") },
                { "hYdqvcAu", Words::tr("A recipe for the elytra") },
                { "j6oNCsqx", Words::tr("Tridents from breeze rods and prismarine shards") },
                { "Sq7h2Ndg", Words::tr("The old recipe for the enchanted golden apple") },
                { "NIxz6uyE", Words::tr("A recipe for the Totem of Undying") },
                { "ua9u8yK9", Words::tr("Recipes for every kind of horse armor") },
                { "sKa9BOA6", Words::tr("Drop concrete powder in a cauldron to make concrete") },
                { "bSKJNoQF", Words::tr("Smelt sand and cobblestone in the faster blast furnace") },
                { "rGdirrbP", Words::tr("Unlocks every recipe in the recipe book") } } },
            { "xmas-data", Words::tr("Christmas without mods"), Words::tr("Use them all together on Minecraft 1.21.7 to 1.21.11."), by, {}, {}, shot("MFQakIeI/images/9a7a168d245e833998e85a7ce049816f9400681a.png"),
              { { "MFQakIeI", Words::tr("32 decorations to place around your house") },
                { "FVdmRG1H", Words::tr("Wrap items as presents for your friends") },
                { "foXnssaG", Words::tr("Snow instead of rain, even in the desert") },
                { "sir8eKb9", Words::tr("Ice castles to find in cold places") },
                { "bFQOsc16", Words::tr("Snow golems that really hurt monsters") } } },
            { "winter-data", Words::tr("Winter without mods"), Words::tr("Use them all together on Minecraft 1.21.4 to 1.21.10."), by, {}, {}, shot("r5cwIwhb/images/fca33b65d6e464515d692232de217b5cfbf631cd.png"),
              { { "foXnssaG", Words::tr("Snow instead of rain, even in the desert") },
                { "r5cwIwhb", Words::tr("Igloos in many sizes, with rooms hidden below") },
                { "EwggGT9A", Words::tr("Old ruins in the snow, with loot inside") },
                { "sir8eKb9", Words::tr("Ice castles to find in cold places") },
                { "bFQOsc16", Words::tr("Snow golems that really hurt monsters") },
                { "SuBeKGGE", Words::tr("See your breath in cold places") } } },
        };
    }
    return {};
}

}  // namespace Discovery::Front
