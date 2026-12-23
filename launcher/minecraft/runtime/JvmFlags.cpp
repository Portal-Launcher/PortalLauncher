// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/JvmFlags.h"

#include <QRegularExpression>
#include <QSet>

#include <optional>

namespace Runtime {

namespace {

constexpr FlagKind B = FlagKind::Boolean;
constexpr FlagKind V = FlagKind::Value;
constexpr FlagKind H = FlagKind::Heap;

// keys, ranges and wording live here and nowhere else
const QList<FlagSpec>& table()
{
    static const QList<FlagSpec> s_table = {
        // every Java takes these, even one nobody can identify
        { QLatin1String("Xms"), H, 0, 0, false, true, QLatin1String("Heap the JVM starts with") },
        { QLatin1String("Xmx"), H, 0, 0, false, true, QLatin1String("Largest heap the JVM may grow to") },

        { QLatin1String("UseG1GC"), B, 8, 0, false, true, QLatin1String("Selects the G1 collector") },
        // production ready from 15; before that it was experimental and needed an unlock
        { QLatin1String("UseZGC"), B, 15, 0, false, true, QLatin1String("Selects ZGC, pauses well under a millisecond") },
        // Java 21 and 22 need it for the generational mode. 23 makes generational the default and the flag only warns
        // (24 ignores it), and later versions may reject it, so it is never passed on 23 or newer.
        { QLatin1String("ZGenerational"), B, 21, 22, false, true, QLatin1String("Generational mode of ZGC") },
        { QLatin1String("UseCompactObjectHeaders"), B, 25, 0, false, true,
          QLatin1String("Smaller object headers, about 10 to 20 percent less heap") },
        { QLatin1String("UseStringDeduplication"), B, 18, 0, false, true, QLatin1String("Shares identical strings, helps big packs") },
        { QLatin1String("AlwaysPreTouch"), B, 8, 0, false, true, QLatin1String("Touches the heap at start so play does not page fault") },
        { QLatin1String("UnlockExperimentalVMOptions"), B, 8, 0, false, true,
          QLatin1String("Lets the experimental G1 knobs below be set") },
        { QLatin1String("ParallelRefProcEnabled"), B, 8, 0, false, true, QLatin1String("Processes references on several threads") },
        { QLatin1String("DisableExplicitGC"), B, 8, 0, false, true, QLatin1String("Ignores System.gc() calls from mods") },
        { QLatin1String("PerfDisableSharedMem"), B, 8, 0, false, true,
          QLatin1String("Stops the JVM writing performance counters to disk") },

        { QLatin1String("MaxGCPauseMillis"), V, 8, 0, false, true, QLatin1String("G1 pause goal") },
        { QLatin1String("G1NewSizePercent"), V, 8, 0, true, true, QLatin1String("Smallest share of the heap for new objects") },
        { QLatin1String("G1MaxNewSizePercent"), V, 8, 0, true, true, QLatin1String("Largest share of the heap for new objects") },
        { QLatin1String("G1HeapRegionSize"), V, 8, 0, false, true, QLatin1String("G1 region size") },
        { QLatin1String("G1ReservePercent"), V, 8, 0, false, true, QLatin1String("Heap kept free so promotion does not fail") },
        { QLatin1String("G1HeapWastePercent"), V, 8, 0, false, true,
          QLatin1String("Garbage G1 tolerates before it cleans up old regions") },
        { QLatin1String("G1MixedGCCountTarget"), V, 8, 0, false, true, QLatin1String("Mixed collections spread over this many pauses") },
        { QLatin1String("InitiatingHeapOccupancyPercent"), V, 8, 0, false, true,
          QLatin1String("Heap fill at which G1 starts a concurrent cycle") },
        { QLatin1String("G1MixedGCLiveThresholdPercent"), V, 8, 0, true, true,
          QLatin1String("Regions fuller than this are left alone in mixed collections") },
        // obsolete from Java 20, where it only prints a warning on every launch (the launcher's own preset stops at 19 too)
        { QLatin1String("G1RSetUpdatingPauseTimePercent"), V, 8, 19, false, true, QLatin1String("Time share for remembered set updates") },
        { QLatin1String("SurvivorRatio"), V, 8, 0, false, true, QLatin1String("Size of survivor spaces") },
        { QLatin1String("MaxTenuringThreshold"), V, 8, 0, false, true,
          QLatin1String("Collections an object survives before it is promoted") },
        { QLatin1String("ParallelGCThreads"), V, 8, 0, false, true, QLatin1String("Threads for stop the world collection work") },
        { QLatin1String("ConcGCThreads"), V, 8, 0, false, true, QLatin1String("Threads for concurrent collection work") },

        // needs the Lock pages in memory right on Windows, so it is the user's decision and never automatic
        { QLatin1String("UseLargePages"), B, 8, 0, false, false, QLatin1String("Large memory pages, fewer TLB misses") },
    };
    return s_table;
}

}  // namespace

const QList<FlagSpec>& jvmFlagTable()
{
    return table();
}

const FlagSpec* findJvmFlag(const QString& key)
{
    for (const FlagSpec& flag : table()) {
        if (flag.key == key)
            return &flag;
    }
    return nullptr;
}

bool flagAllowedOn(const FlagSpec& flag, int javaMajor)
{
    if (javaMajor < flag.minJava)
        return false;
    return flag.maxJava == 0 || javaMajor <= flag.maxJava;
}

QString renderBooleanFlag(const FlagSpec& flag, bool on)
{
    return QStringLiteral("-XX:%1%2").arg(on ? QLatin1Char('+') : QLatin1Char('-')).arg(flag.key);
}

QString renderValueFlag(const FlagSpec& flag, const QString& value)
{
    return QStringLiteral("-XX:%1=%2").arg(flag.key, value);
}

QString renderHeapFlag(const FlagSpec& flag, qint64 mib)
{
    return QStringLiteral("-%1%2m").arg(flag.key).arg(mib);
}

JvmArg parseJvmArg(const QString& text)
{
    JvmArg arg;
    arg.text = text;

    static const QRegularExpression s_xx(QStringLiteral("^-XX:([+-])?([A-Za-z0-9_]+)(?:=(.*))?$"));
    static const QRegularExpression s_x(QStringLiteral("^-(X[A-Za-z]+)(.*)$"));
    static const QRegularExpression s_define(QStringLiteral("^-D([^=]+)(?:=(.*))?$"));

    if (const QRegularExpressionMatch match = s_xx.match(text); match.hasMatch()) {
        arg.key = match.captured(2);
        arg.value = match.captured(3);
        if (!match.captured(1).isEmpty()) {
            arg.isBoolean = true;
            arg.on = match.captured(1) == QLatin1String("+");
        }
        return arg;
    }
    if (const QRegularExpressionMatch match = s_x.match(text); match.hasMatch()) {
        arg.key = match.captured(1);
        arg.value = match.captured(2);
        return arg;
    }
    if (const QRegularExpressionMatch match = s_define.match(text); match.hasMatch()) {
        arg.key = QStringLiteral("D:") + match.captured(1);
        arg.value = match.captured(2);
        return arg;
    }
    arg.key = text;
    return arg;
}

std::optional<qint64> parseMemoryMiB(const QString& text)
{
    static const QRegularExpression s_regex(QStringLiteral("^(\\d+)([kKmMgG]?)$"));
    const QRegularExpressionMatch match = s_regex.match(text.trimmed());
    if (!match.hasMatch())
        return std::nullopt;
    bool ok = false;
    const qint64 number = match.captured(1).toLongLong(&ok);
    if (!ok)
        return std::nullopt;
    const QString unit = match.captured(2).toLower();
    if (unit == QLatin1String("g"))
        return number * 1024;
    if (unit == QLatin1String("m"))
        return number;
    if (unit == QLatin1String("k"))
        return number / 1024;
    return number / (1024 * 1024);
}

qint64 heapLimitMiB(const QStringList& args)
{
    qint64 limit = 0;
    for (const QString& text : args) {
        const JvmArg arg = parseJvmArg(text);
        if (arg.key != QLatin1String("Xmx") && arg.key != QLatin1String("MaxHeapSize"))
            continue;
        if (const auto mib = parseMemoryMiB(arg.value); mib && *mib > 0)
            limit = *mib;
    }
    return limit;
}

QStringList heapFor32Bit(const QStringList& args)
{
#ifdef Q_OS_WIN
    // A program has 2 GB there, cut in pieces by the libraries in it.
    constexpr qint64 LargestMiB = 1536;
    constexpr qint64 RoomForMiB = 1024;
#else
    constexpr qint64 LargestMiB = 3072;
    constexpr qint64 RoomForMiB = 2048;
#endif
    if (heapLimitMiB(args) <= LargestMiB)
        return args;
    QStringList out;
    for (const QString& text : args) {
        const JvmArg arg = parseJvmArg(text);
        const bool shortForm = arg.key == QLatin1String("Xmx") || arg.key == QLatin1String("Xms");
        const bool longForm = arg.key == QLatin1String("MaxHeapSize") || arg.key == QLatin1String("InitialHeapSize");
        const auto mib = shortForm || longForm ? parseMemoryMiB(arg.value) : std::nullopt;
        if (!mib || *mib <= RoomForMiB)
            out.append(text);
        else if (shortForm)
            out.append(QStringLiteral("-%1%2m").arg(arg.key).arg(RoomForMiB));
        else
            out.append(QStringLiteral("-XX:%1=%2m").arg(arg.key).arg(RoomForMiB));
    }
    return out;
}

bool selectsGarbageCollector(const QString& arg)
{
    // the launcher's own test is "-XX:\+Use\w*GC" on the joined string; a minus counts too, since
    // turning a collector off is still a decision about collectors, and OpenJ9 has its own spelling
    static const QRegularExpression s_regex(QStringLiteral("^-XX:[+-]Use\\w*GC$"));
    return s_regex.match(arg).hasMatch() || arg.startsWith(QLatin1String("-Xgcpolicy:"));
}

bool isCollectorKey(const QString& key)
{
    static const QSet<QString> s_known = {
        QStringLiteral("ParallelRefProcEnabled"), QStringLiteral("MaxGCPauseMillis"),
        QStringLiteral("DisableExplicitGC"),      QStringLiteral("InitiatingHeapOccupancyPercent"),
        QStringLiteral("SurvivorRatio"),          QStringLiteral("MaxTenuringThreshold"),
        QStringLiteral("ParallelGCThreads"),      QStringLiteral("ConcGCThreads"),
        QStringLiteral("ZGenerational"),          QStringLiteral("ZUncommit"),
        QStringLiteral("ZUncommitDelay"),         QStringLiteral("ZCollectionInterval"),
        QStringLiteral("SoftMaxHeapSize"),
    };
    if (s_known.contains(key))
        return true;
    if (key.startsWith(QLatin1String("G1")) || key.startsWith(QLatin1String("Shenandoah")))
        return true;
    return key.startsWith(QLatin1String("Use")) && key.endsWith(QLatin1String("GC"));
}

}  // namespace Runtime
