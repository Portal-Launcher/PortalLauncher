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

namespace Runtime {

namespace {

const QString kFabric = QStringLiteral("fabric.mod.json");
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

QList<ModSays> fabricMods(const QByteArray& contents, QStringList* jars)
{
    const QJsonObject root = lenientObject(contents);
    for (const QJsonValue& jar : root.value(QLatin1String("jars")).toArray())
        jars->append(jar.toObject().value(QLatin1String("file")).toString());
    ModSays mod;
    mod.id = root.value(QLatin1String("id")).toString();
    // One for servers only does nothing here, so it neither helps nor stops anything.
    if (mod.id.isEmpty() || root.value(QLatin1String("environment")).toString() == QLatin1String("server"))
        return {};
    mod.name = root.value(QLatin1String("name")).toString();
    mod.version = root.value(QLatin1String("version")).toString();
    for (const QJsonValue& other : root.value(QLatin1String("provides")).toArray())
        mod.provides.append(other.toString());
    const QJsonObject depends = root.value(QLatin1String("depends")).toObject();
    for (auto it = depends.begin(); it != depends.end(); ++it) {
        if (!alwaysThere().contains(it.key()))
            mod.needs.append({ it.key(), rangesOf(it.value()) });
    }
    return { mod };
}

QList<ModSays> tomlMods(const QByteArray& contents)
{
    toml::table root;
#if TOML_EXCEPTIONS
    try {
        root = toml::parse(contents.toStdString());
    } catch ([[maybe_unused]] const std::exception& error) {
        return {};
    }
#else
    toml::parse_result result = toml::parse(contents.toStdString());
    if (!result)
        return {};
    root = result.table();
#endif
    const auto text = [](const toml::table& table, const char* key) {
        const auto* value = table[key].as_string();
        return value ? QString::fromStdString(value->get()) : QString();
    };
    QList<ModSays> out;
    const toml::array* mods = root["mods"].as_array();
    if (!mods)
        return {};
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
        const toml::table* all = root["dependencies"].as_table();
        const toml::array* list = all ? (*all)[mod.id.toStdString()].as_array() : nullptr;
        for (qsizetype i = 0; list && i < static_cast<qsizetype>(list->size()); ++i) {
            const toml::table* dependency = list->get(static_cast<size_t>(i))->as_table();
            if (!dependency)
                continue;
            const QString id = text(*dependency, "modId");
            const QString type = text(*dependency, "type").toLower();
            const auto* mandatory = (*dependency)["mandatory"].as_boolean();
            // NeoForge takes one without a word as required; Forge wants it said. Said is what counts as clear.
            const bool required = type == QLatin1String("required") || (type.isEmpty() && mandatory && mandatory->get());
            if (!required || id.isEmpty() || alwaysThere().contains(id) || text(*dependency, "side").toUpper() == QLatin1String("SERVER"))
                continue;
            const QString range = text(*dependency, "versionRange");
            mod.needs.append({ id, range.isEmpty() ? QStringList() : QStringList{ range } });
        }
        out.append(mod);
    }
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
    const auto files = readFromZip(read, size, LoaderNeeds::fileNames() + QStringList{ kJarJar });
    if (!files) {
        out.complete = false;
        return out;
    }
    QStringList jars;
    for (auto it = files->cbegin(); it != files->cend(); ++it) {
        if (it.key() == kFabric)
            out.mods.insert(kFabric, fabricMods(it.value(), &jars));
        else if (it.key() == kForge || it.key() == kNeoForge)
            out.mods.insert(it.key(), tomlMods(it.value()));
        else if (it.key() == kJarJar) {
            for (const QJsonValue& jar : QJsonDocument::fromJson(it.value()).object().value(QLatin1String("jars")).toArray())
                jars.append(jar.toObject().value(QLatin1String("path")).toString());
        }
        if (it.key() != kJarJar)
            out.loader.add(it.key(), it.value());
    }
    jars.removeAll(QString());
    jars.removeDuplicates();
    if (jars.isEmpty())
        return out;
    const auto packed = depth < kDeepest ? readFromZip(read, size, jars, kMostInside) : std::nullopt;
    if (!packed || packed->size() != jars.size())
        out.complete = false;
    if (!packed)
        return out;
    for (const QByteArray& bytes : *packed) {
        const JarSays one = readDeep(readerOf(bytes), bytes.size(), depth + 1);
        out.complete = out.complete && one.complete;
        for (const auto& from : { one.mods, one.inside }) {
            for (auto it = from.cbegin(); it != from.cend(); ++it)
                out.inside[it.key()] += it.value();
        }
    }
    return out;
}

/** The metadata file the loader takes out of a jar, picked the way it does. */
QString fileFor(Loader loader, const JarSays& jar)
{
    if (loader == Loader::Fabric)
        return kFabric;
    if (loader == Loader::NeoForge && (jar.mods.contains(kNeoForge) || jar.inside.contains(kNeoForge)))
        return kNeoForge;
    return kForge;
}

bool plainNumber(const QString& version)
{
    static const QRegularExpression shape(QStringLiteral("^[0-9]+(\\.[0-9]+)*$"));
    return shape.match(version).hasMatch();
}

/** False only when the version is clearly outside of all the ranges. */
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

}  // namespace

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
    static QHash<QString, JarSays> known;

    const QFileInfoList files = QDir(folder).entryInfoList({ QStringLiteral("*.jar"), QStringLiteral("*.jar.disabled") }, QDir::Files, QDir::Name);
    return QtConcurrent::blockingMapped<QList<ModFile>>(files, [](const QFileInfo& info) {
        ModFile out;
        out.fileName = info.fileName();
        out.on = !out.fileName.endsWith(QLatin1String(".disabled"), Qt::CaseInsensitive);
        if (!out.on)
            out.fileName.chop(9);
        const QString key = QStringLiteral("%1|%2|%3").arg(info.absoluteFilePath()).arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());
        {
            const QMutexLocker lock(&mutex);
            if (const auto have = known.constFind(key); have != known.cend()) {
                out.says = have.value();
                return out;
            }
        }
        out.says = readJar(info.absoluteFilePath());
        // One another program had open is looked at again the next time.
        if (out.says.complete) {
            const QMutexLocker lock(&mutex);
            known.insert(key, out.says);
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

QList<ModStop> modStops(const QList<ModFile>& files, const LoaderFacts& facts, const QStringList& extra)
{
    if (facts.loader == Loader::Vanilla)
        return {};
    const bool maven = facts.loader != Loader::Fabric;

    struct Have {
        ModSays mod;
        QString file;
    };
    QHash<QString, QList<Have>> on;
    QHash<QString, Have> off;
    bool allRead = true;
    for (const ModFile& file : files) {
        if (file.on)
            allRead = allRead && file.says.complete;
        const QString which = fileFor(facts.loader, file.says);
        for (const ModSays& mod : file.says.mods.value(which) + file.says.inside.value(which)) {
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
    const auto add = [&out](const ModStop& stop, const QString& by, const QString& file) {
        auto same = std::find_if(out.begin(), out.end(), [&](const ModStop& one) {
            return one.kind == stop.kind && one.id == stop.id && one.wanted == stop.wanted && !stop.id.isEmpty();
        });
        if (same == out.end()) {
            out.append(stop);
            same = out.end() - 1;
        }
        if (!same->byFiles.contains(file)) {
            same->by.append(by);
            same->byFiles.append(file);
        }
    };

    for (const ModFile& file : files) {
        if (!file.on)
            continue;
        const QList<ModSays> mods = file.says.mods.value(fileFor(facts.loader, file.says));
        const QString first = mods.isEmpty() || mods.constFirst().name.isEmpty() ? file.fileName : mods.constFirst().name;
        if (const auto unmet = unmetNeed(file.says.loader, facts); unmet && (facts.loader == Loader::Quilt || !mods.isEmpty())) {
            ModStop stop;
            stop.kind = ModStop::Kind::Refuses;
            stop.id = unmet->what;
            stop.what = unmet->what;
            stop.wanted = unmet->wanted;
            stop.have = unmet->have;
            add(stop, first, file.fileName);
            continue;
        }
        // Quilt brings its own stand-ins for much of Fabric, and it reads both kinds: what is missing there is not clear.
        if (facts.loader == Loader::Quilt)
            continue;
        for (const ModSays& mod : mods) {
            const QString name = mod.name.isEmpty() ? file.fileName : mod.name;
            for (const LoaderNeeds::Need& need : mod.needs) {
                if (extra.contains(need.id))
                    continue;
                ModStop stop;
                stop.id = need.id;
                stop.what = need.id;
                stop.wanted = rangeInWords(need.anyOf);
                if (const auto there = on.constFind(need.id); there != on.cend()) {
                    const bool fits = std::any_of(there->cbegin(), there->cend(), [&](const Have& one) { return allows(maven, need.anyOf, one.mod.version); });
                    if (fits)
                        continue;
                    const Have& one = there->constFirst();
                    stop.kind = ModStop::Kind::WrongVersion;
                    stop.what = one.mod.name.isEmpty() ? need.id : one.mod.name;
                    stop.have = one.mod.version;
                    stop.file = one.file;
                } else if (!allRead) {
                    continue;
                } else if (const auto asleep = off.constFind(need.id); asleep != off.cend()) {
                    stop.kind = ModStop::Kind::SwitchedOff;
                    stop.what = asleep->mod.name.isEmpty() ? need.id : asleep->mod.name;
                    stop.have = asleep->mod.version;
                    stop.file = asleep->file;
                }
                add(stop, name, file.fileName);
            }
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const ModStop& a, const ModStop& b) { return a.by.size() > b.by.size(); });
    return out;
}

}  // namespace Runtime
