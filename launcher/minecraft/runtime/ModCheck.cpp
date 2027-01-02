// SPDX-License-Identifier: GPL-3.0-only
#include "ModCheck.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QRegularExpression>
#include <QSet>
#include <QtConcurrentMap>

#include <toml++/toml.h>

#include <algorithm>

#include "minecraft/runtime/McVersion.h"

namespace Runtime {

namespace {

const QString kFabric = QStringLiteral("fabric.mod.json");
const QString kQuilt = QStringLiteral("quilt.mod.json");
const QString kForge = QStringLiteral("META-INF/mods.toml");
const QString kNeoForge = QStringLiteral("META-INF/neoforge.mods.toml");
const QString kJarJar = QStringLiteral("META-INF/jarjar/metadata.json");

// The jars inside a jar are small, and a few big ones exist. Deeper than this nobody packs them.
constexpr qint64 kMostInside = 48 * 1024 * 1024;
constexpr int kDeepest = 4;

// What is always there, with or without a jar for it.
const QSet<QString>& alwaysThere()
{
    static const QSet<QString> ids{ QStringLiteral("minecraft"), QStringLiteral("java"),      QStringLiteral("fabricloader"), QStringLiteral("mixinextras"),
                                    QStringLiteral("forge"),     QStringLiteral("neoforge"), QStringLiteral("fml"),          QStringLiteral("javafml"),
                                    QStringLiteral("lowcodefml") };
    return ids;
}

Side sideNamed(const QString& environment)
{
    if (environment == QLatin1String("client"))
        return Side::Players;
    if (environment == QLatin1String("server") || environment == QLatin1String("dedicated_server"))
        return Side::Server;
    return environment == QLatin1String("*") ? Side::Both : Side::Unknown;
}

/** Quilt has it with the game, and as a list of one or more as well. */
Side quiltSide(const QByteArray& contents)
{
    const QJsonValue said = lenientObject(contents).value(QLatin1String("minecraft")).toObject().value(QLatin1String("environment"));
    if (!said.isArray())
        return sideNamed(said.toString());
    QSet<Side> all;
    for (const QJsonValue& one : said.toArray())
        all.insert(sideNamed(one.toString()));
    all.remove(Side::Unknown);
    return all.isEmpty() ? Side::Unknown : all.size() == 1 ? *all.cbegin() : Side::Both;
}

/** Nothing when it cannot be read: which mod it is, and what it stands in for, is then not known. */
std::optional<QList<ModSays>> fabricMods(const QByteArray& contents, QStringList* jars, Side* side)
{
    const QJsonObject root = lenientObject(contents);
    if (root.value(QLatin1String("id")).toString().isEmpty())
        return std::nullopt;
    for (const QJsonValue& jar : root.value(QLatin1String("jars")).toArray())
        jars->append(jar.toObject().value(QLatin1String("file")).toString());
    *side = sideNamed(root.value(QLatin1String("environment")).toString());
    ModSays mod;
    mod.id = root.value(QLatin1String("id")).toString();
    // One for servers only does nothing here, so it neither helps nor stops anything.
    if (root.value(QLatin1String("environment")).toString() == QLatin1String("server"))
        return QList<ModSays>();
    mod.clientOnly = root.value(QLatin1String("environment")).toString() == QLatin1String("client");
    mod.name = root.value(QLatin1String("name")).toString();
    mod.version = root.value(QLatin1String("version")).toString();
    for (const QJsonValue& other : root.value(QLatin1String("provides")).toArray())
        mod.provides.append(other.toString());
    const QJsonObject depends = root.value(QLatin1String("depends")).toObject();
    for (auto it = depends.begin(); it != depends.end(); ++it) {
        if (!alwaysThere().contains(it.key()))
            mod.needs.append({ it.key(), rangesOf(it.value()) });
    }
    const QJsonObject breaks = root.value(QLatin1String("breaks")).toObject();
    for (auto it = breaks.begin(); it != breaks.end(); ++it) {
        const QStringList ranges = rangesOf(it.value());
        if (!ranges.isEmpty() && !alwaysThere().contains(it.key()))
            mod.breaks.append({ it.key(), ranges });
    }
    return QList<ModSays>{ mod };
}

std::optional<QList<ModSays>> tomlMods(const QByteArray& contents, Side* side)
{
    toml::table root;
#if TOML_EXCEPTIONS
    try {
        root = toml::parse(contents.toStdString());
    } catch ([[maybe_unused]] const std::exception& error) {
        return std::nullopt;
    }
#else
    toml::parse_result result = toml::parse(contents.toStdString());
    if (!result)
        return std::nullopt;
    root = result.table();
#endif
    const auto text = [](const toml::table& table, const char* key) {
        const auto* value = table[key].as_string();
        return value ? QString::fromStdString(value->get()) : QString();
    };
    const auto* sideOnly = root["clientSideOnly"].as_boolean();
    QList<ModSays> out;
    const toml::array* mods = root["mods"].as_array();
    if (!mods)
        return out;  // a library: it is loaded and is nobody's mod
    QSet<Side> sides;
    for (const auto& item : *mods) {
        const toml::table* table = item.as_table();
        if (!table)
            continue;
        ModSays mod;
        mod.id = text(*table, "modId");
        mod.name = text(*table, "displayName");
        mod.version = text(*table, "version");
        if (mod.id.isEmpty())
            continue;
        const QString shown = text(*table, "displayTest").toUpper();
        mod.clientOnly = (sideOnly && sideOnly->get()) || shown == QLatin1String("IGNORE_ALL_VERSION") || shown == QLatin1String("NONE");
        // What it says of the game and the loader is where it wants to be at all. BOTH is how the file comes from the template,
        // and plenty that only draw leave it there, so that one says nothing.
        QSet<QString> wants;
        const toml::table* all = root["dependencies"].as_table();
        const toml::array* list = all ? (*all)[mod.id.toStdString()].as_array() : nullptr;
        for (qsizetype i = 0; list && i < static_cast<qsizetype>(list->size()); ++i) {
            const toml::table* dependency = list->get(static_cast<size_t>(i))->as_table();
            if (!dependency)
                continue;
            const QString id = text(*dependency, "modId");
            const QString type = text(*dependency, "type").toLower();
            if (id == QLatin1String("minecraft") || id == QLatin1String("forge") || id == QLatin1String("neoforge"))
                wants.insert(text(*dependency, "side").toUpper());
            const auto* mandatory = (*dependency)["mandatory"].as_boolean();
            // NeoForge takes one without a word as required; Forge wants it said. Said is what counts as clear.
            const bool required = type == QLatin1String("required") || (type.isEmpty() && mandatory && mandatory->get());
            const bool optional = type == QLatin1String("optional") || (type.isEmpty() && mandatory && !mandatory->get());
            const bool apart = type == QLatin1String("incompatible");
            if (id.isEmpty() || alwaysThere().contains(id) || text(*dependency, "side").toUpper() == QLatin1String("SERVER"))
                continue;
            const QString range = text(*dependency, "versionRange");
            const LoaderNeeds::Need need{ id, range.isEmpty() ? QStringList() : QStringList{ range } };
            if (required)
                mod.needs.append(need);
            else if (optional && !range.isEmpty())
                mod.orWithout.append(need);
            else if (apart)
                mod.breaks.append(need);
        }
        out.append(mod);
        // IGNORE_ALL_VERSION is on things that only draw, and on things that only a server does, so it takes a second word.
        const bool players = (sideOnly && sideOnly->get()) || wants == QSet<QString>{ QStringLiteral("CLIENT") };
        const bool server = shown == QLatin1String("IGNORE_SERVER_VERSION") || wants == QSet<QString>{ QStringLiteral("SERVER") };
        sides.insert(players == server ? Side::Unknown : players ? Side::Players : Side::Server);
    }
    // Several mods in one jar go in together, so it is for one side only when all of them are.
    *side = sides.size() == 1 ? *sides.cbegin() : sides.contains(Side::Unknown) || sides.isEmpty() ? Side::Unknown : Side::Both;
    return out;
}

RangeReader readerOf(const QByteArray& bytes)
{
    return [bytes](qint64 from, qint64 length) -> std::optional<QByteArray> { return bytes.mid(from, length); };
}

JarSays readDeep(const RangeReader& read, qint64 size, int depth)
{
    JarSays out;
    // Half a download, or a page saved as a jar: what it was meant to be is not known.
    if (const auto start = read(0, std::min<qint64>(size, 4)); !start || !start->startsWith("PK")) {
        out.complete = false;
        return out;
    }
    // Half a download starts like a whole one; it is the index at the end that is not there.
    const auto files = readFromZip(read, size, LoaderNeeds::fileNames() + QStringList{ kJarJar }, 1024 * 1024, &out.complete, &out.packages);
    if (!files) {
        out.complete = false;
        return out;
    }
    QStringList jars;
    for (auto it = files->cbegin(); it != files->cend(); ++it) {
        if (it.key() == kFabric || it.key() == kForge || it.key() == kNeoForge) {
            Side side = Side::Unknown;
            const auto mods = it.key() == kFabric ? fabricMods(it.value(), &jars, &side) : tomlMods(it.value(), &side);
            out.sides.insert(it.key(), side);
            out.complete = out.complete && mods.has_value();
            out.mods.insert(it.key(), mods.value_or(QList<ModSays>()));
        } else if (it.key() == kQuilt) {
            out.sides.insert(it.key(), quiltSide(it.value()));
        } else if (it.key() == kJarJar) {
            const QJsonDocument packing = QJsonDocument::fromJson(it.value());
            out.complete = out.complete && packing.isObject();
            for (const QJsonValue& jar : packing.object().value(QLatin1String("jars")).toArray())
                jars.append(jar.toObject().value(QLatin1String("path")).toString());
        }
        if (it.key() != kJarJar)
            out.loader.add(it.key(), it.value());
    }
    jars.removeAll(QString());
    jars.removeDuplicates();
    if (jars.isEmpty())
        return out;
    const auto packed = depth < kDeepest ? readFromZip(read, size, jars, kMostInside, &out.complete) : std::nullopt;
    if (!packed || packed->size() != jars.size())
        out.complete = false;
    if (!packed)
        return out;
    for (const QByteArray& bytes : *packed) {
        const JarSays one = readDeep(readerOf(bytes), bytes.size(), depth + 1);
        out.complete = out.complete && one.complete;
        out.packages.unite(one.packages);
        for (const auto& from : { one.mods, one.inside }) {
            for (auto it = from.cbegin(); it != from.cend(); ++it)
                out.inside[it.key()] += it.value();
        }
    }
    return out;
}

/** The metadata file the loader takes out of a jar, picked the way it does. */
QString fileFor(const LoaderFacts& facts, const QMap<QString, QList<ModSays>>& mods)
{
    if (facts.loader == Loader::Fabric || facts.loader == Loader::Quilt)
        return kFabric;
    // NeoForge has a file of its own from 1.20.5 on, and passes by a jar that has only Forge's.
    if (facts.loader == Loader::NeoForge && (mods.contains(kNeoForge) || McVersion::parse(facts.minecraftVersion).atLeast(1, 20, 5)))
        return kNeoForge;
    return kForge;
}

bool plainNumber(const QString& version)
{
    static const QRegularExpression shape(QStringLiteral("^[0-9]+(\\.[0-9]+)*$"));
    return shape.match(version).hasMatch();
}

}  // namespace

bool allows(bool maven, const QStringList& ranges, const QString& version)
{
    // Everything from the '+' on is only a label. Anything else that is not a number is read by each loader in its own way.
    const QString plain = maven ? version : version.section(QLatin1Char('+'), 0, 0);
    if (ranges.isEmpty() || !plainNumber(plain))
        return true;
    return std::any_of(ranges.cbegin(), ranges.cend(), [&](const QString& range) {
        if (maven)
            return range.contains(QLatin1Char('-')) || range.contains(QLatin1Char('+')) || mavenRangeAllows(range, plain);
        return fabricRangeAllows(range, plain);
    });
}

namespace {

/** The metadata files a loader goes by, the one it would rather have first. */
QStringList filesOf(const QString& loader)
{
    if (loader == QLatin1String("quilt"))
        return { kQuilt, kFabric };
    if (loader == QLatin1String("fabric"))
        return { kFabric };
    if (loader == QLatin1String("neoforge"))
        return { kNeoForge, kForge };
    if (loader == QLatin1String("forge"))
        return { kForge };
    return {};
}

QList<ModSays> pickMods(const QMap<QString, QList<ModSays>>& from, const QString& loader)
{
    for (const QString& file : filesOf(loader)) {
        if (from.contains(file))
            return from.value(file);
    }
    return from.size() == 1 ? from.first() : QList<ModSays>();
}

}  // namespace

QList<ModSays> modsFor(const JarSays& jar, const QString& loader)
{
    return pickMods(jar.mods, loader);
}

bool carries(const JarSays& jar, const QString& loader, const QString& id)
{
    const QList<ModSays> inside = pickMods(jar.inside, loader);
    return std::any_of(inside.cbegin(), inside.cend(), [&id](const ModSays& mod) { return mod.id == id || mod.provides.contains(id); });
}

Side sideOf(const JarSays& jar, const QString& loader)
{
    for (const QString& file : filesOf(loader)) {
        if (jar.sides.contains(file))
            return jar.sides.value(file);
    }
    // For another loader, and run through a bridge: the one thing it says still holds.
    return jar.sides.size() == 1 ? jar.sides.first() : Side::Unknown;
}

JarSays readJar(const RangeReader& read, qint64 size)
{
    return readDeep(read, size, 0);
}

JarSays readJar(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        JarSays out;
        out.complete = false;
        return out;
    }
    return readJar(
        [&file](qint64 from, qint64 length) -> std::optional<QByteArray> {
            if (!file.seek(from))
                return std::nullopt;
            const QByteArray bytes = file.read(length);
            if (bytes.size() != length)
                return std::nullopt;
            return bytes;
        },
        file.size());
}

