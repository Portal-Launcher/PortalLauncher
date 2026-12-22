// SPDX-License-Identifier: GPL-3.0-only
#include "HelpReport.h"

#include <QCoreApplication>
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

QString names(const QStringList& all, const NameOf& nameOf)
{
    QStringList out;
    for (const QString& one : all.mid(0, 4))
        out.append(nameOf(one));
    if (all.size() > 4)
        out.append(Words::tr("%1 more").arg(all.size() - 4));
    return out.join(str(", "));
}

QString gigabytes(int mb)
{
    const double gb = mb / 1024.0;
    return Words::tr("%1 GB").arg(QString::number(gb, 'f', std::abs(gb - qRound(gb)) < 0.05 ? 0 : 1));
}

// Which fields belong to a line that can be taken out.
const QHash<QString, QStringList>& groups()
{
    static const QHash<QString, QStringList> all{
        { str("game"), { str("minecraft"), str("loader"), str("loaderVersion"), str("java") } },
        { str("pack"), { str("version"), str("newest"), str("more"), str("less"), str("off"), str("apart"), str("others"), str("mods") } },
        { str("memory"), { str("given"), str("memory") } },
        { str("processor"), { str("processor"), str("threads") } },
        { str("chips"), { str("chips"), str("used") } },
        { str("settings"), { str("render"), str("simulation"), str("frames"), str("vsync"), str("shader") } },
        { str("start"), { str("start") } },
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
    say("newest", newest, newest >= 0);
    say("more", list(more, kMostProjects), !more.isEmpty());
    say("less", list(less, kMostProjects), !less.isEmpty());
    say("off", list(off, kMostProjects), !off.isEmpty());
    say("apart", list(apart, kMostProjects), !apart.isEmpty());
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

QList<HelpLine> helpLines(const HelpReport& one, const NameOf& nameOf)
{
    QList<HelpLine> out;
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
    say("ended", { ended, one.suspects.isEmpty() ? QString() : Words::tr("The report points at %1").arg(names(one.suspects, nameOf)),
                   one.otherSuspects > 0 ? Words::tr("It points at a mod no site lists") : QString() });
    say("pack", { one.version < 0 ? QString() : one.newest > one.version ? Words::tr("Version %1 of the pack, the newest is %2").arg(one.version).arg(one.newest) : Words::tr("Version %1 of the pack, the newest").arg(one.version),
                  one.less.isEmpty() ? QString() : Words::tr("Missing: %1").arg(names(one.less, nameOf)), one.off.isEmpty() ? QString() : Words::tr("Switched off: %1").arg(names(one.off, nameOf)),
                  one.apart.isEmpty() ? QString() : Words::tr("On another version: %1").arg(names(one.apart, nameOf)), one.more.isEmpty() ? QString() : Words::tr("Added: %1").arg(names(one.more, nameOf)),
                  one.others == 0 ? QString() : one.others == 1 ? Words::tr("1 more file that no site lists") : Words::tr("%1 more files that no site lists").arg(one.others) });
    if (!one.minecraft.isEmpty()) {
        const QString loader = one.loader.isEmpty() || one.loader == QLatin1String("vanilla") ? QString() : one.loader == QLatin1String("neoforge") ? str("NeoForge") : one.loader.at(0).toUpper() + one.loader.mid(1);
        say("game", { str("Minecraft ") + one.minecraft + (loader.isEmpty() ? QString() : str(", ") + loader + QLatin1Char(' ') + one.loaderVersion) + (one.java > 0 ? str(", Java ") + QString::number(one.java) : QString()) });
    }
    if (one.memory > 0 || one.given > 0) {
        say("memory", { one.given > 0 && one.memory > 0 ? Words::tr("The game may take %1 of %2").arg(gigabytes(one.given), gigabytes(one.memory))
                        : one.given > 0                 ? Words::tr("The game may take %1").arg(gigabytes(one.given))
                                                        : Words::tr("%1 of memory").arg(gigabytes(one.memory)) });
    }
    say("chips", { one.chips.isEmpty() ? QString() : Words::tr("Graphics: %1").arg(one.chips.join(str(", "))), one.used.isEmpty() ? QString() : Words::tr("The game ran on %1").arg(one.used) });
    if (!one.processor.isEmpty())
        say("processor", { one.processor });
    if (one.render > 0 || one.settings) {
        say("settings", { one.render > 0 ? Words::tr("Sees %1 chunks far").arg(one.render) : QString(), one.simulation > 0 ? Words::tr("%1 chunks are alive").arg(one.simulation) : QString(),
                          !one.settings ? QString() : one.shader ? Words::tr("A shader is on") : Words::tr("No shader"),
                          one.settings && one.vsync ? Words::tr("VSync is on") : one.settings && one.frames > 0 && one.frames < 60 ? Words::tr("Held at %1 frames a second").arg(one.frames) : QString() });
    }
    if (one.start > 0)
        say("start", { one.start < 100 ? Words::tr("It takes %1 seconds to the title screen").arg(one.start) : Words::tr("It takes %1 minutes to the title screen").arg(qRound(one.start / 60.0)) });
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

QList<HelpCause> helpCauses(const HelpReport& theirs, const HelpReport& mine, const NameOf& nameOf)
{
    using Sure = HelpCause::Sure;
    QList<HelpCause> out;
    const bool crashed = !theirs.ended.isEmpty() && theirs.ended != QLatin1String("fine");
    const auto fix = [](const char* what, const QVariant& to = {}) { return HelpFix{ str(what), to }; };

    // Another pack than everybody else's explains a crash better than any PC does, and is put right in one press.
    if (theirs.version >= 0 && theirs.newest > theirs.version) {
        out.append({ str("old"), crashed ? Sure::Likely : Sure::Maybe, Words::tr("They play an older version of the pack"),
                     Words::tr("They have version %1 and the newest is %2.").arg(theirs.version).arg(theirs.newest), { fix("pack") } });
    } else if (const QStringList missing = theirs.less + theirs.off; !missing.isEmpty() || !theirs.apart.isEmpty()) {
        out.append({ str("apart"), crashed ? Sure::Likely : Sure::Maybe, Words::tr("Their pack is not like yours"),
                     missing.isEmpty() ? Words::tr("On another version: %1.").arg(names(theirs.apart, nameOf)) : Words::tr("Missing or switched off: %1.").arg(names(missing, nameOf)), { fix("pack") } });
    }
    if (crashed) {
        // A mod they added themselves, and the report names it.
        for (const QString& suspect : theirs.suspects) {
            if (theirs.more.contains(suspect)) {
                out.prepend({ str("added"), Sure::Likely, Words::tr("%1 is not in the pack, and the crash points at it").arg(nameOf(suspect)), Words::tr("They added it themselves."), { fix("off", suspect) } });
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

    // Slow, or it would be: the chip comes first, because next to it nothing else matters.
    const Chip used = chipKind(theirs.used);
    const bool better = std::any_of(theirs.chips.cbegin(), theirs.chips.cend(), [](const QString& chip) { return chipKind(chip) == Chip::Discrete; });
    if (used == Chip::Integrated && better)
        out.append({ str("chip"), Sure::Likely, Words::tr("The game runs on the slower of two graphics chips"), Words::tr("It ran on %1.").arg(theirs.used), { fix("chip") } });
    const bool weak = used == Chip::Integrated || (used == Chip::Unknown && !theirs.chips.isEmpty() && !better && std::all_of(theirs.chips.cbegin(), theirs.chips.cend(), [](const QString& chip) { return chipKind(chip) == Chip::Integrated; }));
    if (weak && !better && theirs.shader)
        out.append({ str("shader"), Sure::Likely, Words::tr("A shader is on, and their graphics chip is a small one"), Words::tr("Without it the game runs several times faster on such a chip."), { fix("shader") } });
    if (theirs.render > 12 && (weak || (mine.render > 0 && theirs.render >= mine.render + 8))) {
        out.append({ str("far"), weak ? Sure::Likely : Sure::Maybe, Words::tr("They see very far"), mine.render > 0 ? Words::tr("%1 chunks, and you see %2.").arg(theirs.render).arg(mine.render) : Words::tr("%1 chunks.").arg(theirs.render),
                     { fix("render", weak ? 8 : std::max(8, std::min(mine.render, 12))) } });
    }
    if (theirs.ended != QLatin1String("memory") && theirs.ended != QLatin1String("system") && theirs.given > 0) {
        if (mine.given > 0 && theirs.given * 3 < mine.given * 2 && theirs.memory >= theirs.given * 2 + 4096)
            out.append({ str("less"), Sure::Maybe, Words::tr("The game has less memory than yours"), Words::tr("%1, and yours has %2.").arg(gigabytes(theirs.given), gigabytes(mine.given)), { fix("memory", std::min(mine.given, theirs.memory / 2) / 512 * 512) } });
        else if (theirs.memory > 0 && theirs.given * 4 > theirs.memory * 3)
            out.append({ str("much"), Sure::Likely, Words::tr("The game may take almost all of their memory"), Words::tr("%1 of %2. Windows then moves memory to the drive, which makes everything stutter.").arg(gigabytes(theirs.given), gigabytes(theirs.memory)),
                         { fix("memory", std::max(2048, theirs.memory / 2 / 512 * 512)) } });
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
