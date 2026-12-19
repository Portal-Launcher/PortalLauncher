// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/JvmPolicy.h"

#include <QHash>
#include <QSet>

#include <algorithm>

#include "minecraft/runtime/McVersion.h"

namespace Runtime {

namespace {

constexpr qint64 DefaultHeapCapMiB = 10 * 1024;
constexpr qint64 ZgcMinRamMiB = 12 * 1024;
constexpr qint64 ZgcMinHeapMiB = 4 * 1024;
constexpr qint64 SystemReserveMiB = 4 * 1024;
constexpr int SystemReservePercent = 35;
constexpr qint64 HeapStepMiB = 256;

QString gib(qint64 mib)
{
    return formatMiB(mib);
}

// where the heap goes for a given number of mods: anchors worked out from what big packs ask for
// (a 100 mod pack runs well in 5 GB, the biggest kitchen-sink packs want 8 to 10), with straight
// lines in between so one more mod never moves the answer by a lot
qint64 heapForMods(int mods)
{
    static const struct {
        int mods;
        qint64 mib;
    } s_anchors[] = { { 1, 3072 }, { 10, 3072 }, { 50, 4096 }, { 100, 5120 }, { 200, 6656 }, { 300, 8192 }, { 400, 9216 }, { 500, 10240 } };
    if (mods <= s_anchors[0].mods)
        return s_anchors[0].mib;
    const int count = static_cast<int>(sizeof(s_anchors) / sizeof(s_anchors[0]));
    for (int i = 1; i < count; ++i) {
        if (mods <= s_anchors[i].mods) {
            const qint64 span = s_anchors[i].mods - s_anchors[i - 1].mods;
            const qint64 into = mods - s_anchors[i - 1].mods;
            return s_anchors[i - 1].mib + (s_anchors[i].mib - s_anchors[i - 1].mib) * into / span;
        }
    }
    return s_anchors[count - 1].mib;
}

qint64 roundDown(qint64 mib)
{
    return std::max<qint64>(HeapStepMiB * 2, (mib / HeapStepMiB) * HeapStepMiB);
}

/** Collects Portal's arguments, enforcing the flag table and the user's own choices. */
class Builder {
   public:
    Builder(const JvmFacts& facts, JvmPlan& plan) : m_facts(facts), m_plan(plan)
    {
        for (const QString& text : facts.userArgs) {
            const JvmArg arg = parseJvmArg(text);
            m_userKeys.insert(arg.key, text);
        }
    }

    int decide(const QString& topic, const QString& text)
    {
        m_plan.decisions.append({ topic, text, {} });
        return static_cast<int>(m_plan.decisions.size()) - 1;
    }

    bool addBool(const char* key, bool on, int decision)
    {
        const FlagSpec* spec = admit(QString::fromLatin1(key));
        return spec && push(*spec, renderBooleanFlag(*spec, on), decision);
    }

    bool addValue(const char* key, const QString& value, int decision)
    {
        const FlagSpec* spec = admit(QString::fromLatin1(key));
        return spec && push(*spec, renderValueFlag(*spec, value), decision);
    }

    bool addHeap(const char* key, qint64 mib, int decision)
    {
        const FlagSpec* spec = admit(QString::fromLatin1(key));
        return spec && push(*spec, renderHeapFlag(*spec, mib), decision);
    }

    /** True when the user's arguments already carry this key. */
    bool userHas(const char* key) const { return m_userKeys.contains(QString::fromLatin1(key)); }
    /** The user's whole argument for this key, empty if they have none. */
    QString userArg(const char* key) const { return m_userKeys.value(QString::fromLatin1(key)); }