QList<ModFile> readModFolder(const QString& folder)
{
    static QMutex mutex;
    struct Known {
        qint64 size = 0;
        qint64 changed = 0;
        JarSays says;
    };
    static QHash<QString, Known> known;

    const QFileInfoList files = QDir(folder).entryInfoList({ QStringLiteral("*.jar"), QStringLiteral("*.jar.disabled") }, QDir::Files, QDir::Name);
    {
        // What has left this folder is not kept for it.
        QSet<QString> here;
        for (const QFileInfo& info : files)
            here.insert(info.absoluteFilePath());
        const QString inside = QDir(folder).absolutePath() + QLatin1Char('/');
        const QMutexLocker lock(&mutex);
        known.removeIf([&](const QHash<QString, Known>::iterator& one) { return one.key().startsWith(inside) && !here.contains(one.key()); });
    }
    return QtConcurrent::blockingMapped<QList<ModFile>>(files, [](const QFileInfo& info) {
        ModFile out;
        out.fileName = info.fileName();
        out.on = !out.fileName.endsWith(QLatin1String(".disabled"), Qt::CaseInsensitive);
        if (!out.on)
            out.fileName.chop(9);
        const QString key = info.absoluteFilePath();
        const qint64 size = info.size();
        const qint64 changed = info.lastModified().toMSecsSinceEpoch();
        {
            const QMutexLocker lock(&mutex);
            if (const auto have = known.constFind(key); have != known.cend() && have->size == size && have->changed == changed) {
                out.says = have->says;
                return out;
            }
        }
        out.says = readJar(info.absoluteFilePath());
        // One another program had open is looked at again the next time.
        if (out.says.complete) {
            const QMutexLocker lock(&mutex);
            known.insert(key, { size, changed, out.says });
        }
        return out;
    });
}

