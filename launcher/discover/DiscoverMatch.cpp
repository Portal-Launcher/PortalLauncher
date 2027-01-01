// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverMatch.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace Discovery {

namespace {

QString say(const char* text)
{
    return QCoreApplication::translate("Discover", text);
}

QString loaderName(const QString& key)
{
    if (key == QLatin1String("neoforge"))
        return QStringLiteral("NeoForge");
    if (key == QLatin1String("optifine"))
        return QStringLiteral("OptiFine");
    if (key.isEmpty())
        return key;
    return key.left(1).toUpper() + key.mid(1);
}

QString listed(const QStringList& names)
{
    if (names.size() <= 1)
        return names.value(0);
    return names.mid(0, names.size() - 1).join(QStringLiteral(", ")) + say(QT_TRANSLATE_NOOP("Discover", " and ")) + names.constLast();
}

bool usesLoader(const QString& type)
{
    return type == QLatin1String("mod") || type == QLatin1String("modpack");
}

bool sameProject(const QVariantMap& earlier, const QVariantMap& later)
{
    if (earlier.value(QStringLiteral("type")) != later.value(QStringLiteral("type")))
        return false;
    if (earlier.value(QStringLiteral("source")) == later.value(QStringLiteral("source")))
        return false;
    const QString slugA = earlier.value(QStringLiteral("slug")).toString().toLower();
    const QString slugB = later.value(QStringLiteral("slug")).toString().toLower();
    if (!slugA.isEmpty() && slugA == slugB)
        return true;
    const QString authorA = normalisedName(earlier.value(QStringLiteral("author")).toString());
    const QString authorB = normalisedName(later.value(QStringLiteral("author")).toString());
    if (authorA.isEmpty() || authorB.isEmpty())
        return false;
    return authorA == authorB || authorA.contains(authorB) || authorB.contains(authorA);
}

double sortValue(const QVariantMap& row, const QString& sort)
{
    if (sort == QLatin1String("downloads"))
        return row.value(QStringLiteral("downloads")).toDouble();
    if (sort == QLatin1String("follows"))
        return row.value(QStringLiteral("follows")).toDouble();
    if (sort == QLatin1String("newest"))
        return row.value(QStringLiteral("created")).toDouble();
    return row.value(QStringLiteral("updated")).toDouble();
}

}  // namespace

QString projectKey(const QString& source, const QString& id)
{
    if (source == QLatin1String("curseforge"))
        return QStringLiteral("cf:") + id;
    if (source == QLatin1String("github"))
        return QStringLiteral("gh:") + id;
    return id;
}

QString sourceOfKey(const QString& key)
{
    return key.startsWith(QLatin1String("cf:"))   ? QStringLiteral("curseforge")
           : key.startsWith(QLatin1String("gh:")) ? QStringLiteral("github")
                                                  : QStringLiteral("modrinth");
}

QString rawIdOfKey(const QString& key)
{
    return key.startsWith(QLatin1String("cf:")) || key.startsWith(QLatin1String("gh:")) ? key.mid(3) : key;
}

QString sourceOfPack(const QString& packType)
{
    return packType == QLatin1String("flame") ? QStringLiteral("curseforge") : packType == QLatin1String("github") ? packType : QStringLiteral("modrinth");
}

QString packTypeOf(const QString& source)
{
    return source == QLatin1String("curseforge") ? QStringLiteral("flame") : source;
}

void InstalledSet::add(const Installed& entry)
{
    if (entry.key.isEmpty())
        return;
    m_byKey.insert(entry.key, entry);
    if (!entry.hash.isEmpty())
        m_keyByHash.insert(entry.hash.toLower(), entry.key);
}

const Installed* InstalledSet::find(const QString& key) const
{
    const auto it = m_byKey.constFind(key);
    return it == m_byKey.constEnd() ? nullptr : &it.value();
}