    /** Puts the unlock in front of the first experimental flag, once. */
    void unlockIfNeeded(int decision)
    {
        int first = -1;
        for (int i = 0; i < m_plan.args.size(); ++i) {
            const FlagSpec* spec = findJvmFlag(m_plan.args.at(i).key);
            if (spec && spec->experimental) {
                first = i;
                break;
            }
        }
        if (first < 0)
            return;
        const FlagSpec* unlock = findJvmFlag(QStringLiteral("UnlockExperimentalVMOptions"));
        if (!unlock || !flagAllowedOn(*unlock, m_facts.javaMajor))
            return;
        // it goes in even when the user passed it too: their copy may sit after ours, and Java 8
        // wants it in front of the flags it unlocks
        const QString text = renderBooleanFlag(*unlock, true);
        m_plan.args.insert(first, { text, unlock->key, decision });
        m_plan.decisions[decision].args.append(text);
    }

   private:
    const FlagSpec* admit(const QString& key)
    {
        const FlagSpec* spec = findJvmFlag(key);
        if (!spec)
            return nullptr;
        if (!flagAllowedOn(*spec, m_facts.javaMajor))
            return nullptr;
        for (const JvmPlan::Arg& have : m_plan.args) {
            if (have.key == key)
                return nullptr;
        }
        if (m_userKeys.contains(key)) {
            m_plan.decisions.append({ QStringLiteral("user"),
                                      QStringLiteral("You already set %1 yourself, so Portal left it alone.").arg(m_userKeys.value(key)),
                                      {} });
            return nullptr;
        }
        return spec;
    }

    bool push(const FlagSpec& spec, const QString& text, int decision)
    {
        m_plan.args.append({ text, spec.key, decision });
        m_plan.decisions[decision].args.append(text);
        return true;
    }