bool sameMod(const JarSays& one, const JarSays& other, const QString& loader)
{
    const auto idsOf = [&loader](const JarSays& jar) {
        QString which = kForge;
        if (loader == QLatin1String("fabric") || loader == QLatin1String("quilt"))
            which = kFabric;
        else if (loader == QLatin1String("neoforge") && jar.mods.contains(kNeoForge))
            which = kNeoForge;
        QSet<QString> ids;
        for (const ModSays& mod : jar.mods.value(which)) {
            if (!mod.id.isEmpty())
                ids.insert(mod.id);
        }
        return ids;
    };
    return idsOf(one).intersects(idsOf(other));
}

QString modTitle(const QString& id)
{
    static const QHash<QString, QString> names{
        { QStringLiteral("fabric"), QStringLiteral("Fabric API") },
        { QStringLiteral("fabric-api"), QStringLiteral("Fabric API") },
        { QStringLiteral("fabric-language-kotlin"), QStringLiteral("Fabric Language Kotlin") },
        { QStringLiteral("kotlinforforge"), QStringLiteral("Kotlin for Forge") },
        { QStringLiteral("cloth-config"), QStringLiteral("Cloth Config") },
        { QStringLiteral("cloth-config2"), QStringLiteral("Cloth Config") },
        { QStringLiteral("cloth_config"), QStringLiteral("Cloth Config") },
        { QStringLiteral("architectury"), QStringLiteral("Architectury") },
        { QStringLiteral("malilib"), QStringLiteral("MaLiLib") },
        { QStringLiteral("yet_another_config_lib_v3"), QStringLiteral("YetAnotherConfigLib") },
        { QStringLiteral("yet-another-config-lib"), QStringLiteral("YetAnotherConfigLib") },
        { QStringLiteral("modmenu"), QStringLiteral("Mod Menu") },
        { QStringLiteral("geckolib"), QStringLiteral("GeckoLib") },
        { QStringLiteral("geckolib3"), QStringLiteral("GeckoLib") },
        { QStringLiteral("owo"), QStringLiteral("oωo") },
        { QStringLiteral("sodium"), QStringLiteral("Sodium") },
        { QStringLiteral("iris"), QStringLiteral("Iris") },
        { QStringLiteral("trinkets"), QStringLiteral("Trinkets") },
        { QStringLiteral("curios"), QStringLiteral("Curios API") },
        { QStringLiteral("accessories"), QStringLiteral("Accessories") },
        { QStringLiteral("cardinal-components"), QStringLiteral("Cardinal Components API") },
        { QStringLiteral("cardinal-components-base"), QStringLiteral("Cardinal Components API") },
        { QStringLiteral("cardinal-components-entity"), QStringLiteral("Cardinal Components API") },
        { QStringLiteral("placeholder-api"), QStringLiteral("Text Placeholder API") },
        { QStringLiteral("polymer-core"), QStringLiteral("Polymer") },
        { QStringLiteral("balm"), QStringLiteral("Balm") },
        { QStringLiteral("balm-fabric"), QStringLiteral("Balm") },
        { QStringLiteral("puzzleslib"), QStringLiteral("Puzzles Lib") },
        { QStringLiteral("moonlight"), QStringLiteral("Moonlight Lib") },
        { QStringLiteral("resourcefullib"), QStringLiteral("Resourceful Lib") },
        { QStringLiteral("resourcefulconfig"), QStringLiteral("Resourceful Config") },
        { QStringLiteral("supermartijn642corelib"), QStringLiteral("SuperMartijn642's Core Lib") },
        { QStringLiteral("supermartijn642configlib"), QStringLiteral("SuperMartijn642's Config Lib") },
        { QStringLiteral("collective"), QStringLiteral("Collective") },
        { QStringLiteral("creativecore"), QStringLiteral("CreativeCore") },
        { QStringLiteral("bookshelf"), QStringLiteral("Bookshelf") },
        { QStringLiteral("citadel"), QStringLiteral("Citadel") },
        { QStringLiteral("patchouli"), QStringLiteral("Patchouli") },
        { QStringLiteral("jei"), QStringLiteral("Just Enough Items") },
        { QStringLiteral("roughlyenoughitems"), QStringLiteral("Roughly Enough Items") },
        { QStringLiteral("create"), QStringLiteral("Create") },
        { QStringLiteral("terrablender"), QStringLiteral("TerraBlender") },
        { QStringLiteral("biolith"), QStringLiteral("Biolith") },
        { QStringLiteral("lithostitched"), QStringLiteral("Lithostitched") },
        { QStringLiteral("forgeconfigapiport"), QStringLiteral("Forge Config API Port") },
        { QStringLiteral("playeranimator"), QStringLiteral("playerAnimator") },
        { QStringLiteral("player-animator"), QStringLiteral("playerAnimator") },
        { QStringLiteral("libipn"), QStringLiteral("libIPN") },
        { QStringLiteral("midnightlib"), QStringLiteral("MidnightLib") },
        { QStringLiteral("ftblibrary"), QStringLiteral("FTB Library") },
        { QStringLiteral("glitchcore"), QStringLiteral("GlitchCore") },
    };
    if (const auto at = names.constFind(id); at != names.cend())
        return at.value();
    // The many parts of Fabric API, which some ask for one by one.
    static const QRegularExpression part(QStringLiteral("^fabric-[a-z0-9-]+-v[0-9]+$"));
    return id == QLatin1String("fabric-api-base") || part.match(id).hasMatch() ? QStringLiteral("Fabric API") : id;
}