const Installed* InstalledSet::findByHash(const QString& hash) const
{
    const auto it = m_keyByHash.constFind(hash.toLower());
    return it == m_keyByHash.constEnd() ? nullptr : find(it.value());
}

QStringList usableLoaders(const QString& loader, const QString& mcVersion)
{
    if (loader == QLatin1String("quilt"))
        return { loader, QStringLiteral("fabric") };
    if (loader == QLatin1String("neoforge") && mcVersion == QLatin1String("1.20.1"))
        return { loader, QStringLiteral("forge") };
    return { loader };
}

bool versionFits(const QString& type, const QStringList& gameVersions, const QStringList& loaders, const Target& target)
{
    if (type == QLatin1String("modpack"))
        return true;
    if (!gameVersions.contains(target.mcVersion))
        return false;
    if (!usesLoader(type))
        return true;
    if (target.isVanilla())
        return false;
    if (loaders.isEmpty())
        return true;
    for (const QString& usable : usableLoaders(target.loader, target.mcVersion)) {
        if (loaders.contains(usable))
            return true;
    }
    return false;
}

bool isOfKind(const QString& type, const QVariantMap& version)
{
    if ((type != QLatin1String("mod") && type != QLatin1String("datapack")) || !version.contains(QStringLiteral("kinds")))
        return true;
    return version.value(QStringLiteral("kinds")).toStringList().contains(type);
}

bool rowFits(const QString& type, const QVariantMap& version, const Target& target)
{
    return isOfKind(type, version) && versionFits(type, version.value(QStringLiteral("gameVersions")).toStringList(), version.value(QStringLiteral("loaders")).toStringList(), target);
}

Fit projectFits(const QString& type, const QStringList& gameVersions, const QStringList& loaders, const Target& target)
{
    Fit fit;
    if (type == QLatin1String("modpack")) {
        fit.ok = false;
        fit.reason = say(QT_TRANSLATE_NOOP("Discover", "Modpacks install as their own instance"));
        return fit;
    }
    const bool hasVersion = gameVersions.contains(target.mcVersion);
    if (!usesLoader(type)) {
        if (hasVersion)
            return fit;
        fit.ok = false;
        fit.reason = say(QT_TRANSLATE_NOOP("Discover", "No %1 version")).arg(target.mcVersion);
        if (!gameVersions.isEmpty())
            fit.detail = say(QT_TRANSLATE_NOOP("Discover", "Newest is for %1")).arg(gameVersions.constFirst());
        return fit;
    }
    if (target.isVanilla()) {
        fit.ok = false;
        fit.reason = say(QT_TRANSLATE_NOOP("Discover", "Vanilla can't load mods"));
        fit.detail = say(QT_TRANSLATE_NOOP("Discover", "Add a mod loader to the instance first"));
        return fit;
    }
    const QStringList usable = usableLoaders(target.loader, target.mcVersion);
    bool onLoader = loaders.isEmpty();
    for (const QString& loader : usable)
        onLoader = onLoader || loaders.contains(loader);
    const QString shown = loaderName(target.loader);
    if (!onLoader) {
        QStringList names;
        for (const QString& loader : loaders)
            names.append(loaderName(loader));
        fit.ok = false;
        fit.reason = say(QT_TRANSLATE_NOOP("Discover", "No %1 build")).arg(shown);
        fit.detail = say(QT_TRANSLATE_NOOP("Discover", "%1 only")).arg(listed(names));
        return fit;
    }
    if (hasVersion)
        return fit;
    fit.ok = false;
    fit.reason = say(QT_TRANSLATE_NOOP("Discover", "No %1 build for %2")).arg(shown, target.mcVersion);
    if (!gameVersions.isEmpty())
        fit.detail = say(QT_TRANSLATE_NOOP("Discover", "Newest is for %1")).arg(gameVersions.constFirst());
    return fit;
}