    const JvmFacts& m_facts;
    JvmPlan& m_plan;
    QHash<QString, QString> m_userKeys;
};

}  // namespace

JavaFlavor javaFlavorFromVendor(const QString& vendor)
{
    const QString lower = vendor.toLower();
    if (lower.contains(QLatin1String("openj9")) || lower.contains(QLatin1String("ibm")) || lower.contains(QLatin1String("semeru")))
        return JavaFlavor::OpenJ9;
    if (lower.contains(QLatin1String("graal")))
        return JavaFlavor::GraalVM;
    return JavaFlavor::HotSpot;
}

bool JvmPolicy::userChoseCollector(const QStringList& userArgs)
{
    return std::any_of(userArgs.cbegin(), userArgs.cend(), [](const QString& arg) { return selectsGarbageCollector(arg); });
}

bool JvmPolicy::hybridCpu(const JvmFacts& facts)
{
    // two threads per core is just SMT; more threads than that means cores of another kind
    return facts.performanceCores > 0 && facts.logicalCores > 2 * facts.performanceCores;
}

qint64 JvmPolicy::recommendedHeapMiB(const JvmFacts& facts, const JvmOptions& options, QString* why)
{
    const McVersion version = McVersion::parse(facts.minecraftVersion);
    const bool modded = facts.modCount > 0;
    QString reasoning;

    qint64 want;
    if (!modded) {
        // like Mojang's own launcher: 2 GB, and 4 GB from 26.1 on
        want = version.isYearly() ? 4096 : 2048;
        reasoning = version.isYearly() ? QStringLiteral("Vanilla 26.x starts with 4 GB like Mojang's launcher")
                                       : QStringLiteral("Vanilla needs little, 2 GB like Mojang's launcher");
    } else {
        want = heapForMods(facts.modCount);
        reasoning = QStringLiteral("%1 mods call for about %2").arg(facts.modCount).arg(gib(want));
        if (version.isYearly() && want < 4096) {
            want = 4096;
            reasoning = QStringLiteral("%1 mods would fit in less, but 26.x starts with 4 GB").arg(facts.modCount);
        }
    }
    if (facts.shaderPacks) {
        want += 1024;
        reasoning += QStringLiteral(", plus 1 GB because shader packs are in use");
    }

    const qint64 cap = options.maxHeapCapMiB > 0 ? options.maxHeapCapMiB : DefaultHeapCapMiB;
    if (want > cap) {
        want = cap;
        reasoning += QStringLiteral(". Capped at %1: a bigger heap only makes collections longer").arg(gib(cap));
    }

    if (facts.physicalRamMiB <= 0) {
        // nothing known about the PC: stay where Mojang's launcher would be
        const qint64 safe = std::min<qint64>(want, 4096);
        if (why)
            *why = reasoning + QStringLiteral(". The amount of memory in this PC is unknown, so it stays at or below 4 GB");
        return roundDown(safe);
    }

    qint64 reserve = std::max<qint64>(SystemReserveMiB, facts.physicalRamMiB * SystemReservePercent / 100);
    // integrated Intel graphics borrow system memory for the frame buffers and textures
    const bool sharedGraphics = facts.gpuVendor == GpuVendor::Intel && facts.physicalRamMiB <= 16 * 1024;
    if (sharedGraphics)
        reserve += 1024;
    const qint64 available = facts.physicalRamMiB - reserve;
    if (available < want) {
        // a PC this small cannot spare the usual reserve; never go below a heap the game can start with
        const qint64 floorMiB = std::min<qint64>(1536, facts.physicalRamMiB / 2);
        const qint64 limited = std::max(available, floorMiB);
        reasoning +=
            QStringLiteral(". This PC has %1 and the system keeps %2%3, so the heap is limited to %4")
                .arg(gib(facts.physicalRamMiB), gib(reserve),
                     sharedGraphics ? QStringLiteral(" (including memory the Intel graphics share)") : QString(), gib(roundDown(limited)));
        want = limited;
    } else {
        reasoning += QStringLiteral(". The system keeps %1 of the PC's %2").arg(gib(reserve), gib(facts.physicalRamMiB));
    }

    want = roundDown(want);
    if (why)
        *why = reasoning;
    return want;
}

qint64 JvmPolicy::expectedHeapMiB(const JvmFacts& facts, const JvmOptions& options)
{
    if (const qint64 theirs = heapLimitMiB(facts.userArgs); theirs > 0)
        return theirs;
    return recommendedHeapMiB(facts, options);
}

JvmPlan JvmPolicy::plan(const JvmFacts& facts, const JvmOptions& options)
{
    JvmPlan plan;
    plan.userArgs = facts.userArgs;
    Builder builder(facts, plan);

    const McVersion version = McVersion::parse(facts.minecraftVersion);
    const JavaFlavor flavor = javaFlavorFromVendor(facts.javaVendor);
    const int java = facts.javaMajor;

    // facts the plan cannot fix but a person should know
    if (!version.isValid() && !facts.minecraftVersion.isEmpty())
        plan.warnings.append(QStringLiteral("Minecraft version \"%1\" is not a release number, so version based defaults were skipped.")
                                 .arg(facts.minecraftVersion));
    const int needJava = requiredJavaMajor(version);
    if (needJava > 0 && java > 0 && java < needJava) {
        plan.warnings.append(QStringLiteral("Minecraft %1 needs Java %2 or newer, this launch uses Java %3.")
                                 .arg(facts.minecraftVersion)
                                 .arg(needJava)
                                 .arg(java));
    }
    // old Forge was built for Java 8 and its class loading breaks on newer ones in ways nobody can read from the crash
    if (facts.loader == Loader::Forge && version.isValid() && !version.atLeast(1, 17) && java > 8) {
        plan.warnings.append(QStringLiteral("Forge for Minecraft %1 was made for Java 8 and often fails to start on Java %2.")
                                 .arg(facts.minecraftVersion)
                                 .arg(java));
    }
    if (java == 0)
        plan.warnings.append(QStringLiteral("The Java version is unknown, so only the heap size was set."));
    else if (java < 8)
        plan.warnings.append(QStringLiteral("Java %1 is older than anything Portal tunes, so only the heap size was set.").arg(java));

    // ---- heap
    QString heapWhy;
    qint64 heapMax = recommendedHeapMiB(facts, options, &heapWhy);
    const bool userHeap = builder.userHas("Xmx") || builder.userHas("Xms");
    if (builder.userHas("Xmx")) {
        // the decisions below (pre touch, ZGC) have to be about the heap the JVM will really get
        const std::optional<qint64> theirs = parseMemoryMiB(parseJvmArg(builder.userArg("Xmx")).value);
        if (theirs && *theirs > 0)
            heapMax = *theirs;
    }

    // ---- collector
    const bool hotSpot = flavor != JavaFlavor::OpenJ9;
    const bool tunable = hotSpot && java >= 8;
    const bool userCollector = userChoseCollector(facts.userArgs);

    bool useZgc = false;
    QString gcWhy;
    if (!tunable) {
        plan.gc = GcChoice::None;
    } else if (userCollector) {
        plan.gc = GcChoice::UserChosen;
    } else {
        const bool zgcExists = java >= 15;
        const bool zgcFits = facts.physicalRamMiB >= ZgcMinRamMiB && heapMax >= ZgcMinHeapMiB;
        if (options.gc == GcPreference::Zgc) {
            if (!zgcExists) {
                plan.warnings.append(QStringLiteral("ZGC was requested but Java %1 has no production ZGC, so G1 is used.").arg(java));
            } else {
                useZgc = true;
                gcWhy = QStringLiteral("ZGC, as you asked");
                if (!zgcFits)
                    plan.warnings.append(
                        QStringLiteral("ZGC works best with 12 GB of RAM and a heap of 4 GB or more; this PC has %1 and the heap is %2.")
                            .arg(gib(facts.physicalRamMiB), gib(heapMax)));
                if (flavor == JavaFlavor::GraalVM)
                    plan.warnings.append(
                        QStringLiteral("Graal's JIT and ZGC are not known to work well together, check before keeping this."));
            }
        } else if (options.gc == GcPreference::Auto && java >= 21 && flavor == JavaFlavor::HotSpot) {
            if (zgcFits) {
                useZgc = true;
                gcWhy = QStringLiteral(
                            "Generational ZGC: Java %1, %2 of RAM and a %3 heap are enough for it, and its pauses stay under a "
                            "millisecond, which keeps frame times even")
                            .arg(java)
                            .arg(gib(facts.physicalRamMiB), gib(heapMax));
            }
        }
        plan.gc = useZgc ? GcChoice::Zgc : GcChoice::G1;
    }

    // ---- heap flags are decided last in the list but their size is needed now
    const bool preTouch = facts.physicalRamMiB > 0 && heapMax * 4 <= facts.physicalRamMiB;
    qint64 heapMin;
    if (preTouch || plan.gc == GcChoice::Zgc) {
        heapMin = heapMax;
    } else {
        heapMin = std::min(heapMax, std::max<qint64>(1024, roundDown(heapMax / 2)));
    }
    plan.heapMaxMiB = heapMax;
    plan.heapMinMiB = heapMin;

    // ---- collector flags
    if (plan.gc == GcChoice::G1) {
        if (gcWhy.isEmpty()) {
            if (java == 8)
                gcWhy = QStringLiteral("G1 with the tuned flag set: Java 8 has no better collector");
            else if (java < 17)
                gcWhy = QStringLiteral("G1 with the tuned flag set: the best collector Java %1 has").arg(java);
            else if (java < 21)
                gcWhy =
                    QStringLiteral("G1 with the tuned flag set. ZGC on Java %1 is not generational, so it is only used if you ask for it")
                        .arg(java);
            else if (flavor == JavaFlavor::GraalVM)
                gcWhy = QStringLiteral("G1 with the tuned flag set: Graal's JIT and generational ZGC are not known to work well together");
            else if (options.gc == GcPreference::G1)
                gcWhy = QStringLiteral("G1 with the tuned flag set, as you asked");
            else
                gcWhy = QStringLiteral(
                            "G1 with the tuned flag set: generational ZGC needs 12 GB of RAM and a 4 GB heap, this PC has %1 and the heap "
                            "is %2")
                            .arg(gib(facts.physicalRamMiB), gib(heapMax));
        } else {
            gcWhy = QStringLiteral("G1 with the tuned flag set");
        }
        const int d = builder.decide(QStringLiteral("gc"), gcWhy + QStringLiteral("."));
        builder.addBool("UseG1GC", true, d);
        builder.addBool("ParallelRefProcEnabled", true, d);
        builder.addValue("MaxGCPauseMillis", QStringLiteral("200"), d);
        builder.addBool("DisableExplicitGC", true, d);
        // The big heap variant follows Aikar's flags for heaps above 12 GB; the default cap keeps us under it.
        const bool bigHeap = heapMax > 12 * 1024;
        builder.addValue("G1NewSizePercent", bigHeap ? QStringLiteral("40") : QStringLiteral("30"), d);
        builder.addValue("G1MaxNewSizePercent", bigHeap ? QStringLiteral("50") : QStringLiteral("40"), d);
        builder.addValue("G1HeapRegionSize", bigHeap ? QStringLiteral("16M") : QStringLiteral("8M"), d);
        builder.addValue("G1ReservePercent", bigHeap ? QStringLiteral("15") : QStringLiteral("20"), d);
        builder.addValue("G1HeapWastePercent", QStringLiteral("5"), d);
        builder.addValue("G1MixedGCCountTarget", QStringLiteral("4"), d);
        builder.addValue("InitiatingHeapOccupancyPercent", bigHeap ? QStringLiteral("20") : QStringLiteral("15"), d);
        builder.addValue("G1MixedGCLiveThresholdPercent", QStringLiteral("90"), d);
        builder.addValue("G1RSetUpdatingPauseTimePercent", QStringLiteral("5"), d);
        builder.addValue("SurvivorRatio", QStringLiteral("32"), d);
        builder.addValue("MaxTenuringThreshold", QStringLiteral("1"), d);
        builder.unlockIfNeeded(d);

        if (hybridCpu(facts)) {
            // collector threads that land on the slower cores make every pause as long as the slowest of them
            const int parallel = std::clamp(facts.performanceCores, 2, 8);
            const int concurrent = std::max(1, (parallel + 2) / 4);
            const int t = builder.decide(
                QStringLiteral("threads"),
                QStringLiteral(
                    "Collector threads limited to %1 (concurrent: %2): this CPU has %3 fast cores and %4 threads in all, and a pause "
                    "lasts as long as its slowest thread.")
                    .arg(parallel)
                    .arg(concurrent)
                    .arg(facts.performanceCores)
                    .arg(facts.logicalCores));
            builder.addValue("ParallelGCThreads", QString::number(parallel), t);
            builder.addValue("ConcGCThreads", QString::number(concurrent), t);
        }
    } else if (plan.gc == GcChoice::Zgc) {
        const int d = builder.decide(QStringLiteral("gc"), gcWhy + QStringLiteral("."));
        builder.addBool("UseZGC", true, d);
        // 21 and 22 need it to get the generational mode. From 23 that is the only mode, and the flag
        // is gone (it warned on 23 and 24, newer Java may refuse it), so it is simply not passed.
        builder.addBool("ZGenerational", true, d);
        if (java >= 23) {
            plan.decisions[d].text +=
                QStringLiteral(" Java %1 only has the generational mode, so the old ZGenerational flag is left out.").arg(java);
        }
        if (java < 21) {
            plan.decisions[d].text += QStringLiteral(" This ZGC on Java %1 is not generational.").arg(java);
        }
    } else if (plan.gc == GcChoice::UserChosen) {
        builder.decide(QStringLiteral("gc"),
                       QStringLiteral("Your own arguments already choose a garbage collector, so Portal added no collector flags."));
    } else if (!hotSpot) {
        builder.decide(QStringLiteral("gc"),
                       QStringLiteral("This Java is not HotSpot (%1), which has its own collector options, so Portal only set the heap.")
                           .arg(facts.javaVendor));
    }

    // ---- flags that do not depend on the collector
    if (tunable) {
        if (preTouch) {
            const int d = builder.decide(
                QStringLiteral("pretouch"),
                QStringLiteral("The heap is touched at start (AlwaysPreTouch): at %1 it is no more than a quarter of this PC's %2, so the "
                               "cost is paid once at launch instead of as stutter later.")
                    .arg(gib(heapMax), gib(facts.physicalRamMiB)));
            builder.addBool("AlwaysPreTouch", true, d);
        } else if (facts.physicalRamMiB > 0) {
            builder.decide(
                QStringLiteral("pretouch"),
                QStringLiteral("The heap is not touched at start: at %1 it is more than a quarter of this PC's %2, and touching it would "
                               "squeeze everything else out.")
                    .arg(gib(heapMax), gib(facts.physicalRamMiB)));
        }

        if (java >= 25) {
            const int d = builder.decide(
                QStringLiteral("headers"),
                QStringLiteral(
                    "Compact object headers: Java %1 can shrink every object's header, which is about 10 to 20 percent less heap.")
                    .arg(java));
            builder.addBool("UseCompactObjectHeaders", true, d);
        }
        if (java >= 18 && facts.modCount >= 100) {
            const int d = builder.decide(
                QStringLiteral("strings"),
                QStringLiteral("Identical strings are shared (UseStringDeduplication): %1 mods carry a lot of repeated text.")
                    .arg(facts.modCount));
            builder.addBool("UseStringDeduplication", true, d);
        }
        {
            const int d = builder.decide(
                QStringLiteral("perf"),
                QStringLiteral("The JVM does not write its performance counters to a file (PerfDisableSharedMem), one less disk write."));
            builder.addBool("PerfDisableSharedMem", true, d);
        }
        if (options.largePages) {
            const int d = builder.decide(
                QStringLiteral("pages"),
                QStringLiteral("Large pages are on because you asked. Windows needs the \"Lock pages in memory\" right for them, "
                               "without it Java falls back to normal pages."));
            builder.addBool("UseLargePages", true, d);
        }
    }

    // ---- the heap, last
    if (userHeap) {
        const int d =
            builder.decide(QStringLiteral("heap"), QStringLiteral("Your own arguments set the heap size, so Portal left it alone."));
        Q_UNUSED(d);
        plan.heapMaxMiB = 0;
        plan.heapMinMiB = 0;
    } else {
        QString text = QStringLiteral("Heap %1 to %2. %3.").arg(gib(plan.heapMinMiB), gib(plan.heapMaxMiB), heapWhy);
        if (plan.heapMinMiB == plan.heapMaxMiB)
            text = QStringLiteral("Heap %1, the same at start and at most, so the JVM never has to resize it. %2.")
                       .arg(gib(plan.heapMaxMiB), heapWhy);
        const int d = builder.decide(QStringLiteral("heap"), text);
        builder.addHeap("Xms", plan.heapMinMiB, d);
        builder.addHeap("Xmx", plan.heapMaxMiB, d);
    }
    return plan;
}

QStringList JvmPlan::arguments() const
{
    QStringList out;
    out.reserve(args.size());
    for (const Arg& arg : args)
        out.append(arg.text);
    return out;
}

QStringList JvmPlan::mergeInto(const QStringList& launcherArgs) const
{
    const QSet<QString> userSet(userArgs.cbegin(), userArgs.cend());
    QSet<QString> ourKeys;
    for (const Arg& arg : args)
        ourKeys.insert(arg.key);
    const bool ownsHeap = ourKeys.contains(QStringLiteral("Xmx"));
    const bool replacesCollector = gc == GcChoice::G1 || gc == GcChoice::Zgc;

    QStringList front;
    QStringList heap;
    for (const Arg& arg : args) {
        if (arg.key == QLatin1String("Xms") || arg.key == QLatin1String("Xmx"))
            heap.append(arg.text);
        else
            front.append(arg.text);
    }

    QStringList kept;
    for (const QString& text : launcherArgs) {
        if (userSet.contains(text)) {
            kept.append(text);
            continue;
        }
        const JvmArg parsed = parseJvmArg(text);
        if (ourKeys.contains(parsed.key))
            continue;
        if (replacesCollector && isCollectorKey(parsed.key))
            continue;
        if (ownsHeap && (parsed.key == QLatin1String("InitialHeapSize") || parsed.key == QLatin1String("MaxHeapSize")))
            continue;
        kept.append(text);
    }
    return front + kept + heap;
}

QString JvmPlan::reasonFor(const QString& key) const
{
    for (const Arg& arg : args) {
        if (arg.key == key && arg.decision >= 0 && arg.decision < decisions.size())
            return decisions.at(arg.decision).text;
    }
    return {};
}

namespace {

bool sameValue(const JvmArg& a, const JvmArg& b)
{
    if (a.text == b.text)
        return true;
    if (a.key == QLatin1String("Xms") || a.key == QLatin1String("Xmx")) {
        const std::optional<qint64> left = parseMemoryMiB(a.value);
        const std::optional<qint64> right = parseMemoryMiB(b.value);
        return left && right && *left == *right;
    }
    return a.isBoolean == b.isBoolean && a.on == b.on && a.value == b.value;
}

}  // namespace

QList<ArgChange> JvmPlan::diffAgainst(const QStringList& launcherArgs) const
{
    const QStringList merged = mergeInto(launcherArgs);

    QHash<QString, JvmArg> before;
    for (const QString& text : launcherArgs) {
        const JvmArg arg = parseJvmArg(text);
        before.insert(arg.key, arg);
    }
    QHash<QString, JvmArg> after;
    for (const QString& text : merged) {
        const JvmArg arg = parseJvmArg(text);
        after.insert(arg.key, arg);
    }

    QList<ArgChange> changes;
    QSet<QString> seen;
    for (const QString& text : merged) {
        const JvmArg arg = parseJvmArg(text);
        if (seen.contains(arg.key))
            continue;
        seen.insert(arg.key);
        const QString reason = reasonFor(arg.key);
        if (reason.isEmpty())
            continue;  // the launcher's own argument, passed through untouched
        const auto old = before.constFind(arg.key);
        if (old == before.constEnd()) {
            changes.append({ ArgChange::Kind::Added, arg.key, QString(), text, reason });
        } else if (!sameValue(*old, arg)) {
            changes.append({ ArgChange::Kind::Changed, arg.key, old->text, text, reason });
        }
    }

    const bool replacedCollector = gc == GcChoice::G1 || gc == GcChoice::Zgc;
    seen.clear();
    for (const QString& text : launcherArgs) {
        const JvmArg arg = parseJvmArg(text);
        if (seen.contains(arg.key))
            continue;
        seen.insert(arg.key);
        if (after.contains(arg.key))
            continue;
        QString reason;
        if (arg.key == QLatin1String("InitialHeapSize") || arg.key == QLatin1String("MaxHeapSize"))
            reason = QStringLiteral("Portal sets the heap size itself.");
        else if (replacedCollector && isCollectorKey(arg.key))
            reason = QStringLiteral("Replaced by the collector flags Portal chose.");
        else
            continue;
        changes.append({ ArgChange::Kind::Removed, arg.key, text, QString(), reason });
    }
    return changes;
}

}  // namespace Runtime