std::optional<QStringList> rewrittenMods(const QString& gameFolder, Loader loader)
{
    const auto bytesOf = [&gameFolder](const QString& name, bool* there) {
        QFile file(QDir(gameFolder).filePath(name));
        *there = file.exists();
        return *there && file.size() < 1024 * 1024 && file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    bool there = false;
    if (loader == Loader::Fabric || loader == Loader::Quilt) {
        const QByteArray bytes = bytesOf(QStringLiteral("config/fabric_loader_dependencies.json"), &there);
        if (!there)
            return QStringList();
        const QJsonObject root = lenientObject(bytes);
        if (!root.value(QLatin1String("overrides")).isObject())
            return std::nullopt;
        return root.value(QLatin1String("overrides")).toObject().keys();
    }
    if (loader != Loader::NeoForge)
        return QStringList();
    const QByteArray bytes = bytesOf(QStringLiteral("config/fml.toml"), &there);
    if (!there)
        return QStringList();
    toml::table root;
#if TOML_EXCEPTIONS
    try {
        root = toml::parse(bytes.toStdString());
    } catch ([[maybe_unused]] const std::exception& error) {
        return std::nullopt;
    }
#else
    toml::parse_result result = toml::parse(bytes.toStdString());
    if (!result)
        return std::nullopt;
    root = result.table();
#endif
    QStringList out;
    if (const toml::table* all = root["dependencyOverrides"].as_table()) {
        for (auto it = all->cbegin(); it != all->cend(); ++it)
            out.append(QString::fromStdString(std::string(it->first.str())));
    }
    return out;
}

QList<ModStop> modStops(const QList<ModFile>& files, const LoaderFacts& facts, const QStringList& extra, const QStringList& rewritten)
{
    if (facts.loader == Loader::Vanilla)
        return {};
    const bool maven = facts.loader == Loader::Forge || facts.loader == Loader::NeoForge;

    struct Have {
        ModSays mod;
        QString file;
    };
    QHash<QString, QList<Have>> on;
    QHash<QString, Have> off;
    bool allRead = true;
    for (const ModFile& file : files) {
        QList<ModSays> all = file.says.mods.value(fileFor(facts, file.says.mods));
        if (file.on) {
            allRead = allRead && file.says.complete;
            all += file.says.inside.value(fileFor(facts, file.says.inside));
        }
        for (const ModSays& mod : std::as_const(all)) {
            for (const QString& id : QStringList{ mod.id } + mod.provides) {
                if (file.on)
                    on[id].append({ mod, file.fileName });
                else if (!off.contains(id))
                    off.insert(id, { mod, file.fileName });
            }
        }
        // It carries Fabric mods over to this loader, and with it nothing here is certain any more.
        for (const QString& bridge : { QStringLiteral("connector"), QStringLiteral("connectormod") }) {
            if (on.contains(bridge))
                return {};
        }
    }

    QList<ModStop> out;
    // One line for each thing to do: ten mods that wait for the same library are one missing library. A mod that
    // refuses this game is something to do about that mod, so those only share a line when they say the same.
    const auto add = [&out](ModStop stop, const QStringList& ranges, const QString& by, const QString& file) {
        stop.least = leastOf(ranges);
        stop.wanted = rangeInWords(ranges);
        auto same = std::find_if(out.begin(), out.end(), [&](const ModStop& one) {
            return one.kind == stop.kind && one.id == stop.id && (stop.kind != ModStop::Kind::Refuses || one.wanted == stop.wanted);
        });
        if (same == out.end()) {
            stop.ranges.append(ranges);
            out.append(stop);
            same = out.end() - 1;
        } else if (!same->ranges.contains(ranges)) {
            // Asked for in any version adds nothing to what somebody else asks for.
            const bool wasAny = std::all_of(same->ranges.cbegin(), same->ranges.cend(), [](const QStringList& one) { return one.isEmpty() || one == QStringList{ QStringLiteral("*") }; });
            const bool isAny = ranges.isEmpty() || ranges == QStringList{ QStringLiteral("*") };
            same->ranges.append(ranges);
            if (wasAny) {
                same->least = stop.least;
                same->wanted = stop.wanted;
            } else if (!isAny) {
                same->least = same->least.isEmpty() || stop.least.isEmpty() ? QString() : newerOf(same->least, stop.least);
                same->wanted = same->least.isEmpty() ? QString() : QStringLiteral("%1 or newer").arg(same->least);
            }
        }
        if (!same->byFiles.contains(file)) {
            same->by.append(by);
            same->byFiles.append(file);
        }
    };
    const auto titled = [](const ModSays& mod, const QString& id) { return mod.name.isEmpty() ? modTitle(id) : mod.name; };

    for (const ModFile& file : files) {
        if (!file.on)
            continue;
        const QList<ModSays> mods = file.says.mods.value(fileFor(facts, file.says.mods));
        if (std::any_of(mods.cbegin(), mods.cend(), [&](const ModSays& mod) { return rewritten.contains(mod.id); }))
            continue;
        const QString first = mods.isEmpty() || mods.constFirst().name.isEmpty() ? file.fileName : mods.constFirst().name;
        const bool quilted = facts.loader == Loader::Quilt && file.says.loader.byFile.contains(QStringLiteral("quilt.mod.json"));
        if (const auto unmet = unmetNeed(file.says.loader, facts); unmet && (quilted || !mods.isEmpty())) {
            ModStop stop;
            stop.kind = ModStop::Kind::Refuses;
            stop.id = unmet->what;
            stop.what = unmet->what;
            stop.have = unmet->have;
            stop.file = file.fileName;
            add(stop, unmet->ranges, first, file.fileName);
            continue;
        }
        // Quilt brings its own stand-ins for much of Fabric, and it reads both kinds: what is missing there is not clear.
        if (facts.loader == Loader::Quilt)
            continue;
        for (const ModSays& mod : mods) {
            const QString name = mod.name.isEmpty() ? file.fileName : mod.name;
            const auto wrongVersion = [&](const LoaderNeeds::Need& need, const QList<Have>& there) {
                // The right one may be in a jar that could not be read.
                if (!allRead || std::any_of(there.cbegin(), there.cend(), [&](const Have& one) { return allows(maven, need.anyOf, one.mod.version); }))
                    return;
                const Have& one = there.constFirst();
                ModStop stop;
                stop.kind = ModStop::Kind::WrongVersion;
                stop.id = need.id;
                stop.what = titled(one.mod, need.id);
                stop.have = one.mod.version;
                stop.file = one.file;
                add(stop, need.anyOf, name, file.fileName);
            };
            for (const LoaderNeeds::Need& need : mod.needs) {
                if (extra.contains(need.id))
                    continue;
                if (const auto there = on.constFind(need.id); there != on.cend()) {
                    wrongVersion(need, there.value());
                    continue;
                }
                if (!allRead)
                    continue;
                ModStop stop;
                stop.id = need.id;
                stop.what = modTitle(need.id);
                if (const auto asleep = off.constFind(need.id); asleep != off.cend()) {
                    stop.what = titled(asleep->mod, need.id);
                    stop.have = asleep->mod.version;
                    stop.file = asleep->file;
                    // Switching on one that is too old would only bring the next question.
                    if (allows(maven, need.anyOf, asleep->mod.version))
                        stop.kind = ModStop::Kind::SwitchedOff;
                }
                add(stop, need.anyOf, name, file.fileName);
            }
            for (const LoaderNeeds::Need& need : mod.orWithout) {
                if (const auto there = on.constFind(need.id); there != on.cend() && !extra.contains(need.id))
                    wrongVersion(need, there.value());
            }
            for (const LoaderNeeds::Need& apart : mod.breaks) {
                const auto there = on.constFind(apart.id);
                if (there == on.cend())
                    continue;
                // Of several copies the loader picks one, so all of them have to be in the way.
                const bool clear = std::all_of(there->cbegin(), there->cend(), [&](const Have& one) {
                    const QString version = maven ? one.mod.version : one.mod.version.section(QLatin1Char('+'), 0, 0);
                    return apart.anyOf.isEmpty() || std::any_of(apart.anyOf.cbegin(), apart.anyOf.cend(), [&](const QString& range) { return clearlyInside(maven, range, version); });
                });
                if (!clear || there->constFirst().file == file.fileName)
                    continue;
                ModStop stop;
                stop.kind = ModStop::Kind::Clash;
                stop.id = apart.id;
                stop.what = titled(there->constFirst().mod, apart.id);
                stop.have = there->constFirst().mod.version;
                stop.file = there->constFirst().file;
                add(stop, {}, name, file.fileName);
            }
        }
    }
    // One asked for that is there switched off, and too old for somebody else: it has to be replaced, not switched on.
    for (qsizetype i = 0; i < out.size(); ++i) {
        if (out.at(i).kind != ModStop::Kind::SwitchedOff)
            continue;
        const auto twin = std::find_if(out.begin(), out.end(), [&](const ModStop& one) { return one.kind == ModStop::Kind::Missing && one.id == out.at(i).id; });
        if (twin == out.end())
            continue;
        for (qsizetype j = 0; j < out.at(i).byFiles.size(); ++j) {
            if (!twin->byFiles.contains(out.at(i).byFiles.at(j))) {
                twin->byFiles.append(out.at(i).byFiles.at(j));
                twin->by.append(out.at(i).by.at(j));
            }
        }
        twin->ranges += out.at(i).ranges;
        out.removeAt(i--);
    }
    std::stable_sort(out.begin(), out.end(), [](const ModStop& a, const ModStop& b) { return a.by.size() > b.by.size(); });
    return out;
}

}  // namespace Runtime