int pickVersion(const QVariantList& versions, const QString& type, const Target& target)
{
    int firstFit = -1;
    for (int i = 0; i < versions.size(); i++) {
        const QVariantMap version = versions.at(i).toMap();
        if (!rowFits(type, version, target))
            continue;
        if (version.value(QStringLiteral("channel")).toString() == QLatin1String("release"))
            return i;
        if (firstFit < 0)
            firstFit = i;
    }
    return firstFit;
}

int notOlder(const QVariantList& versions, const QString& installedId, int picked, const QString& type, const Target& target)
{
    if (installedId.isEmpty())
        return picked;
    for (int i = 0; i < picked; i++) {
        const QVariantMap version = versions.at(i).toMap();
        if (version.value(QStringLiteral("id")).toString() != installedId)
            continue;
        return rowFits(type, version, target) ? i : picked;
    }
    return picked;
}

Status statusFor(const Installed* have, const QString& latestId, const QString& latestNumber, const Fit& fit)
{
    Status status;
    if (have) {
        status.installed = have->versionNumber;
        if (!latestId.isEmpty() && latestId != have->versionId) {
            status.state = QStringLiteral("update");
            status.latest = latestNumber;
        } else {
            status.state = QStringLiteral("installed");
        }
        return status;
    }
    if (!fit.ok) {
        status.state = QStringLiteral("incompatible");
        status.reason = fit.reason;
        status.detail = fit.detail;
        return status;
    }
    status.latest = latestNumber;
    return status;
}

QList<Require> requiredFor(const QString& rootKey, const std::function<QList<Require>(const QString& key)>& requiresOf, const InstalledSet& have)
{
    QList<Require> out;
    QSet<QString> seen{ rootKey };
    QStringList queue{ rootKey };
    while (!queue.isEmpty()) {
        const QString key = queue.takeFirst();
        for (const Require& need : requiresOf(key)) {
            if (need.key.isEmpty() || seen.contains(need.key) || have.contains(need.key))
                continue;
            seen.insert(need.key);
            out.append(need);
            queue.append(need.key);
        }
    }
    return out;
}

QString normalisedName(const QString& text)
{
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        if (c.isLetterOrNumber())
            out.append(c.toLower());
    }
    return out;
}

namespace {

QStringList wordsOf(const QString& text)
{
    QStringList words;
    QString word;
    for (const QChar c : text) {
        if (c.isLetterOrNumber()) {
            word.append(c.toLower());
        } else if (!word.isEmpty()) {
            words.append(word);
            word.clear();
        }
    }
    if (!word.isEmpty())
        words.append(word);
    return words;
}

}  // namespace

int titleMatch(const QString& title, const QString& query)
{
    const QString wanted = normalisedName(query);
    const QString name = normalisedName(title);
    if (wanted.isEmpty() || name.isEmpty())
        return 0;
    if (name == wanted)
        return 100;
    // A title that starts with the words: the less it adds to them, the closer it is.
    if (name.startsWith(wanted))
        return 70 - static_cast<int>(std::min<qsizetype>(15, (name.size() - wanted.size() + 1) / 2));
    const QStringList asked = wordsOf(query);
    const QStringList have = wordsOf(title);
    // The words in the order they were typed, side by side somewhere in the title.
    for (qsizetype from = 0; from + asked.size() <= have.size(); from++) {
        if (have.mid(from, asked.size()) == asked)
            return 55;
    }
    if (std::all_of(asked.cbegin(), asked.cend(), [&have](const QString& w) { return have.contains(w); }))
        return 40;
    if (std::all_of(asked.cbegin(), asked.cend(), [&name](const QString& w) { return name.contains(w); }))
        return 25;
    return 0;
}

double relevanceScore(const QVariantMap& row, const QString& query, int place)
{
    // Ten times the downloads is worth ten points. Each site's own order only
    // settles what is close.
    const double downloads = std::max(0.0, row.value(QStringLiteral("downloads")).toDouble());
    const double popularity = 10.0 * std::log10(downloads + 1.0);
    const double siteOrder = std::max(0, 12 - 2 * place);
    return titleMatch(row.value(QStringLiteral("title")).toString(), query) + popularity + siteOrder;
}

