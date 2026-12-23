// SPDX-License-Identifier: GPL-3.0-only
#include "HelpReport.h"

#include <QCoreApplication>
#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <optional>

namespace PortalSocial {

namespace {

struct Words {
    Q_DECLARE_TR_FUNCTIONS(HelpReport)
};

constexpr int kMostProjects = 60;

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

bool matches(const char* pattern, const QString& text)
{
    return QRegularExpression(QRegularExpression::anchoredPattern(str(pattern)), QRegularExpression::UseUnicodePropertiesOption).match(text).hasMatch();
}

QJsonArray list(const QStringList& all, int most)
{
    return QJsonArray::fromStringList(all.mid(0, most));
}

QStringList projects(const QJsonValue& from, int most = kMostProjects)
{
    QStringList out;
    for (const QJsonValue& one : from.toArray()) {
        if (const QString id = one.toString(); out.size() < most && matches("m:[A-Za-z0-9]{8}|c:\\d{1,12}", id))
            out.append(id);
    }
    return out;
}

int number(const QJsonObject& from, const char* key, int least, int most, int otherwise)
{
    const int value = from.value(str(key)).toInt(otherwise);
    return value < least || value > most ? otherwise : value;
}

QString seconds(int ms)
{
    return ms < 950 ? Words::tr("%1 seconds").arg(QLocale().toString(ms / 1000.0, 'f', 2)) : ms < 9500 ? Words::tr("%1 seconds").arg(QLocale().toString(ms / 1000.0, 'f', 1)) : Words::tr("%1 seconds").arg(qRound(ms / 1000.0));
}
// "It stood still 37 times in 90 minutes, and the longest took 1.8 seconds"
QString stoodStill(const HelpReport& one)
{
    const QString time = Words::tr("%Ln minutes", "", one.played);
    return one.pauses == 1 ? Words::tr("It stood still once in %1, for %2").arg(time, seconds(one.longest))
                           : Words::tr("It stood still %Ln times in %1, and the longest took %2", "", one.pauses).arg(time, seconds(one.longest));
}

// Held at a number of frames by the player's own setting, and reaching it: that is no trouble.
bool heldBack(const HelpReport& one)
{
    return one.frames > 0 && one.fps * 10 >= one.frames * 9;
}

// Too short a time says nothing.
constexpr int kEnough = 10;
bool standsStill(const HelpReport& one)
{
    return one.played >= kEnough && (one.pauses * 60 >= one.played * 6 || (one.longest >= 2000 && one.pauses > 1));
}

// Of a cause a few are enough; where it says what is sent, each one is named.
constexpr int kAFew = 4;
QString names(const QStringList& all, const NameOf& nameOf, qsizetype most = kAFew)
{
    QStringList out;
    for (const QString& one : all.mid(0, most))
        out.append(nameOf(one));
    if (all.size() > most)
        out.append(Words::tr("%1 more").arg(all.size() - most));
    return out.join(str(", "));
}

QString gigabytes(int mb)
{
    const double gb = mb / 1024.0;
    return Words::tr("%1 GB").arg(QLocale().toString(gb, 'f', std::abs(gb - qRound(gb)) < 0.05 ? 0 : 1));
}

// Which fields belong to a line that can be taken out.
const QHash<QString, QStringList>& groups()
{
    static const QHash<QString, QStringList> all{
        { str("game"), { str("minecraft"), str("loader"), str("loaderVersion"), str("java") } },
        { str("pack"), { str("version"), str("newest"), str("more"), str("less"), str("off"), str("apart"), str("compared"), str("others"), str("mods") } },
        { str("memory"), { str("given"), str("memory") } },
        { str("processor"), { str("processor"), str("threads") } },
        { str("chips"), { str("chips"), str("used") } },
        { str("settings"), { str("render"), str("simulation"), str("frames"), str("vsync"), str("shader") } },
        { str("start"), { str("start") } },
        { str("pauses"), { str("played"), str("fps"), str("low"), str("pauses"), str("collecting"), str("longest") } },
        { str("ended"), { str("ended"), str("suspects"), str("otherSuspects") } },
    };
    return all;
}

}  // namespace

QString plainWords(const QString& text)
{
    QString out;
    for (const QChar letter : text) {
        const bool fine = letter.isLetterOrNumber() || QStringLiteral(" ()+.,_-").contains(letter);
        out.append(fine ? letter : QLatin1Char(' '));
    }
    return out.simplified().left(64).trimmed();
}

QJsonObject HelpReport::json() const
{
    QJsonObject out;
    const auto say = [&out](const char* key, const QJsonValue& value, bool there) {
        if (there)
            out.insert(str(key), value);
    };
    say("minecraft", minecraft, !minecraft.isEmpty());
    say("loader", loader, !loader.isEmpty());
    say("loaderVersion", loaderVersion, !loaderVersion.isEmpty());
    say("java", java, java >= 5);
    say("version", version, version >= 0);
    say("newest", newest, newest >= 0 && version >= 0);
    say("more", list(more, kMostProjects), !more.isEmpty());
    say("less", list(less, kMostProjects), !less.isEmpty());
    say("off", list(off, kMostProjects), !off.isEmpty());
    say("apart", list(apart, kMostProjects), !apart.isEmpty());
    say("compared", true, compared && version >= 0);
    say("others", others, others > 0);
    say("mods", mods, mods > 0);
    say("given", given, given > 0);
    say("memory", memory, memory > 0);
    say("processor", processor, !processor.isEmpty());
    say("threads", threads, threads > 0);
    say("chips", list(chips, 4), !chips.isEmpty());
    say("used", used, !used.isEmpty());
    say("render", render, render >= 2);
    say("simulation", simulation, simulation >= 2);
    say("frames", frames, settings && frames > 0);
    say("vsync", vsync, settings);
    say("shader", shader, settings);
    say("start", start, start > 0);
    say("played", played, played > 0);
    say("fps", fps, played > 0);
    say("low", low, played > 0);
    say("pauses", pauses, played > 0);
    say("collecting", collecting, played > 0);
    say("longest", longest, played > 0);
    say("ended", ended, !ended.isEmpty());
    say("suspects", list(suspects, 10), !suspects.isEmpty());
    say("otherSuspects", otherSuspects, otherSuspects > 0);
    say("left", QJsonArray::fromStringList(leftOut), !leftOut.isEmpty());
    return out;
}

HelpReport HelpReport::read(const QJsonObject& from)
{
    HelpReport out;
    const auto word = [&](const char* key, const char* pattern) {
        const QString value = from.value(str(key)).toString();
        return matches(pattern, value) ? value : QString();
    };
    const auto chip = [](const QJsonValue& value) { return plainWords(value.toString()); };
    out.minecraft = word("minecraft", "[\\w. -]{1,32}");
    out.loader = word("loader", "vanilla|fabric|forge|neoforge|quilt");
    out.loaderVersion = word("loaderVersion", "[\\w.+-]{1,48}");
    out.java = number(from, "java", 5, 99, 0);
    out.version = number(from, "version", 0, 1000000, -1);
    out.newest = number(from, "newest", 0, 1000000, -1);
    out.more = projects(from.value(str("more")));
    out.less = projects(from.value(str("less")));
    out.off = projects(from.value(str("off")));
    out.apart = projects(from.value(str("apart")));
    out.compared = from.value(str("compared")).toBool();
    out.others = number(from, "others", 0, 2000, 0);
    out.mods = number(from, "mods", 0, 2000, 0);
    out.given = number(from, "given", 0, 1 << 20, 0);
    out.memory = number(from, "memory", 0, 1 << 24, 0);
    out.processor = chip(from.value(str("processor")));
    out.threads = number(from, "threads", 1, 1024, 0);
    for (const QJsonValue& one : from.value(str("chips")).toArray()) {
        if (out.chips.size() < 4)
            out.chips.append(chip(one));
    }
    out.used = chip(from.value(str("used")));
    out.render = number(from, "render", 2, 256, 0);
    out.simulation = number(from, "simulation", 2, 256, 0);
    out.frames = number(from, "frames", 0, 1000, 0);
    out.settings = from.value(str("vsync")).isBool();
    out.vsync = from.value(str("vsync")).toBool();
    out.shader = from.value(str("shader")).toBool();
    out.start = number(from, "start", 0, 7200, 0);
    out.played = number(from, "played", 0, 6000, 0);
    if (out.played > 0) {
        out.fps = number(from, "fps", 0, 2000, 0);
        out.low = number(from, "low", 0, 2000, 0);
        out.pauses = number(from, "pauses", 0, 100000, 0);
        out.collecting = std::min(out.pauses, number(from, "collecting", 0, 100000, 0));
        out.longest = number(from, "longest", 0, 600000, 0);
    }
    out.ended = word("ended", "fine|crash|memory|system|graphics|mods|java");
    out.suspects = projects(from.value(str("suspects")), 10);
    out.otherSuspects = number(from, "otherSuspects", 0, 100, 0);
    for (const QJsonValue& one : from.value(str("left")).toArray())
        out.leftOut.append(one.toString().left(20));
    return out;
}

HelpReport HelpReport::without(const QStringList& chosen) const
{
    QJsonObject body = json();
    QStringList gone;
    for (const QString& group : chosen) {
        for (const QString& field : groups().value(group)) {
            body.remove(field);
            gone.append(field);
        }
    }
    body.remove(str("left"));
    HelpReport out = read(body);
    out.leftOut = gone;
    return out;
}

HelpReport HelpReport::crashOnly() const
{
    QStringList rest = groups().keys();
    rest.removeAll(str("ended"));
    rest.sort();
    HelpReport out = without(rest);
    out.version = version;
    out.newest = newest;
    out.leftOut.removeAll(str("version"));
    out.leftOut.removeAll(str("newest"));
    return out;
}

bool HelpReport::isCrashOnly() const
{
    return version >= 0 && !ended.isEmpty() && ended != QLatin1String("fine") && leftOut.contains(str("compared")) && !leftOut.contains(str("version"));
}

QList<HelpLine> helpLines(const HelpReport& one, const NameOf& nameOf)
{
    QList<HelpLine> out;
    const auto all = [&nameOf](const QStringList& projects) { return names(projects, nameOf, projects.size()); };
    const auto say = [&out](const char* group, const QStringList& parts) {
        const QStringList said = [&parts] {
            QStringList kept = parts;
            kept.removeAll(QString());
            return kept;
        }();
        if (!said.isEmpty())
            out.append({ str(group), said.join(str(". ")) + QLatin1Char('.') });
    };
    const QString ended = one.ended == QLatin1String("fine")       ? Words::tr("The last game closed normally")
                          : one.ended == QLatin1String("memory")   ? Words::tr("The last game ran out of memory")
                          : one.ended == QLatin1String("graphics") ? Words::tr("The last game crashed in the graphics driver")
                          : one.ended == QLatin1String("mods")     ? Words::tr("The last game crashed over a mod")
                          : one.ended == QLatin1String("java")     ? Words::tr("The last game crashed over its Java")
                          : one.ended == QLatin1String("system")   ? Words::tr("The last game stopped because the PC had no memory left")
                          : one.ended == QLatin1String("crash")    ? Words::tr("The last game crashed")
                                                                   : QString();
    say("ended", { ended, one.suspects.isEmpty() ? QString() : Words::tr("The report points at %1").arg(all(one.suspects)),
                   one.otherSuspects == 0 ? QString() : Words::tr("It points at %Ln mods no site lists", "", one.otherSuspects) });
    say("pack", { one.version < 0 ? QString() : one.newest < 0 ? Words::tr("Version %1 of the pack").arg(one.version) : one.newest > one.version ? Words::tr("Version %1 of the pack, the newest is %2").arg(one.version).arg(one.newest) : Words::tr("Version %1 of the pack, the newest").arg(one.version),
                  one.version < 0 || one.leftOut.contains(str("compared")) ? QString() : !one.compared ? Words::tr("What is different from it could not be found out") : one.less.isEmpty() && one.off.isEmpty() && one.apart.isEmpty() && one.more.isEmpty() && one.others == 0 ? Words::tr("Nothing is added, missing or on another version") : QString(),
                  one.less.isEmpty() ? QString() : Words::tr("Missing: %1").arg(all(one.less)), one.off.isEmpty() ? QString() : Words::tr("Switched off: %1").arg(all(one.off)),
                  one.apart.isEmpty() ? QString() : Words::tr("On another version: %1").arg(all(one.apart)), one.more.isEmpty() ? QString() : Words::tr("Added: %1").arg(all(one.more)),
                  one.others == 0 ? QString() : Words::tr("%Ln more files that no site lists", "", one.others),
                  one.mods == 0 ? QString() : Words::tr("%Ln mods in all", "", one.mods) });
    if (!one.minecraft.isEmpty() || !one.loader.isEmpty() || !one.loaderVersion.isEmpty() || one.java > 0) {
        const QString loader = one.loader.isEmpty() ? QString() : one.loader == QLatin1String("vanilla") ? Words::tr("no mod loader") : one.loader == QLatin1String("neoforge") ? str("NeoForge") : one.loader.at(0).toUpper() + one.loader.mid(1);
        QStringList parts{ one.minecraft.isEmpty() ? QString() : str("Minecraft ") + one.minecraft, (loader + QLatin1Char(' ') + one.loaderVersion).trimmed(), one.java > 0 ? str("Java ") + QString::number(one.java) : QString() };
        parts.removeAll(QString());
        say("game", { parts.join(str(", ")) });
    }
    if (one.memory > 0 || one.given > 0) {
        say("memory", { one.given > 0 && one.memory > 0 ? Words::tr("The game may take %1 of %2").arg(gigabytes(one.given), gigabytes(one.memory))
                        : one.given > 0                 ? Words::tr("The game may take %1").arg(gigabytes(one.given))
                                                        : Words::tr("%1 of memory").arg(gigabytes(one.memory)) });
    }
    say("chips", { one.chips.isEmpty() ? QString() : Words::tr("Graphics: %1").arg(one.chips.join(str(", "))), one.used.isEmpty() ? QString() : Words::tr("The game ran on %1").arg(one.used) });
    if (!one.processor.isEmpty() || one.threads > 0)
        say("processor", { one.processor.isEmpty() ? QString() : Words::tr("Processor: %1").arg(one.processor), one.threads == 0 ? QString() : Words::tr("It does %Ln things at a time", "", one.threads) });
    if (one.render > 0 || one.simulation > 0 || one.settings) {
        say("settings", { one.render > 0 ? Words::tr("Sees %1 chunks far").arg(one.render) : QString(), one.simulation > 0 ? Words::tr("%1 chunks are alive").arg(one.simulation) : QString(),
                          !one.settings ? QString() : one.shader ? Words::tr("A shader is on") : Words::tr("No shader"),
                          !one.settings ? QString() : one.vsync ? Words::tr("VSync is on") : Words::tr("VSync is off"),
                          !one.settings ? QString() : one.frames > 0 ? Words::tr("Held at %1 frames a second at most").arg(one.frames) : Words::tr("No limit on frames") });
    }
    if (one.start > 0)
        say("start", { Words::tr("It takes %Ln seconds to the title screen", "", one.start) });
    if (one.played > 0) {
        say("pauses", { Words::tr("In the last games it ran at %1 frames a second, and at %2 in the slow moments").arg(one.fps).arg(one.low),
                        one.pauses == 0 ? Words::tr("It never stood still") : stoodStill(one),
                        one.pauses == 0 ? QString() : one.collecting == 0 ? Words::tr("None of that was Java tidying its memory") : one.collecting == one.pauses ? Words::tr("That was Java tidying its memory") : Words::tr("%1 of those times it was Java tidying its memory").arg(one.collecting) });
    }
    return out;
}

QJsonObject HelpFix::json() const
{
    QJsonObject out{ { str("do"), what } };
    if (to.isValid())
        out.insert(str("to"), QJsonValue::fromVariant(to));
    return out;
}

QList<HelpFix> HelpFix::read(const QJsonArray& from)
{
    QList<HelpFix> out;
    for (const QJsonValue& value : from) {
        const QJsonObject one = value.toObject();
        const QString what = one.value(str("do")).toString();
        const QJsonValue to = one.value(str("to"));
        HelpFix fix{ what, {} };
        if (what == QLatin1String("memory") && to.toInt() >= 512 && to.toInt() <= 65536)
            fix.to = to.toInt();
        else if ((what == QLatin1String("render") || what == QLatin1String("simulation")) && to.toInt() >= 2 && to.toInt() <= 64)
            fix.to = to.toInt();
        else if (what == QLatin1String("off") && matches("m:[A-Za-z0-9]{8}|c:\\d{1,12}", to.toString()))
            fix.to = to.toString();
        else if (what != QLatin1String("pack") && what != QLatin1String("chip") && what != QLatin1String("java") && what != QLatin1String("shader"))
            continue;
        if (out.size() < 6)
            out.append(fix);
    }
    return out;
}

Chip chipKind(const QString& name)
{
    const auto has = [&](const char* pattern) { return QRegularExpression(str(pattern), QRegularExpression::CaseInsensitiveOption).match(name).hasMatch(); };
    if (name.isEmpty())
        return Chip::Unknown;
    if (has("GeForce|\\bRTX\\b|\\bGTX\\b|Quadro|Radeon\\s*(TM)?\\s*(RX|Pro|R[579]\\s)|Intel.*Arc.*\\b[AB]\\d{3}\\b"))
        return Chip::Discrete;
    if (has("Intel.*(UHD|HD|Iris|Graphics)|Radeon\\s*(TM)?\\s*(Graphics|Vega|\\d{3}M)|AMD Radeon.*Graphics|\\bAdreno\\b"))
        return Chip::Integrated;
    return Chip::Unknown;
}

bool saysHow(const HelpReport& report)
{
    return !report.ended.isEmpty() || report.played >= kEnough;
}

bool runsWell(const HelpReport& report)
{
    return (report.ended.isEmpty() || report.ended == QLatin1String("fine")) && !standsStill(report) && (report.played < kEnough || report.fps >= 45 || heldBack(report));
}

QList<HelpCause> helpCauses(const HelpReport& theirs, const HelpReport& mine, const NameOf& nameOf, const QList<HelpReport>& others)
{
    using Sure = HelpCause::Sure;
    // Everybody it runs well for. Only a report that says how it ends or runs can tell that.
    QList<HelpReport> well;
    for (const HelpReport& one : QList<HelpReport>{ mine } + others) {
        if (saysHow(one) && runsWell(one))
            well.append(one);
    }
    // What the ones it runs well for have there, the middle one: a single odd PC says little.
    const auto usual = [&well](int HelpReport::*field) {
        QList<int> all;
        for (const HelpReport& one : std::as_const(well)) {
            if (one.*field > 0)
                all.append(one.*field);
        }
        std::sort(all.begin(), all.end());
        return all.isEmpty() ? 0 : all.at((all.size() - 1) / 2);
    };
    QList<HelpCause> out;
    const bool crashed = !theirs.ended.isEmpty() && theirs.ended != QLatin1String("fine");
    // The game said itself what stopped it: another version of the pack is then only something to know.
    const bool explained = QStringList{ str("memory"), str("system"), str("java"), str("graphics") }.contains(theirs.ended);
    const Sure byPack = crashed && !explained ? Sure::Likely : Sure::Maybe;
    const auto fix = [](const char* what, const QVariant& to = {}) { return HelpFix{ str(what), to }; };
    // Two causes never ask for the same thing twice.
    const auto asked = [&out](const char* what) {
        return std::any_of(out.cbegin(), out.cend(), [what = str(what)](const HelpCause& cause) { return std::any_of(cause.fixes.cbegin(), cause.fixes.cend(), [&](const HelpFix& one) { return one.what == what; }); });
    };

    // Another pack than everybody else's explains a crash better than any PC does, and is put right in one press.
    if (theirs.version >= 0 && theirs.newest > theirs.version) {
        out.append({ str("old"), byPack, Words::tr("They play an older version of the pack"),
                     Words::tr("They have version %1 and the newest is %2.").arg(theirs.version).arg(theirs.newest), { fix("pack") } });
    } else if (const QStringList missing = theirs.less + theirs.off; !missing.isEmpty() || !theirs.apart.isEmpty()) {
        out.append({ str("apart"), byPack, Words::tr("Their pack is not like yours"),
                     missing.isEmpty() ? Words::tr("On another version: %1.").arg(names(theirs.apart, nameOf)) : Words::tr("Missing or switched off: %1.").arg(names(missing, nameOf)), { fix("pack") } });
    }
    if (crashed) {
        // A mod they added themselves, and the report names it.
        for (const QString& suspect : theirs.suspects) {
            if (theirs.more.contains(suspect)) {
                // One of several names in it is only one of several.
                out.prepend({ str("added"), theirs.suspects.size() + theirs.otherSuspects == 1 ? Sure::Likely : Sure::Maybe, Words::tr("%1 is not in the pack, and the crash points at it").arg(nameOf(suspect)), Words::tr("They added it themselves."), { fix("off", suspect) } });
                break;
            }
        }
        if (theirs.ended == QLatin1String("memory")) {
            // Room for the system stays: half the PC's memory, and never more than a pack has use for.
            const int room = theirs.memory > 0 ? std::min(theirs.memory / 2, 12288) : 0;
            const int wanted = std::max(mine.given, theirs.given + 2048) / 512 * 512;
            const int to = std::min(room / 512 * 512, wanted);
            if (theirs.given > 0 && to > theirs.given)
                out.prepend({ str("memory"), Sure::Likely, Words::tr("The game has too little memory"), Words::tr("It may take %1 and ran out. Their PC has %2.").arg(gigabytes(theirs.given), gigabytes(theirs.memory)), { fix("memory", to) } });
            else
                out.prepend({ str("memoryFull"), Sure::Likely, Words::tr("The game ran out of memory, and their PC has no more to give"), Words::tr("A shorter view and no shader make it need less."),
                              theirs.render > 8 ? QList<HelpFix>{ fix("render", 8) } : QList<HelpFix>{} });
        }
        if (theirs.ended == QLatin1String("system")) {
            // The game's own share was not the trouble: there was nothing left beside it.
            const int half = theirs.memory / 2 / 512 * 512;
            out.prepend({ str("system"), Sure::Likely, Words::tr("Their PC had no memory left"), theirs.given > 0 && theirs.memory > 0 ? Words::tr("The game may take %1 of %2, and other programs need some too.").arg(gigabytes(theirs.given), gigabytes(theirs.memory)) : Words::tr("Closing other programs first leaves the game more."),
                          theirs.given > half && half >= 2048 ? QList<HelpFix>{ fix("memory", half) } : QList<HelpFix>{} });
        }
        if (theirs.ended == QLatin1String("java"))
            out.prepend({ str("java"), Sure::Likely, Words::tr("The game runs on the wrong Java"), theirs.java > 0 ? Words::tr("It ran on Java %1.").arg(theirs.java) : Words::tr("Portal can get the one it needs."), { fix("java") } });
        if (theirs.ended == QLatin1String("graphics"))
            out.append({ str("driver"), Sure::Maybe, Words::tr("The graphics driver crashed"), Words::tr("A newer driver from the maker of their graphics chip often cures that."), theirs.shader ? QList<HelpFix>{ fix("shader") } : QList<HelpFix>{} });
        if (!theirs.more.isEmpty() && std::none_of(out.cbegin(), out.cend(), [](const HelpCause& one) { return one.key == QLatin1String("added"); }))
            out.append({ str("more"), Sure::Maybe, Words::tr("They have mods the pack doesn't have"), Words::tr("Added: %1.").arg(names(theirs.more, nameOf)), theirs.more.size() == 1 ? QList<HelpFix>{ fix("off", theirs.more.constFirst()) } : QList<HelpFix>{} });
    }

    // A mod nobody else has is worth more of a look when it runs well without. Only of those whose report says that
    // they have the pack and nothing beside it.
    const auto only = std::count_if(well.cbegin(), well.cend(), [](const HelpReport& one) { return one.version >= 0 && one.compared && one.more.isEmpty() && one.others == 0; });
    if (crashed && only > 0) {
        for (HelpCause& cause : out) {
            if (cause.key == QLatin1String("more"))
                cause.why += QLatin1Char(' ') + Words::tr("It runs well for %Ln friends who have only the pack.", "", static_cast<int>(only));
        }
    }
    // The picture stands still. Whether that is Java tidying up was measured, so it isn't guessed at.
    if (standsStill(theirs)) {
        const int often = usual(&HelpReport::given);
        if (theirs.collecting * 2 >= theirs.pauses) {
            const int room = theirs.memory > 0 ? std::min(theirs.memory / 2, 12288) / 512 * 512 : 0;
            const int to = std::min(room, std::max(often, theirs.given + 2048) / 512 * 512);
            QString why = Words::tr("%1. Times it was for memory: %2.").arg(stoodStill(theirs)).arg(theirs.collecting);
            if (theirs.given > 0)
                why += QLatin1Char(' ') + Words::tr("The game may take %1.").arg(gigabytes(theirs.given));
            if (often > theirs.given && theirs.given > 0)
                why += QLatin1Char(' ') + Words::tr("Where it runs well it may take %1.").arg(gigabytes(often));
            out.append({ str("tidying"), Sure::Likely, Words::tr("The game stands still while Java tidies its memory"), why,
                         theirs.given > 0 && to > theirs.given && !asked("memory") ? QList<HelpFix>{ fix("memory", to) } : QList<HelpFix>{} });
        } else {
            const int far = usual(&HelpReport::render);
            QList<HelpFix> fixes;
            QString why = Words::tr("%1. Java had little to do with it.").arg(stoodStill(theirs));
            if (far > 0 && theirs.render > far) {
                why += QLatin1Char(' ') + Words::tr("They see %1 chunks far, and where it runs well it is %2.").arg(theirs.render).arg(far);
                fixes.append(fix("render", std::max(8, far)));
            }
            if (theirs.more.size() == 1 && !asked("off")) {
                why += QLatin1Char(' ') + Words::tr("%1 is not in the pack.").arg(nameOf(theirs.more.constFirst()));
                fixes.append(fix("off", theirs.more.constFirst()));
            } else if (!theirs.more.isEmpty()) {
                why += QLatin1Char(' ') + Words::tr("Not in the pack: %1.").arg(names(theirs.more, nameOf));
            }
            out.append({ str("still"), Sure::Maybe, Words::tr("The game stands still now and then"), why, fixes });
        }
    }
    // Another Java than everybody it runs well for.
    if (const int java = usual(&HelpReport::java); theirs.java > 0 && java > 0 && java != theirs.java && theirs.ended != QLatin1String("java") &&
                                                   std::all_of(well.cbegin(), well.cend(), [java](const HelpReport& one) { return one.java == 0 || one.java == java; }))
        out.append({ str("java"), Sure::Maybe, Words::tr("The game runs on another Java"), Words::tr("It ran on Java %1, and on Java %2 where it runs well.").arg(theirs.java).arg(java), { fix("java") } });

    // Slow, or it would be: the chip comes first, because next to it nothing else matters.
    const Chip used = chipKind(theirs.used);
    const bool better = std::any_of(theirs.chips.cbegin(), theirs.chips.cend(), [](const QString& chip) { return chipKind(chip) == Chip::Discrete; });
    if (used == Chip::Integrated && better)
        out.append({ str("chip"), Sure::Likely, Words::tr("The game runs on the slower of two graphics chips"), Words::tr("It ran on %1.").arg(theirs.used), { fix("chip") } });
    const bool weak = used == Chip::Integrated || (used == Chip::Unknown && !theirs.chips.isEmpty() && !better && std::all_of(theirs.chips.cbegin(), theirs.chips.cend(), [](const QString& chip) { return chipKind(chip) == Chip::Integrated; }));
    if (weak && !better && theirs.shader)
        out.append({ str("shader"), Sure::Likely, Words::tr("A shader is on, and their graphics chip is a small one"), Words::tr("Without it the game runs several times faster on such a chip."), { fix("shader") } });
    if (theirs.render > 12 && !asked("render") && (weak || (mine.render > 0 && theirs.render >= mine.render + 8))) {
        out.append({ str("far"), weak ? Sure::Likely : Sure::Maybe, Words::tr("They see very far"), mine.render > 0 ? Words::tr("%1 chunks, and you see %2.").arg(theirs.render).arg(mine.render) : Words::tr("%1 chunks.").arg(theirs.render),
                     { fix("render", weak ? 8 : std::max(8, std::min(mine.render, 12))) } });
    }
    if (theirs.ended != QLatin1String("memory") && theirs.ended != QLatin1String("system") && theirs.given > 0) {
        if (!asked("memory") && mine.given > 0 && theirs.given * 3 < mine.given * 2 && theirs.memory >= theirs.given * 2 + 4096)
            out.append({ str("less"), Sure::Maybe, Words::tr("The game has less memory than yours"), Words::tr("%1, and yours has %2.").arg(gigabytes(theirs.given), gigabytes(mine.given)), { fix("memory", std::min(mine.given, theirs.memory / 2) / 512 * 512) } });
        else if (theirs.memory > 0 && theirs.given * 4 > theirs.memory * 3)
            out.append({ str("much"), Sure::Likely, Words::tr("The game may take almost all of their memory"), Words::tr("%1 of %2. Windows then moves memory to the drive, which makes everything stutter.").arg(gigabytes(theirs.given), gigabytes(theirs.memory)),
                         { fix("memory", std::max(2048, theirs.memory / 2 / 512 * 512)) } });
    }
    // Slow, with nothing above to blame: at least it says how slow, next to the others.
    if (const int fps = usual(&HelpReport::fps); out.isEmpty() && theirs.played >= kEnough && theirs.fps > 0 && theirs.fps < 45 && !heldBack(theirs) && fps >= theirs.fps * 2) {
        const int far = usual(&HelpReport::render);
        out.append({ str("slow"), Sure::Maybe, Words::tr("The game is slow on their PC"), Words::tr("It ran at %1 frames a second, and at %2 where it runs well.").arg(theirs.fps).arg(fps),
                     theirs.render > 8 ? QList<HelpFix>{ fix("render", far > 0 && far < theirs.render ? std::max(8, far) : 8) } : QList<HelpFix>{} });
    }
    std::stable_sort(out.begin(), out.end(), [](const HelpCause& a, const HelpCause& b) { return a.sure < b.sure; });
    return out;
}

void readGameOptions(const QString& options, HelpReport* into)
{
    QHash<QString, QString> all;
    for (const QString& line : options.split(QLatin1Char('\n'))) {
        const qsizetype at = line.indexOf(QLatin1Char(':'));
        if (at > 0)
            all.insert(line.left(at).trimmed(), line.mid(at + 1).trimmed());
    }
    if (all.isEmpty())
        return;
    into->settings = true;
    into->render = std::clamp(all.value(str("renderDistance")).toInt(), 0, 256);
    into->simulation = std::clamp(all.value(str("simulationDistance")).toInt(), 0, 256);
    into->vsync = all.value(str("enableVsync")) == QLatin1String("true");
    // 260 is the game's word for no limit.
    const int frames = all.value(str("maxFps")).toInt();
    into->frames = frames >= 260 ? 0 : std::max(frames, 0);
}

QStringList suspectFiles(const QStringList& named, const QList<Runtime::ModFile>& mods)
{
    const auto same = [](const QString& a, const QString& b) { return !a.isEmpty() && a.compare(b, Qt::CaseInsensitive) == 0; };
    const auto says = [&same](const QMap<QString, QList<Runtime::ModSays>>& all, const QString& name) {
        return std::any_of(all.cbegin(), all.cend(), [&](const QList<Runtime::ModSays>& list) {
            return std::any_of(list.cbegin(), list.cend(), [&](const Runtime::ModSays& one) { return same(one.id, name) || same(one.name, name) || one.provides.contains(name, Qt::CaseInsensitive); });
        });
    };
    QStringList out;
    for (const QString& raw : named) {
        const QString name = raw.section(QLatin1Char('/'), -1).section(QLatin1Char('\\'), -1).trimmed();
        QStringList found;
        const auto look = [&](const auto& is) {
            for (const Runtime::ModFile& mod : mods) {
                if (found.size() < 2 && mod.on && is(mod))
                    found.append(mod.fileName);
            }
        };
        if (name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive)) {
            look([&](const Runtime::ModFile& mod) { return same(mod.fileName, name); });
        } else {
            look([&](const Runtime::ModFile& mod) { return says(mod.says.mods, name); });
            // A library another mod brings along: that mod, when it is the only one.
            if (found.isEmpty())
                look([&](const Runtime::ModFile& mod) { return says(mod.says.inside, name); });
        }
        if (found.size() == 1 && !out.contains(found.constFirst()))
            out.append(found.constFirst());
    }
    return out;
}

QString chipNamedIn(const QString& log)
{
    static const QList<QRegularExpression> places{
        // Sodium and others write it at the start, the game's own crash report in its list of the system.
        QRegularExpression(str("OpenGL Renderer:\\s*([^\\r\\n]+)")),
        QRegularExpression(str("GL_RENDERER\\W+([^\\r\\n]+)")),
        QRegularExpression(str("Backend API:\\s*([^\\r\\n]+?)(?:\\s+GL version|\\r|\\n|$)")),
        QRegularExpression(str("GL info:\\s*' Vendor: '[^']*' Version: '[^']*' Renderer: '([^']+)'")),
    };
    for (const QRegularExpression& place : places) {
        if (const auto match = place.match(log); match.hasMatch()) {
            // "NVIDIA GeForce RTX 3080/PCIe/SSE2": what follows says nothing about the chip.
            return plainWords(match.captured(1).section(QLatin1Char('/'), 0, 0));
        }
    }
    return {};
}

}  // namespace PortalSocial
