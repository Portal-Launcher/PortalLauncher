// SPDX-License-Identifier: GPL-3.0-only
#include "CrashAnalyzer.h"
#include "SystemWords.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <functional>
#include <iterator>

#include "Version.h"
#include "crashfix/CrashTrace.h"
#include "crashfix/Standstill.h"

namespace CrashAnalyzer {

namespace {

/** Map a JVM class-file major version to the Java release that produces it. */
int javaVersionForClassFile(int classFileMajor)
{
    // Class file 45 = Java 1.1; the offset has been stable ever since.
    return classFileMajor - 44;
}

void addCulprit(Finding& finding, const QString& raw)
{
    const QString id = raw.trimmed();
    // Ignore obvious non-mod ids the regexes can catch.
    static const QSet<QString> ignored = { "minecraft", "java", "fabricloader", "fabric", "forge", "neoforge", "quilt_loader" };
    if (id.isEmpty() || ignored.contains(id.toLower()))
        return;
    if (!finding.culprits.contains(id))
        finding.culprits.append(id);
}

// "[4.2.1,)" or "[4.2.1,5)" says the lowest version that would do; "*" and "[MISSING]" say nothing.
QString lowestOf(const QString& range)
{
    static const QRegularExpression lowest(QStringLiteral("^[\\[(]\\s*([^,\\])]+)\\s*,"));
    const auto match = lowest.match(range.trimmed());
    return match.hasMatch() ? match.captured(1).trimmed() : QString();
}

// Loader and library ids that show up in stack frames without being anybody's mod.
bool isPlatform(const QString& id)
{
    static const QSet<QString> platform = { "minecraft", "neoforge", "forge", "fml_loader", "fmlcore", "javafmllanguage", "lowcodelanguage",
                                            "mclanguage", "fml", "java.base", "jdk.internal", "fabricloader", "quilt_loader", "mixinextras" };
    return platform.contains(id.toLower());
}

// What a loader says one mod wants of another, before it is sorted into a finding.
struct Need {
    Requirement ask;
    // The versions that would do (or, for a refusal, the ones that do not), as the loader wrote them.
    QString range;
    // It is among the files, whether or not the log gives its version.
    bool there = false;
    // The loader says in so many words that it is not there.
    bool absent = false;
    // The other way round: it says it cannot be in one pack with that.
    bool refuses = false;
    // The piece of Fabric API it asked for, when that is all it named.
    QString part;
    // The line that says so.
    qsizetype at = -1;
};

// The versions a loader names, whichever words or brackets it puts them in.
struct Versions {
    QString low;
    QString high;
    bool lowCounts = true;
    bool highCounts = false;
    // One version ("26.4", "1.20.x"), or words that are neither a start nor an end.
    QString other;
};

Versions versionsIn(const QString& range)
{
    static const QRegularExpression leadRe(QStringLiteral(
        R"(^(?:with )?(?:at least version|a version in the range|any version|all versions in the range|all versions?|version)(?: |$))"));
    static const QRegularExpression bracketsRe(QStringLiteral(R"(^([\[(])\s*([^,\])]*?)\s*,\s*([^,\])]*?)\s*([\])])$)"));
    static const QRegularExpression betweenRe(
        QStringLiteral(R"(^between (\S+)(?: \((inclusive|exclusive)\))? and (\S+)(?: \((inclusive|exclusive)\))?$)"));
    static const QRegularExpression fromToRe(QStringLiteral(R"(^(?:(\S+) or above|above (\S+)), and (?:(\S+) or below|below (\S+))$)"));
    static const QRegularExpression fromRe(QStringLiteral(R"(^(?:>=\s*)?([^\s,]+?)(?: or (?:later|above|any newer version))?$)"));
    static const QRegularExpression untilRe(QStringLiteral(R"(^(\S+) or (?:earlier|below|any earlier version)$)"));
    static const QRegularExpression beyondRe(QStringLiteral(R"(^(after|above|before|below) (\S+)$)"));
    static const QRegularExpression seriesRe(QStringLiteral(R"(^any (\S+) version$)"));
    static const QRegularExpression exactRe(QStringLiteral(R"(^\[\s*([^,\]]+?)\s*\]$)"));
    // Quilt writes an open end as infinity, Fabric ends a version with a dash to take in its previews.
    const auto end = [](QString version) {
        // From nothing on is no start either.
        if (version.contains(QChar(0x221E)) || version == QLatin1String("0"))
            return QString();
        while (version.endsWith(QLatin1Char('-')))
            version.chop(1);
        return version;
    };

    Versions out;
    QString text = range.trimmed();
    if (const auto m = seriesRe.match(text); m.hasMatch()) {
        out.other = m.captured(1);
        return out;
    }
    text.remove(leadRe);
    if (text.isEmpty() || text == QLatin1String("any") || text == QLatin1String("*"))
        return out;
    if (const auto brackets = bracketsRe.match(text); brackets.hasMatch()) {
        out.low = end(brackets.captured(2));
        out.high = end(brackets.captured(3));
        out.lowCounts = brackets.captured(1) == QLatin1String("[");
        out.highCounts = brackets.captured(4) == QLatin1String("]");
    } else if (const auto between = betweenRe.match(text); between.hasMatch()) {
        out.low = end(between.captured(1));
        out.high = end(between.captured(3));
        // Forge says it once, for both.
        out.lowCounts = between.captured(2) != QLatin1String("exclusive") &&
                        (!between.captured(2).isEmpty() || between.captured(4) != QLatin1String("exclusive"));
        out.highCounts = between.captured(4) != QLatin1String("exclusive");
    } else if (const auto fromTo = fromToRe.match(text); fromTo.hasMatch()) {
        out.lowCounts = !fromTo.captured(1).isEmpty();
        out.highCounts = !fromTo.captured(3).isEmpty();
        out.low = end(fromTo.captured(out.lowCounts ? 1 : 2));
        out.high = end(fromTo.captured(out.highCounts ? 3 : 4));
    } else if (const auto until = untilRe.match(text); until.hasMatch()) {
        out.high = end(until.captured(1));
        out.highCounts = true;
    } else if (const auto beyond = beyondRe.match(text); beyond.hasMatch()) {
        const bool up = beyond.captured(1) == QLatin1String("after") || beyond.captured(1) == QLatin1String("above");
        (up ? out.low : out.high) = end(beyond.captured(2));
        out.lowCounts = false;
    } else if (const auto exact = exactRe.match(text); exact.hasMatch()) {
        out.other = end(exact.captured(1));
    } else if (const auto from = fromRe.match(text); from.hasMatch()) {
        // The same expression takes "1.8.0 or above" and a bare "1.8.0"; only the first is a start.
        (from.captured(1) == text ? out.other : out.low) = end(from.captured(1));
    } else {
        static const QRegularExpression eachSeriesRe(QStringLiteral(R"(\bany (\S+) version\b)"));
        out.other = QString(text).replace(eachSeriesRe, QStringLiteral("\\1"));
        // Several ranges in a row still start somewhere.
        out.low = lowestOf(text);
    }
    return out;
}

// The versions asked for, to follow a name in a sentence. Empty when any would do.
QString readable(const QString& range)
{
    const Versions v = versionsIn(range);
    if (!v.other.isEmpty())
        return v.other;
    if (v.low.isEmpty() && v.high.isEmpty())
        return {};
    if (v.high.isEmpty())
        return v.lowCounts ? QObject::tr("%1 or newer").arg(v.low) : QObject::tr("newer than %1").arg(v.low);
    if (v.low.isEmpty())
        return v.highCounts ? QObject::tr("%1 or older").arg(v.high) : QObject::tr("older than %1").arg(v.high);
    if (!v.lowCounts)
        return v.highCounts ? QObject::tr("newer than %1, up to %2").arg(v.low, v.high)
                            : QObject::tr("newer than %1 and older than %2").arg(v.low, v.high);
    return v.highCounts ? QObject::tr("%1 to %2").arg(v.low, v.high) : QObject::tr("%1 up to, but not, %2").arg(v.low, v.high);
}

// The version a loader says is there now; empty for every way they say there is none.
QString versionThere(const QString& raw)
{
    static const QRegularExpression noneRe(QStringLiteral(R"(missing|not installed|^(?:none|null)$)"),
                                           QRegularExpression::CaseInsensitiveOption);
    const QString text = raw.trimmed();
    return noneRe.match(text).hasMatch() ? QString() : text;
}

// A mod that is absent has no name in the log, only its id. For the few whose id would not find them, the name does.
QString knownName(const QString& id)
{
    static const QHash<QString, QString> names = { { "fabric-api", "Fabric API" },
                                                   { "fabric-language-kotlin", "Fabric Language Kotlin" },
                                                   { "quilted_fabric_api", "Quilted Fabric API" },
                                                   { "kotlinforforge", "Kotlin for Forge" } };
    return names.value(id, id);
}

// What to call a loader when a mod asks for another version of it, and empty for anything that is not a loader.
QString loaderName(const QString& id)
{
    static const QHash<QString, QString> names = {
        { "fabricloader", "Fabric Loader" }, { "quilt_loader", "Quilt Loader" }, { "neoforge", "NeoForge" }, { "forge", "Forge" }
    };
    static const QSet<QString> parts = { "fml", "fml_loader", "fmlcore", "javafmllanguage", "lowcodelanguage", "mclanguage" };
    return parts.contains(id) ? QObject::tr("the mod loader") : names.value(id);
}

void addNeed(QList<Need>& needs, Need need)
{
    need.ask.id = need.ask.id.trimmed().toLower();
    // Fabric API's id until 2022, which mods still ask for.
    if (need.ask.id == QLatin1String("fabric"))
        need.ask.id = QStringLiteral("fabric-api");
    if (need.ask.id.isEmpty())
        return;
    // Fabric API is made of small mods with ids and versions of their own, and only the whole of it can be fetched.
    static const QRegularExpression pieceRe(QStringLiteral(R"(^fabric-(?:api-base|renderer-indigo|[a-z-]+-v\d+)$)"));
    if (!need.refuses && pieceRe.match(need.ask.id).hasMatch()) {
        need.part = need.ask.id;
        need.ask.id = QStringLiteral("fabric-api");
        need.ask.name.clear();
        need.range.clear();
        // A version there is the piece's own, which says nothing about the whole.
        need.there = need.there || !need.ask.present.isEmpty();
        need.ask.present.clear();
    }
    if (need.ask.name.isEmpty())
        need.ask.name = knownName(need.ask.id);
    need.range = need.range.trimmed();
    need.ask.minimum = versionsIn(need.range).low;
    need.there = need.there || !need.ask.present.isEmpty();
    for (Need& known : needs) {
        if (known.refuses != need.refuses || known.ask.id != need.ask.id || known.ask.requesterId != need.ask.requesterId ||
            known.ask.requesterName != need.ask.requesterName)
            continue;
        // The log and the crash report often both say it, one of them with less in it.
        if (known.range.isEmpty()) {
            known.range = need.range;
            known.ask.minimum = need.ask.minimum;
        }
        if (known.ask.present.isEmpty())
            known.ask.present = need.ask.present;
        known.there = known.there || need.there;
        known.absent = known.absent || need.absent;
        return;
    }
    needs.append(need);
}

// Forge and NeoForge leave the game's color codes in what they log.
QString withoutColors(QString text)
{
    static const QRegularExpression colorRe(QStringLiteral(R"(\x{00A7}[0-9a-fk-or])"), QRegularExpression::CaseInsensitiveOption);
    // The same codes in a log Java wrote in the PC's own encoding.
    static const QRegularExpression lostColorRe(QStringLiteral(R"(\x{FFFD}[0-9a-fk-or])"), QRegularExpression::CaseInsensitiveOption);
    text.remove(colorRe);
    if (text.contains(QStringLiteral("Mod \uFFFD")) || text.contains(QStringLiteral("Currently, \uFFFD")) ||
        text.contains(QStringLiteral("found \uFFFD")) || text.contains(QStringLiteral("versions of: \uFFFD")))
        text.remove(lostColorRe);
    return text;
}

// Every "this mod needs that one" and "these two do not go together" in a log, in the words of each mod loader. The
// wording is from the loaders' own source: Fabric's Messages.properties (and ModResolver before 0.12), Quilt's
// SolverErrorHelper and quilt_loader.properties, Forge's and NeoForge's ModSorter and en_us.json, and for Minecraft
// 1.12 and older Forge's Loader and MissingModsException.
QList<Need> needsIn(const QString& logText)
{
    // Fabric. A mod that is not there has no name in the message: "requires any version of simplytooltips, which is missing!"
    static const QRegularExpression fabricRe(QStringLiteral(
        R"([Mm]od '(.{1,80}?)' \(([a-z0-9_-]+)\).{0,80}? (requires|is incompatible with) (.{1,140}?) of (?:mod )?+(?:'(.{1,80}?)' \(([a-z0-9_-]+)\)|([a-z0-9_-]+)(?=[,\s]|$))(?:, (.{0,200}))?)"));
    // Fabric before 0.10: "Could not find required mod: rei requires {fabric @ [>=0.3.0]}"
    static const QRegularExpression oldFabricRe(
        QStringLiteral(R"(Could not find required mod: ([a-z0-9_-]+) requires \{([a-z0-9_-]+)(?: @ \[(.*?)\])?)"));
    // Quilt: the mod that asks by its name alone, the other by its id.
    static const QRegularExpression quiltNeedsRe(QStringLiteral(
        R"(([^:]{1,80}?) (?:transitively )?requires ((?:at least version|any version|a version|version)\b.{0,140}?) ?of (?:[\w.]+:)?([a-z0-9_-]+), (which is missing!|but only .{0,80}?present.{0,80}))"));
    static const QRegularExpression quiltBreaksRe(QStringLiteral(
        R"(([^:]{1,80}?) breaks ((?:with )?(?:all|at least|version)\b.{0,140}?) ?of (?:[\w.]+:)?([a-z0-9_-]+), (which is present!|but (?:an|only) incompatible .{0,160}))"));
    static const QRegularExpression presentRe(QStringLiteral(R"(versions? (?:is|are) present: ([^\s!,]+))"));
    static const QRegularExpression loadedRe(QStringLiteral(R"(^(.{1,80}?) is loaded from )"));
    static const QRegularExpression listedRe(QStringLiteral(R"(^\s*- version (\S+))"));
    // Forge and NeoForge as the player sees it, with what is there now on the next line.
    static const QRegularExpression forgeRe(
        QStringLiteral(R"((Failure message: )?Mod ([a-z0-9_.-]+) (requires|only supports|is incompatible with) ([a-z0-9_.-]+) (.{1,80}))"));
    static const QRegularExpression currentlyRe(QStringLiteral(R"(Currently, ([a-z0-9_.-]+) is (.{1,60}))"));
    static const QRegularExpression providerRe(
        QStringLiteral(R"(Mod File (.{1,300}?) needs language provider ([A-Za-z0-9_.-]+)(?::(.{1,80}?))? to load)"));
    static const QRegularExpression foundRe(QStringLiteral(R"(We have found (.{1,60}))"));
    // Forge and NeoForge as their log has it.
    static const QRegularExpression forgeLogRe(QStringLiteral(
        R"(Mod ID: '([A-Za-z0-9_.-]+)'.{0,120}?Requested by: '([A-Za-z0-9_.-]+)'(?:.{0,40}?Expected range: '([^']*)')?(?:.{0,40}?Actual version: '([^']*)')?)"));
    static const QRegularExpression forgeLogClashRe(
        QStringLiteral(R"(Mod '([a-z0-9_.-]+)' is incompatible with '([a-z0-9_.-]+)', versions: '([^']*)'; Version found: '([^']*)')"));
    // Forge and NeoForge about the Java a mod needs, with the version on the next line.
    static const QRegularExpression featureRe(
        QStringLiteral(R"((?:^|: )[\s-]*([^:]{1,80}?) \(([a-z0-9_.-]+)\) is missing a feature it requires to run)"));
    static const QRegularExpression javaFeatureRe(QStringLiteral(R"(It requires javaVersion (.{1,60}?) but (\S+) is available)"));
    // Forge for Minecraft 1.12 and older: "MissingModsException: Mod forestry (Forestry) requires [binniecore@[2.5.1.184,)]"
    static const QRegularExpression oldForgeRe(
        QStringLiteral(R"((?:MissingModsException: Mod|The mod) (\S+) \((.{1,80}?)\) requires (mods |mod versions )?\[(.+)\])"));
    static const QRegularExpression oldForgeItemRe(QStringLiteral(R"((?:^|, ?)([A-Za-z][\w.-]*)(?:@([\[(][^\])]*[\])]))?)"));
    static const QRegularExpression oldForgeHaveRe(QStringLiteral(R"(([\w.-]+) : need .{1,80}?: have (\S+))"));
    static const QRegularExpression oldForgeGameRe(
        QStringLiteral(R"((?:The mod (\S+) does not wish to run in Minecraft version (\S+)\.|Wrong Minecraft version for (\S+)))"));

    // One line from `from` on, without color codes; `from` moves to the next.
    const QStringView whole(logText);
    const auto rawLine = [&whole](qsizetype& from) {
        qsizetype end = whole.indexOf(QLatin1Char('\n'), from);
        if (end < 0)
            end = whole.size();
        const QStringView line = whole.mid(from, end - from);
        from = end + 1;
        return line;
    };
    const auto plain = [](QStringView raw) { return withoutColors(raw.toString()).trimmed(); };
    // Most lines are about something else, and a log has tens of thousands of them.
    static const QStringList hints = { QStringLiteral("requires "),
                                       QStringLiteral("only supports "),
                                       QStringLiteral("incompatible"),
                                       QStringLiteral("is missing a feature"),
                                       QStringLiteral(" breaks "),
                                       QStringLiteral("Requested by: '"),
                                       QStringLiteral("language provider "),
                                       QStringLiteral(": have "),
                                       QStringLiteral("does not wish to run in"),
                                       QStringLiteral("Wrong Minecraft version for") };

    QList<Need> needs;
    QHash<QString, QString> oldForgeHas;
    qsizetype at = 0;
    qsizetype begun = 0;
    const auto add = [&needs, &begun](Need need) {
        need.at = begun;
        addNeed(needs, need);
    };
    while (at < whole.size()) {
        begun = at;
        const QStringView raw = rawLine(at);
        if (std::none_of(hints.begin(), hints.end(), [raw](const QString& hint) { return raw.contains(hint); }))
            continue;
        const QString line = plain(raw);
        qsizetype peek = at;
        const QString next = peek < whole.size() ? plain(rawLine(peek)) : QString();

        QRegularExpressionMatch m;
        const auto is = [&m, &line](const QRegularExpression& re) {
            m = re.match(line);
            return m.hasMatch();
        };
        // What Forge and NeoForge say is there now, when the next line is about the same mod.
        const auto currently = currentlyRe.match(next);
        const auto said = [&m, &currently] { return currently.hasMatch() && currently.captured(1) == m.captured(4); };

        if (is(fabricRe)) {
            Need need;
            need.ask.requesterName = m.captured(1);
            need.ask.requesterId = m.captured(2);
            need.refuses = m.captured(3) != QLatin1String("requires");
            need.range = m.captured(4);
            need.ask.name = m.captured(5);
            need.ask.id = m.captured(6).isEmpty() ? m.captured(7) : m.captured(6);
            const QString rest = m.captured(8);
            need.ask.present = presentRe.match(rest).captured(1);
            // "which is disabled for this environment" and "which can't be loaded due to other constraints"
            need.absent = rest.contains(QLatin1String("missing"));
            need.there = rest.contains(QLatin1String("disabled")) || rest.contains(QLatin1String("be loaded"));
            add(need);
        } else if (is(oldFabricRe)) {
            Need need;
            need.ask.requesterName = need.ask.requesterId = m.captured(1);
            need.ask.id = m.captured(2);
            need.range = m.captured(3);
            add(need);
        } else if (is(forgeLogRe)) {
            Need need;
            need.ask.id = m.captured(1);
            need.ask.requesterName = need.ask.requesterId = m.captured(2);
            need.range = m.captured(3);
            need.ask.present = versionThere(m.captured(4));
            need.absent = need.ask.present.isEmpty() && !m.captured(4).isEmpty();
            add(need);
        } else if (is(forgeLogClashRe)) {
            Need need;
            need.refuses = true;
            need.there = true;
            need.ask.requesterName = need.ask.requesterId = m.captured(1);
            need.ask.id = m.captured(2);
            need.range = m.captured(3);
            need.ask.present = versionThere(m.captured(4));
            add(need);
        } else if (is(featureRe)) {
            const auto java = javaFeatureRe.match(next);
            if (!java.hasMatch())
                continue;
            Need need;
            need.ask.requesterName = m.captured(1).trimmed();
            need.ask.requesterId = m.captured(2);
            need.ask.id = QStringLiteral("java");
            need.range = java.captured(1);
            need.ask.present = java.captured(2);
            add(need);
        } else if (is(oldForgeRe)) {
            auto items = oldForgeItemRe.globalMatch(m.captured(4));
            while (items.hasNext()) {
                const auto item = items.next();
                Need need;
                need.ask.requesterId = m.captured(1);
                need.ask.requesterName = m.captured(2);
                need.ask.id = need.ask.name = item.captured(1);
                need.range = item.captured(2);
                // Forge up to 1.11 has these words for a mod that is there and "requires mods" for one that is not.
                need.there = m.captured(3) == QLatin1String("mod versions ");
                add(need);
            }
        } else if (is(oldForgeHaveRe)) {
            oldForgeHas.insert(m.captured(1).toLower(), versionThere(m.captured(2)));
        } else if (is(oldForgeGameRe)) {
            Need need;
            need.ask.requesterName = need.ask.requesterId = m.captured(1).isEmpty() ? m.captured(3) : m.captured(1);
            need.ask.id = QStringLiteral("minecraft");
            need.ask.present = m.captured(2);
            add(need);
        } else if (is(providerRe)) {
            Need need;
            need.ask.requesterName = need.ask.requesterId =
                m.captured(1).section(QRegularExpression(QStringLiteral(R"([/\\])")), -1).trimmed();
            const QString provider = m.captured(2).toLower();
            // The loader's own; any other is a mod, such as Kotlin for Forge.
            const bool own =
                provider == QLatin1String("javafml") || provider == QLatin1String("lowcodefml") || provider == QLatin1String("minecraft");
            need.ask.id = own ? QStringLiteral("javafmllanguage") : provider;
            need.range = m.captured(3);
            need.ask.present = versionThere(foundRe.match(next).captured(1));
            add(need);
        } else if (is(forgeRe) && (!m.captured(1).isEmpty() || said())) {
            // Only the loader's own message: a mod's remark about another has neither.
            Need need;
            need.ask.requesterName = need.ask.requesterId = m.captured(2);
            need.refuses = m.captured(3) == QLatin1String("is incompatible with");
            need.ask.id = m.captured(4);
            need.range = m.captured(5);
            need.ask.present = said() ? versionThere(currently.captured(2)) : QString();
            need.absent = said() && need.ask.present.isEmpty();
            // These two are only ever said about a mod that is there.
            need.there = m.captured(3) != QLatin1String("requires");
            add(need);
        } else if (line.contains(QLatin1String(", which is ")) || line.contains(QLatin1String(", but "))) {
            const bool wants = is(quiltNeedsRe);
            if (!wants && !is(quiltBreaksRe))
                continue;
            static const QRegularExpression bulletRe(QStringLiteral(R"(^[\s-]+)"));
            static const QRegularExpression severalRe(QStringLiteral(R"(^\d+ mods$)"));
            Need need;
            need.ask.requesterName = m.captured(1).remove(bulletRe).trimmed();
            need.ask.requesterId = need.ask.requesterName;
            if (severalRe.match(need.ask.requesterName).hasMatch()) {
                // "3 mods requires ...": counted here, and named in the lines below.
                need.ask.requesterName = QObject::tr("A mod");
                need.ask.requesterId.clear();
                qsizetype below = at;
                for (int i = 0; i < 12 && need.ask.requesterId.isEmpty() && below < whole.size(); ++i)
                    need.ask.requesterId = loadedRe.match(plain(rawLine(below))).captured(1);
                if (!need.ask.requesterId.isEmpty())
                    need.ask.requesterName = need.ask.requesterId;
            }
            need.refuses = !wants;
            need.range = m.captured(2);
            need.ask.id = m.captured(3);
            const QString rest = m.captured(4);
            need.absent = rest.contains(QLatin1String("missing"));
            need.there = !need.absent;
            need.ask.present = presentRe.match(rest).captured(1);
            // "but only wrong versions are present:", then a blank line and a list of them.
            qsizetype below = at;
            for (int i = 0; i < 3 && need.there && need.ask.present.isEmpty() && below < whole.size(); ++i)
                need.ask.present = listedRe.match(plain(rawLine(below))).captured(1);
            add(need);
        }
    }
    for (Need& need : needs) {
        if (need.ask.present.isEmpty() && !oldForgeHas.value(need.ask.id).isEmpty()) {
            need.ask.present = oldForgeHas.value(need.ask.id);
            need.there = true;
        }
    }
    return needs;
}

// Notes where a finding was read, so the log can be opened at that line.
void place(Finding& finding, const QString& text, qsizetype at)
{
    if (at < 0 || at >= text.size())
        return;
    const qsizetype start = at == 0 ? 0 : text.lastIndexOf(QLatin1Char('\n'), at - 1) + 1;
    qsizetype end = text.indexOf(QLatin1Char('\n'), at);
    if (end < 0)
        end = text.size();
    finding.at = start;
    // A line can be as long as somebody's whole chat history; the start of it is enough to find it by.
    finding.line = text.mid(start, std::min<qsizetype>(end - start, 400)).trimmed();
}

// The first of these that is in the text.
qsizetype firstOf(const QString& text, const QStringList& words)
{
    qsizetype first = -1;
    for (const QString& word : words) {
        const qsizetype at = text.indexOf(word);
        if (at >= 0 && (first < 0 || at < first))
            first = at;
    }
    return first;
}

// How much a finding is worth, the best first: what the loader or Java says itself, a mod the report names, where
// it happened, and last what fits any number of crashes. A general one never stands before one that names a mod.
int rankOf(const Finding& f)
{
    if (f.kind == QLatin1String("inside"))
        return f.namedCause ? 1 : 2;
    if (f.kind == QLatin1String("exception"))
        return 3;
    if (f.kind == QLatin1String("mixin") || f.kind == QLatin1String("mismatch"))
        return f.culprits.isEmpty() ? 3 : f.namedCause ? 0 : 1;
    return 0;
}

// A few names in full, the rest as a number: a pack can miss dozens.
QString listed(QStringList names)
{
    names.removeDuplicates();
    const qsizetype more = names.size() - 5;
    if (more < 2)
        return names.join(QStringLiteral(", "));
    return QObject::tr("%1 and %2 more").arg(names.mid(0, 5).join(QStringLiteral(", ")), QString::number(more));
}

bool isTooOld(const Requirement& ask)
{
    return !ask.present.isEmpty() && !ask.minimum.isEmpty() && Version(ask.present) < Version(ask.minimum);
}

// Mods that need another mod. The only finding with requirements, because only a mod can be fetched.
Finding missingMods(const QList<Need>& needs)
{
    Finding f;
    f.kind = QStringLiteral("dependency");
    QStringList names;
    for (const Need& need : needs) {
        f.requirements.append(need.ask);
        addCulprit(f, need.ask.requesterId);
        if (!names.contains(need.ask.name))
            names.append(need.ask.name);
    }
    const Need& first = needs.first();
    const Requirement& ask = first.ask;
    if (names.size() > 1)
        f.title = QObject::tr("Missing or outdated required mods: %1").arg(listed(names));
    else if (!first.there)
        f.title = QObject::tr("%1 is missing").arg(ask.name);
    else
        f.title = isTooOld(ask) ? QObject::tr("%1 is too old").arg(ask.name) : QObject::tr("%1 is the wrong version").arg(ask.name);

    const QString versions = readable(first.range);
    const QString wanted = versions.isEmpty() ? ask.name : QObject::tr("%1 %2").arg(ask.name, versions);
    f.explanation = !ask.present.isEmpty()
                        ? QObject::tr("%1 needs %2, and this instance has %3.").arg(ask.requesterName, wanted, ask.present)
                    : first.there ? QObject::tr("%1 needs %2, and the one in this instance cannot be used.").arg(ask.requesterName, wanted)
                                  : QObject::tr("%1 needs %2, which is not installed.").arg(ask.requesterName, wanted);
    f.explanation += QLatin1Char(' ') + QObject::tr("The loader stopped before the game could start.");
    f.suggestion = names.size() > 1 ? QObject::tr("Install or update the listed mods; the log's full text names the versions needed.")
                   : !first.there   ? QObject::tr("Get %1, made for this Minecraft version and mod loader.").arg(wanted)
                                    : QObject::tr("Change %1 to a version that %2 accepts.").arg(ask.name, ask.requesterName);
    if (!first.part.isEmpty()) {
        f.explanation = (first.there ? QObject::tr("%1 needs another version of %2, which is a part of %3.")
                                     : QObject::tr("%1 needs %2, a part of %3 that this instance does not have."))
                            .arg(ask.requesterName, first.part, ask.name) +
                        QLatin1Char(' ') + QObject::tr("The loader stopped before the game could start.");
        // The whole may well be there, in a version from before the piece was made.
        if (names.size() == 1 && !first.there) {
            f.title = QObject::tr("%1 is missing or too old").arg(ask.name);
            f.suggestion = QObject::tr("Get the newest %1 for this Minecraft version.").arg(ask.name);
        }
    }
    return f;
}

// Mods made for another Minecraft. Nothing to fetch by that name: the mod itself is what has to change.
Finding wrongGame(const QList<Need>& needs)
{
    Finding f;
    f.kind = QStringLiteral("mismatch");
    QStringList names;
    for (const Need& need : needs) {
        addCulprit(f, need.ask.requesterId);
        names.append(need.ask.requesterName);
    }
    names.removeDuplicates();
    const QString& name = needs.first().ask.requesterName;
    const QString& present = needs.first().ask.present;
    const QString range = readable(needs.first().range);
    f.title = names.size() > 1 ? QObject::tr("These mods are for another Minecraft version: %1").arg(listed(names))
                               : QObject::tr("%1 is for another Minecraft version").arg(name);
    if (needs.first().refuses || range.isEmpty()) {
        const QString refused = present.isEmpty() ? range : present;
        f.explanation = refused.isEmpty() ? QObject::tr("%1 was not made for the Minecraft version of this instance.").arg(name)
                                          : QObject::tr("%1 does not run on Minecraft %2.").arg(name, refused);
    } else {
        f.explanation = present.isEmpty() ? QObject::tr("%1 asks for Minecraft %2.").arg(name, range)
                                          : QObject::tr("%1 asks for Minecraft %2, and this instance is on %3.").arg(name, range, present);
    }
    f.suggestion = names.size() > 1
                       ? QObject::tr("Get the versions of these mods made for this instance's Minecraft, or play without them.")
                       : QObject::tr("Get the version of %1 made for this instance's Minecraft, or play without it.").arg(name);
    return f;
}

Finding wrongLoader(const QList<Need>& needs)
{
    Finding f;
    f.kind = QStringLiteral("mismatch");
    for (const Need& need : needs)
        addCulprit(f, need.ask.requesterId);
    const Need& first = needs.first();
    const QString loader = loaderName(first.ask.id);
    const QString& name = first.ask.requesterName;
    const QString& present = first.ask.present;
    const QString range = readable(first.range);
    if (first.absent && first.ask.id != QLatin1String("javafmllanguage")) {
        f.title = QObject::tr("%1 is made for %2").arg(name, loader);
        f.explanation = QObject::tr("This instance does not use %1, so the mod cannot start here.").arg(loader);
        f.suggestion = QObject::tr("Get the version of %1 made for this instance's mod loader, or play without it.").arg(name);
        return f;
    }
    f.title = QObject::tr("%1 needs another version of %2").arg(name, loader);
    if (first.refuses || range.isEmpty()) {
        const QString refused = present.isEmpty() ? range : present;
        f.explanation = refused.isEmpty() ? QObject::tr("It does not work with the one this instance uses.")
                                          : QObject::tr("It does not work with version %1.").arg(refused);
    } else {
        f.explanation = present.isEmpty() ? QObject::tr("It asks for version %1.").arg(range)
                                          : QObject::tr("It asks for version %1, and this instance has %2.").arg(range, present);
    }
    f.suggestion = QObject::tr("Change the version of %1 this instance uses. Your mods and worlds stay as they are.").arg(loader);
    return f;
}

// The Java release a mod asks for, 0 when it names none.
int javaAsked(const Need& need)
{
    static const QRegularExpression numberRe(QStringLiteral(R"(^(?:1\.)?(\d+))"));
    if (need.refuses)
        return 0;
    const Versions v = versionsIn(need.range);
    return numberRe.match(v.low.isEmpty() ? v.other : v.low).captured(1).toInt();
}

Finding wrongJava(const QList<Need>& needs)
{
    // The one that asks for the newest: an older Java would only bring the next crash.
    const Need& need =
        *std::max_element(needs.begin(), needs.end(), [](const Need& a, const Need& b) { return javaAsked(a) < javaAsked(b); });
    Finding f;
    f.kind = QStringLiteral("java");
    f.javaNeeded = javaAsked(need);
    const QString& name = need.ask.requesterName;
    const QString& present = need.ask.present;
    f.title = QObject::tr("This pack needs another Java");
    if (f.javaNeeded > 0) {
        f.explanation =
            present.isEmpty()
                ? QObject::tr("%1 needs Java %2.").arg(name, QString::number(f.javaNeeded))
                : QObject::tr("%1 needs Java %2, and the game was started with Java %3.").arg(name, QString::number(f.javaNeeded), present);
        f.suggestion = QObject::tr("Run this instance on Java %1.").arg(f.javaNeeded);
    } else {
        f.explanation = present.isEmpty() ? QObject::tr("%1 does not run on the Java the game was started with.").arg(name)
                                          : QObject::tr("%1 does not run on Java %2, which the game was started with.").arg(name, present);
        f.suggestion = QObject::tr("Pick another Java for this instance in its Java settings.");
    }
    return f;
}

// Two mods of which one says it cannot be in a pack with the other.
Finding clash(const QList<Need>& needs)
{
    Finding f;
    f.kind = QStringLiteral("mismatch");
    for (const Need& need : needs) {
        addCulprit(f, need.ask.requesterId);
        addCulprit(f, need.ask.id);
    }
    const Requirement& ask = needs.first().ask;
    const QString range = readable(needs.first().range);
    const QString refused = range.isEmpty() ? ask.name : QObject::tr("%1 %2").arg(ask.name, range);
    f.title = QObject::tr("%1 and %2 do not work together").arg(ask.requesterName, ask.name);
    f.explanation =
        ask.present.isEmpty()
            ? QObject::tr("%1 says it is incompatible with %2.").arg(ask.requesterName, refused)
            : QObject::tr("%1 says it is incompatible with %2, and this instance has %3.").arg(ask.requesterName, refused, ask.present);
    f.suggestion = QObject::tr("Update both. If that does not help, play without one of them.");
    return f;
}

}  // namespace

bool saysWhy(const Finding& finding)
{
    return rankOf(finding) == 0;
}

QList<Finding> analyzeFatalError(const QString& text)
{
    QList<Finding> findings;
    if (text.isEmpty())
        return findings;
    if (text.contains(QLatin1String("insufficient memory for the Java Runtime")) || text.contains(QLatin1String("Native memory allocation")) ||
        text.contains(QLatin1String("Out of Memory Error"))) {
        Finding f;
        f.kind = QStringLiteral("nativeMemory");
        f.title = (OnWindows ? QObject::tr("Windows ran out of memory to give Java") : QObject::tr("The computer ran out of memory to give Java"));
        f.explanation = QObject::tr(
            "Java asked the system for memory of its own and did not get it. That happens when the game is told it may take most of "
            "the PC's memory, so nothing is left over for Java itself.");
        f.suggestion = QObject::tr("Give the game less memory, or close other programs before you play.");
        findings.append(f);
        return findings;
    }
    static const QRegularExpression frame(QStringLiteral("Problematic frame:\\s*\\n#\\s*[CVJj]\\s+\\[([^\\]+]+)"));
    const auto match = frame.match(text);
    const QString library = match.hasMatch() ? match.captured(1).trimmed().toLower() : QString();
    QString maker;
    if (library.startsWith(QLatin1String("atio")) || library.startsWith(QLatin1String("atig")) || library.startsWith(QLatin1String("amdxx")))
        maker = QStringLiteral("AMD");
    else if (library.startsWith(QLatin1String("nvoglv")) || library.startsWith(QLatin1String("nvd3d")))
        maker = QStringLiteral("NVIDIA");
    else if (library.startsWith(QLatin1String("ig")) && library.contains(QLatin1String("icd")))
        maker = QStringLiteral("Intel");
    if (!maker.isEmpty() || library.startsWith(QLatin1String("lwjgl")) || library.startsWith(QLatin1String("glfw")) ||
        library.startsWith(QLatin1String("opengl32"))) {
        Finding f;
        f.kind = QStringLiteral("driver");
        f.driverMaker = maker;
        f.title = maker.isEmpty() ? QObject::tr("The graphics driver crashed the game") : QObject::tr("The %1 graphics driver crashed the game").arg(maker);
        f.explanation = QObject::tr("Java itself stopped inside %1, which belongs to the graphics driver. No mod setting changes that.").arg(match.captured(1).trimmed());
        f.suggestion = maker.isEmpty() ? QObject::tr("Update the graphics driver from the maker's site, then restart the PC.")
                                       : QObject::tr("Update the driver from %1's site, then restart the PC.").arg(maker);
        findings.append(f);
        return findings;
    }
    Finding f;
    f.kind = QStringLiteral("exception");
    f.title = QObject::tr("Java itself stopped");
    f.explanation = library.isEmpty() ? QObject::tr("The Java the game runs on hit a fatal error and closed without a crash report.")
                                      : QObject::tr("The Java the game runs on hit a fatal error inside %1 and closed without a crash report.").arg(match.captured(1).trimmed());
    f.suggestion = QObject::tr("Try another Java for this instance, or find the mod that sets it off.");
    findings.append(f);
    return findings;
}

bool endsInError(const QString& logText)
{
    // Only the end counts: an error early in a run that then went on to close cleanly is not a crash.
    const QString tail = logText.right(6000);
    const qsizetype stopped = std::max(tail.lastIndexOf(QLatin1String("Stopping!")), tail.lastIndexOf(QLatin1String("Stopping the server")));
    qsizetype error = tail.lastIndexOf(QLatin1String("Exception in thread \"main\""));
    error = std::max(error, tail.lastIndexOf(QLatin1String("/FATAL]")));
    error = std::max(error, tail.lastIndexOf(QLatin1String("Reported exception thrown!")));
    error = std::max(error, tail.lastIndexOf(QLatin1String("Encountered an unexpected exception")));
    return error >= 0 && error > stopped;
}

QList<Finding> analyze(const QString& logText, const QList<::Runtime::ModFile>& folder)
{
    QList<Finding> findings;
    const CrashTrace::Owners owners(folder);
    const QList<CrashTrace::Trace> crash = CrashTrace::crashIn(logText);
    // A log names mods by id; the mod's own title is what the player knows.
    const auto called = [&owners](const QString& id) {
        const QString file = owners.ofName(id);
        return file.isEmpty() ? id : owners.nameOf(file);
    };
    const auto idOrFile = [&owners](const QString& file) {
        const QString id = owners.idOf(file);
        return id.isEmpty() ? file : id;
    };

    // --- Out of memory -----------------------------------------------------
    if (logText.contains(QLatin1String("java.lang.OutOfMemoryError"))) {
        Finding f;
        f.kind = QStringLiteral("memory");
        f.title = QObject::tr("The game ran out of memory");
        f.explanation = QObject::tr(
            "Java hit its memory limit and the game could not continue. Big modpacks and high render distances need "
            "more memory than the default.");
        f.suggestion = QObject::tr(
            "Give the game more memory in this instance's settings. 6 to 8 GB suits large packs. Keep it under half of what "
            "the PC has.");
        place(f, logText, logText.lastIndexOf(QLatin1String("java.lang.OutOfMemoryError")));
        findings.append(f);
    }

    // --- Java 8 era loaders on a newer Java ---------------------------------
    if (logText.contains(QLatin1String("cannot be cast to class java.net.URLClassLoader")) ||
        logText.contains(QLatin1String("cannot be cast to java.net.URLClassLoader"))) {
        Finding f;
        f.kind = QStringLiteral("java");
        f.javaNeeded = 8;
        f.title = QObject::tr("This pack needs Java 8");
        f.explanation = QObject::tr("Its loader was written for Java 8 and cannot start on a newer Java, which is what this instance used.");
        f.suggestion = QObject::tr("Run this instance on Java 8.");
        place(f, logText, logText.indexOf(QLatin1String("java.net.URLClassLoader")));
        findings.append(f);
    }

    // --- Wrong Java version ------------------------------------------------
    {
        static const QRegularExpression classFileRe(
            QStringLiteral("class file version (\\d+)\\.0"));
        const auto match = classFileRe.match(logText);
        if (match.hasMatch() || logText.contains(QLatin1String("UnsupportedClassVersionError"))) {
            Finding f;
            f.kind = QStringLiteral("java");
            f.title = QObject::tr("This pack needs a newer Java than it was launched with");
            if (match.hasMatch()) {
                const int needed = javaVersionForClassFile(match.captured(1).toInt());
                f.javaNeeded = needed;
                f.explanation =
                    QObject::tr("Something in this instance was built for Java %1, but the instance launched with an "
                                "older Java, so the game refused to start.")
                        .arg(needed);
                f.suggestion = QObject::tr("Run this instance on Java %1. Portal can fetch it and picks it by itself when Java is set to automatic.").arg(needed);
            } else {
                f.explanation = QObject::tr(
                    "Something in this instance was built for a newer Java than the one it launched with, so the game "
                    "refused to start.");
                f.suggestion = QObject::tr("Pick a newer Java for this instance in its Java settings.");
            }
            place(f, logText, match.hasMatch() ? match.capturedStart() : logText.indexOf(QLatin1String("UnsupportedClassVersionError")));
            findings.append(f);
        }
    }

    // --- Mixin failures ----------------------------------------------------
    {
        static const QRegularExpression mixinFromModRe(
            QStringLiteral("[Mm]ixin (?:apply|transformation)[^\\n]{0,200}?(?:for|from) mod ([A-Za-z0-9_\\-]+)"));
        static const QRegularExpression mixinConfigRe(
            QStringLiteral("(?:MixinApplyError|MixinTransformerError|InvalidMixinException)[^\\n]{0,300}?([A-Za-z0-9_\\-]+)\\.mixins?\\.json"));
        Finding f;
        f.kind = QStringLiteral("mixin");
        const auto addFrom = [&f, &logText](const QRegularExpressionMatch& match) {
            if (f.at < 0)
                place(f, logText, match.capturedStart());
            addCulprit(f, match.captured(1));
        };
        auto it = mixinFromModRe.globalMatch(logText);
        while (it.hasNext())
            addFrom(it.next());
        auto configIt = mixinConfigRe.globalMatch(logText);
        while (configIt.hasNext())
            addFrom(configIt.next());
        if (!f.culprits.isEmpty() || logText.contains(QLatin1String("MixinApplyError")) ||
            logText.contains(QLatin1String("MixinTransformerError"))) {
            f.title = f.culprits.isEmpty()
                          ? QObject::tr("A mod's mixin failed to apply")
                          : QObject::tr("A mixin from %1 failed to apply").arg(called(f.culprits.first()));
            f.explanation = QObject::tr(
                "A mod tried to patch the game's code and the patch no longer fits, which usually means the mod is "
                "incompatible with your Minecraft version or with another installed mod.");
            f.suggestion = f.culprits.isEmpty()
                               ? QObject::tr("Update your mods, then disable recently added ones until the crash stops.")
                               : QObject::tr("Update %1 first; if there is no update, disable it and try again.")
                                     .arg(called(f.culprits.first()));
            if (f.at < 0)
                place(f, logText, firstOf(logText, { QStringLiteral("MixinApplyError"), QStringLiteral("MixinTransformerError") }));
            findings.append(f);
        }
    }

    // --- What mods need, and what they refuse --------------------------------
    {
        const QList<Need> needs = needsIn(logText);
        const auto pick = [&needs](const std::function<bool(const Need&)>& fits) {
            QList<Need> out;
            std::copy_if(needs.begin(), needs.end(), std::back_inserter(out), fits);
            return out;
        };
        // Minecraft, the loader and Java are asked for like mods, but no site has them as one.
        const auto isGame = [](const Need& n) { return n.ask.id == QLatin1String("minecraft"); };
        const auto isJava = [](const Need& n) { return n.ask.id == QLatin1String("java"); };
        const auto isLoader = [](const Need& n) { return !loaderName(n.ask.id).isEmpty(); };
        const auto isMod = [&](const Need& n) { return !isGame(n) && !isJava(n) && !isLoader(n); };

        const auto append = [&findings, &logText](Finding f, const QList<Need>& from) {
            place(f, logText, from.first().at);
            findings.append(f);
        };
        if (const auto mods = pick([&](const Need& n) { return isMod(n) && !n.refuses; }); !mods.isEmpty())
            append(missingMods(mods), mods);
        if (const auto game = pick(isGame); !game.isEmpty())
            append(wrongGame(game), game);
        if (const auto loader = pick(isLoader); !loader.isEmpty())
            append(wrongLoader(loader), loader);
        const bool javaSaid =
            std::any_of(findings.begin(), findings.end(), [](const Finding& f) { return f.kind == QLatin1String("java"); });
        if (const auto java = pick(isJava); !java.isEmpty() && !javaSaid)
            append(wrongJava(java), java);
        if (const auto clashes = pick([&](const Need& n) { return isMod(n) && n.refuses; }); !clashes.isEmpty())
            append(clash(clashes), clashes);

        // Libraries mods carry inside them, which Forge and NeoForge load once for all.
        static const QRegularExpression bundledRe(QStringLiteral(
            R"(Some mods have (?:requested conflicting versions of|agreed upon an acceptable version range for) ?: ([^\n]{1,200}?)(?:, but no jar [^\n]{0,80})?\. Requested by: ([^\n]+))"));
        static const QRegularExpression askerRe(QStringLiteral(R"(([a-z0-9_.-]+) - [\[(])"));
        const qsizetype bundledAt = logText.indexOf(QLatin1String("Some mods have "));
        const auto bundled = bundledAt < 0 ? QRegularExpressionMatch() : bundledRe.match(withoutColors(logText.mid(bundledAt, 20000)));
        if (bundled.hasMatch()) {
            Finding f;
            f.kind = QStringLiteral("mismatch");
            auto askers = askerRe.globalMatch(bundled.captured(2));
            while (askers.hasNext())
                addCulprit(f, askers.next().captured(1));
            f.title = QObject::tr("Some mods want different versions of %1").arg(bundled.captured(1));
            f.explanation = f.culprits.isEmpty()
                                ? QObject::tr("They include it themselves, and no version works for all of them.")
                                : QObject::tr("These include it themselves, and no version works for all of them: %1.").arg(listed(f.culprits));
            f.suggestion = QObject::tr("Update these mods. If that does not help, play without one of them.");
            place(f, logText, bundledAt);
            findings.append(f);
        }

        static const QStringList headings = { QStringLiteral("Unmet dependency listing"), QStringLiteral("DependencyResolutionException"),
                                              QStringLiteral("Missing or unsupported mandatory dependencies"),
                                              QStringLiteral("Missing mandatory dependencies") };
        if (needs.isEmpty() && !bundled.hasMatch() &&
            std::any_of(headings.begin(), headings.end(), [&logText](const QString& h) { return logText.contains(h); })) {
            Finding f;
            f.kind = QStringLiteral("dependency");
            f.title = QObject::tr("Some mods are missing required dependencies");
            f.explanation = QObject::tr("The mod loader refused to start because one or more mods need other mods that are not installed.");
            f.suggestion = QObject::tr("The log names them next to the words \"requires\" or \"depends\".");
            place(f, logText, firstOf(logText, headings));
            findings.append(f);
        }
    }

    // --- Duplicate mods -----------------------------------------------------
    {
        static const QRegularExpression duplicateRe(
            QStringLiteral("[Dd]uplicate mods? (?:found[:\\s]*)?['\"]?([a-z0-9_\\-]+)"));
        if (logText.contains(QLatin1String("DuplicateModsFoundException")) ||
            logText.contains(QLatin1String("duplicate mod")) || logText.contains(QLatin1String("Duplicate mod"))) {
            Finding f;
            f.kind = QStringLiteral("duplicate");
            auto it = duplicateRe.globalMatch(logText);
            while (it.hasNext())
                addCulprit(f, it.next().captured(1));
            f.title = QObject::tr("The same mod is installed twice");
            f.explanation = QObject::tr(
                "Two copies of one mod (usually an old version next to a new one) are in the mods folder, and the "
                "loader refuses to pick one.");
            f.suggestion = QObject::tr("Keep the newer of the two and remove the other.");
            place(f, logText, firstOf(logText, { QStringLiteral("DuplicateModsFoundException"), QStringLiteral("uplicate mod") }));
            findings.append(f);
        }
    }

    // --- Graphics driver / display init -------------------------------------
    if (logText.contains(QLatin1String("Pixel format not accelerated")) ||
        logText.contains(QLatin1String("WGL: The driver does not appear to support OpenGL")) ||
        logText.contains(QLatin1String("Failed to create display")) ||
        logText.contains(QLatin1String("GLFW error 65542"))) {
        Finding f;
        f.kind = QStringLiteral("driver");
        f.title = QObject::tr("Your graphics driver could not start the game");
        f.explanation = OnWindows ? QObject::tr(
            "The game could not create an OpenGL window. That is the graphics driver, not a mod, and it often "
            "appears after a Windows update replaces the GPU driver with a generic one.")
                                  : QObject::tr("The game could not create an OpenGL window. That is the graphics driver, not a mod.");
        f.suggestion = OnWindows ? QObject::tr(
            "Update your graphics driver from the GPU maker's site (NVIDIA/AMD/Intel), then reboot. On laptops, also "
            "make sure Java runs on the dedicated GPU in Windows graphics settings.")
                                 : QObject::tr("Install your system's updates, which bring the graphics driver, then restart the computer.");
        place(f, logText, firstOf(logText, { QStringLiteral("Pixel format not accelerated"), QStringLiteral("WGL: The driver does not appear"),
                                             QStringLiteral("Failed to create display"), QStringLiteral("GLFW error 65542") }));
        findings.append(f);
    }

    // --- One piece of code asks for another that is not there ---------------
    {
        // Mods try things out at the start and log it when they are not there. With a crash to read, only what it says counts.
        CrashTrace::Missing missing = CrashTrace::missingIn(crash, owners);
        if (!missing.found && crash.isEmpty()) {
            static const QRegularExpression missingRefRe(
                QStringLiteral("(java\\.lang\\.(?:NoSuchMethodError|NoClassDefFoundError|NoSuchFieldError|AbstractMethodError)): ([^\\n]{1,600})"));
            auto it = missingRefRe.globalMatch(logText);
            while (it.hasNext() && !missing.found) {
                const auto match = it.next();
                missing.what = CrashTrace::missingName(match.captured(1), match.captured(2).trimmed());
                missing.found = !missing.what.isEmpty();
                missing.at = match.capturedStart();
            }
        }
        if (missing.found) {
            Finding f;
            f.kind = QStringLiteral("mismatch");
            const QString& asks = missing.askedByName;
            const QString& has = missing.askedOfName;
            if (!asks.isEmpty())
                addCulprit(f, missing.askedBy.isEmpty() ? asks : idOrFile(missing.askedBy));
            if (!has.isEmpty())
                addCulprit(f, idOrFile(missing.askedOf));
            f.culpritFile = missing.askedBy.isEmpty() ? missing.askedOf : missing.askedBy;
            // Which of two that do not fit is the wrong one, the log cannot say.
            f.namedCause = false;
            if (!asks.isEmpty() && !has.isEmpty()) {
                f.title = QObject::tr("%1 and %2 do not fit together").arg(asks, has);
                f.explanation = QObject::tr("%1 calls something that this %2 does not have. One of the two is too old or too new for the other.").arg(asks, has);
                f.suggestion = QObject::tr("Update both. If it started after one of them was updated, put that one back.");
            } else if (!asks.isEmpty() && missing.ofGame) {
                f.title = QObject::tr("%1 does not fit this Minecraft version").arg(asks);
                f.explanation = QObject::tr("%1 calls something that this Minecraft does not have, so it was probably made for another version.").arg(asks);
                f.suggestion = QObject::tr("Get the version of %1 made for this instance's Minecraft, or play without it.").arg(asks);
            } else if (!asks.isEmpty() && missing.ofLoader) {
                f.title = QObject::tr("%1 does not fit this mod loader").arg(asks);
                f.explanation = QObject::tr("%1 calls something that this version of the mod loader does not have.").arg(asks);
                f.suggestion = QObject::tr("Update %1, or change the loader version this instance uses.").arg(asks);
            } else if (!asks.isEmpty()) {
                f.title = QObject::tr("%1 needs something that is not here").arg(asks);
                f.explanation = QObject::tr("It asked for code that no mod in this instance has (%1). It may need another mod, or another version of one that is here.").arg(missing.what);
                f.suggestion = QObject::tr("Update %1 first. Its page on Modrinth or CurseForge lists what it needs.").arg(asks);
            } else if (!has.isEmpty()) {
                f.title = QObject::tr("Something does not fit this version of %1").arg(has);
                f.explanation = QObject::tr("The game was asked for a part of %1 that this version of it does not have.").arg(has);
                f.suggestion = QObject::tr("Update the mods that work with %1. If it started after %1 was updated, put it back.").arg(has);
            } else {
                f.title = QObject::tr("Two mods (or a mod and the game) do not fit together");
                f.explanation = QObject::tr(
                    "A mod called code that does not exist in this setup (%1). That almost always means one mod was built "
                    "against a different version of another mod, of the loader, or of Minecraft.")
                                    .arg(missing.what);
                f.suggestion = QObject::tr(
                    "Update all mods to versions for this exact Minecraft and loader version. If it started after adding "
                    "or updating one mod, put that one back.");
            }
            place(f, logText, missing.at);
            findings.append(f);
        }
    }

    // --- A mod that failed while the loader built it -------------------------
    {
        // Forge and NeoForge, then Fabric and Quilt.
        static const QRegularExpression failedRe(QStringLiteral(
            "(?:Failed to create mod instance\\. ModID: |Could not execute entrypoint stage '[^'\\n]*' due to errors, provided by ')([a-z0-9_\\-]+)"));
        const auto match = failedRe.match(logText);
        if (match.hasMatch() && !isPlatform(match.captured(1))) {
            Finding f;
            f.kind = QStringLiteral("mixin");
            addCulprit(f, match.captured(1));
            f.title = QObject::tr("%1 failed while the game loaded it").arg(called(match.captured(1)));
            f.explanation = QObject::tr("The loader could not start this mod, so it stopped the game before the title screen.");
            f.suggestion = QObject::tr("Update %1 first; if there is no update, try without it.").arg(called(match.captured(1)));
            place(f, logText, match.capturedStart());
            findings.append(f);
        }
    }

    // --- A game that stood still until the player ended it ------------------
    if (const qsizetype at = logText.lastIndexOf(QLatin1String(Standstill::kHead)); at >= 0) {
        Finding f;
        f.kind = QStringLiteral("froze");
        // What it was waiting in is a fact. That it is the reason is not.
        f.namedCause = false;
        const CrashTrace::Place where = CrashTrace::placeOf(crash, owners);
        if (where.file.isEmpty()) {
            f.title = QObject::tr("The game stood still until you ended it");
            f.explanation = QObject::tr("There was no new picture for a minute or longer. Nothing says which mod it was waiting for.");
            f.suggestion = QObject::tr("If it happens again, look at what was changed last.");
        } else {
            addCulprit(f, idOrFile(where.file));
            f.culpritFile = where.file;
            f.title = QObject::tr("The game stood still until you ended it, waiting in %1").arg(where.mod);
            f.explanation = QObject::tr("It was running code of this mod when it stopped answering. That is where it waited, not always why.");
            f.suggestion = QObject::tr("Update %1 if there is a newer version; if not, try without it.").arg(where.mod);
        }
        place(f, logText, where.at >= 0 ? where.at : at);
        findings.append(f);
    }

    // --- A mod the report suspects, and where it happened --------------------
    {
        // Forge 1.19 and later write who it suspects; the line is the mod's own name and id.
        static const QRegularExpression suspectedRe(QStringLiteral("Suspected Mods?:\\s*\\n?\\s*([^\\n(]{1,80}?) \\(([a-z0-9_\\-]+)\\)"));
        // NeoForge frames carry the mod and its jar: "at TRANSFORMER/supplementaries@4.5.20/net.meh... ~[supplementaries-....jar%23412!/".
        static const QRegularExpression frameRe(QStringLiteral("\\tat TRANSFORMER/([a-z0-9_\\-]+)@[^/\\s]+/[^\\n]*?~\\[([^\\]%!]+\\.jar)"));
        // Two names for one mod ("iris" and iris-1.8.jar) are one mod.
        const auto fileOf = [&owners](const Finding& f) { return !f.culpritFile.isEmpty() ? f.culpritFile : f.culprits.isEmpty() ? QString() : owners.ofName(f.culprits.first()); };
        const auto toldOf = [&](const QString& mod, const QString& file) {
            return std::any_of(findings.cbegin(), findings.cend(), [&](const Finding& f) { return f.culprits.contains(mod) || (!file.isEmpty() && fileOf(f) == file); });
        };
        // When the loader or Java says why the game stopped, whose code was running at that moment says nothing.
        const bool plain = std::any_of(findings.cbegin(), findings.cend(), [](const Finding& f) {
            return f.kind != QLatin1String("mixin") && (f.kind != QLatin1String("mismatch") || f.namedCause);
        });
        const auto suspected = suspectedRe.match(logText);
        const bool suspects = suspected.hasMatch() && !isPlatform(suspected.captured(2));
        if (!plain && suspects && !toldOf(suspected.captured(2), owners.ofName(suspected.captured(2)))) {
            Finding f;
            f.kind = QStringLiteral("inside");
            addCulprit(f, suspected.captured(2));
            f.title = QObject::tr("Minecraft names %1 as the cause").arg(called(suspected.captured(2)));
            f.explanation = QObject::tr("The crash report lists it as the suspect.");
            f.suggestion = QObject::tr("Update %1 if there is a newer version; if not, try without it.").arg(called(suspected.captured(2)));
            place(f, logText, suspected.capturedStart(2));
            findings.append(f);
        }
        CrashTrace::Place where = CrashTrace::placeOf(crash, owners);
        const bool named = std::any_of(findings.cbegin(), findings.cend(), [](const Finding& f) { return !f.culprits.isEmpty(); });
        if (where.mod.isEmpty() && crash.isEmpty() && !named) {
            // Not a crash report, but lines that carry their mods: only the first error counts, what comes later is usually
            // the same crash told again.
            const qsizetype first = logText.indexOf(QLatin1String("\tat "));
            auto it = frameRe.globalMatch(first < 0 ? QString() : logText.mid(first, 40000));
            while (it.hasNext()) {
                const auto match = it.next();
                if (isPlatform(match.captured(1)))
                    continue;
                const QString file = owners.ofName(match.captured(1));
                where = { file.isEmpty() ? match.captured(2).trimmed() : file, file.isEmpty() ? match.captured(1) : owners.nameOf(file), first + match.capturedStart(1) };
                break;
            }
        }
        const QString id = where.file.isEmpty() ? where.mod : owners.isEmpty() ? where.mod : idOrFile(where.file);
        if (!plain && !where.mod.isEmpty() && !isPlatform(id) && !toldOf(id, where.file)) {
            Finding f;
            f.kind = QStringLiteral("inside");
            f.namedCause = false;
            addCulprit(f, id);
            if (!f.culprits.isEmpty()) {
                f.culpritFile = where.file;
                f.title = QObject::tr("The crash happened inside %1").arg(where.mod);
                f.explanation = QObject::tr("It is the first mod in the error's trail, which is where the trouble showed, not always where it began.");
                f.suggestion = QObject::tr("Update %1 if there is a newer version; if not, try without it.").arg(where.mod);
                place(f, logText, where.at);
                findings.append(f);
            }
        }
        // One lookup for all of them, so the row, the button and the note mean the same file.
        if (!owners.isEmpty()) {
            for (Finding& f : findings)
                f.culpritFile = fileOf(f);
        }
    }

    // --- Ended in an error without a report ---------------------------------
    if (findings.isEmpty() && endsInError(logText)) {
        static const QRegularExpression exceptionRe(QStringLiteral("(?:Exception in thread \"main\" |Caused by: )?([a-zA-Z_$][\\w.$]*(?:Exception|Error)(?::[^\\n]{0,160})?)"));
        const qsizetype at = std::max(logText.lastIndexOf(QLatin1String("Exception in thread \"main\"")), logText.lastIndexOf(QLatin1String("Reported exception thrown!")));
        const auto match = exceptionRe.match(logText, std::max<qsizetype>(0, at));
        Finding f;
        f.kind = QStringLiteral("exception");
        f.title = QObject::tr("The game stopped with an error before it could write a crash report");
        f.explanation = match.hasMatch() ? QObject::tr("The last thing it said was: %1").arg(match.captured(1).trimmed())
                                         : QObject::tr("The log ends in an error and nothing after it.");
        f.suggestion = QObject::tr("Nothing in the log names a mod, so the way to find one is to switch mods off until it stops.");
        place(f, logText, match.hasMatch() ? match.capturedStart(1) : at >= 0 ? at : logText.lastIndexOf(QLatin1String("/FATAL]")));
        findings.append(f);
    }

    std::stable_sort(findings.begin(), findings.end(), [](const Finding& a, const Finding& b) { return rankOf(a) < rankOf(b); });
    return findings;
}

}  // namespace CrashAnalyzer