void mergeHits(QVariantList& out,
               MergeState& state,
               const QList<QVariantMap>& modrinth,
               const QList<QVariantMap>& curseforge,
               const QString& sort,
               const QString& query)
{
    QList<QVariantMap> rows;
    rows.reserve(modrinth.size() + curseforge.size());
    if (sort == QLatin1String("relevance") || sort.isEmpty()) {
        QList<double> scores;
        const qsizetype longest = std::max(modrinth.size(), curseforge.size());
        for (qsizetype i = 0; i < longest; i++) {
            if (i < modrinth.size()) {
                rows.append(modrinth.at(i));
                scores.append(relevanceScore(modrinth.at(i), query, static_cast<int>(i)));
            }
            if (i < curseforge.size()) {
                rows.append(curseforge.at(i));
                scores.append(relevanceScore(curseforge.at(i), query, static_cast<int>(i)));
            }
        }
        // With nothing typed the sites' own orders are all there is to go on.
        if (!normalisedName(query).isEmpty()) {
            QList<qsizetype> order(rows.size());
            std::iota(order.begin(), order.end(), 0);
            std::stable_sort(order.begin(), order.end(), [&scores](qsizetype a, qsizetype b) { return scores.at(a) > scores.at(b); });
            QList<QVariantMap> ranked;
            ranked.reserve(rows.size());
            for (const qsizetype at : std::as_const(order))
                ranked.append(rows.at(at));
            rows = ranked;
        }
    } else {
        rows = modrinth + curseforge;
        std::stable_sort(rows.begin(), rows.end(), [&sort](const QVariantMap& a, const QVariantMap& b) { return sortValue(a, sort) > sortValue(b, sort); });
    }

    for (const QVariantMap& row : std::as_const(rows)) {
        const QString key = row.value(QStringLiteral("id")).toString();
        if (key.isEmpty() || state.seen.contains(key))
            continue;
        state.seen.insert(key);
        const QString name = normalisedName(row.value(QStringLiteral("title")).toString());
        const auto known = state.byName.constFind(name);
        if (known != state.byName.constEnd() && !name.isEmpty()) {
            QVariantMap earlier = out.at(known.value()).toMap();
            if (sameProject(earlier, row)) {
                if (earlier.value(QStringLiteral("alsoOn")).toString().isEmpty()) {
                    earlier.insert(QStringLiteral("alsoOn"), row.value(QStringLiteral("source")));
                    earlier.insert(QStringLiteral("alsoId"), key);
                    out[known.value()] = earlier;
                }
                continue;
            }
        }
        out.append(row);
        if (!state.byName.contains(name))
            state.byName.insert(name, static_cast<int>(out.size()) - 1);
    }
}

QString kindOfNeed(const QString& type, const QStringList& loaders, const QString& askerKind, const QString& targetLoader)
{
    if (type != QLatin1String("mod") && type != QLatin1String("datapack"))
        return type;
    const bool pack = loaders.contains(QLatin1String("datapack"));
    const bool mod = loaders.size() > (pack ? 1 : 0);
    if (pack != mod)
        return pack ? QStringLiteral("datapack") : QStringLiteral("mod");
    if (!pack)
        return type;
    return askerKind == QLatin1String("datapack") || targetLoader.isEmpty() ? QStringLiteral("datapack") : QStringLiteral("mod");
}

QString packKey(const QString& said)
{
    static const QRegularExpression shape(QStringLiteral("^(?:(modrinth):([A-Za-z0-9_-]{1,64})|(flame):([0-9]{1,12}))(?::[^/]*)?$"));
    const QRegularExpressionMatch match = shape.match(said);
    if (!match.hasMatch())
        return {};
    return match.captured(1).isEmpty() ? projectKey(QStringLiteral("curseforge"), match.captured(4)) : projectKey(QStringLiteral("modrinth"), match.captured(2));
}

}  // namespace Discovery
