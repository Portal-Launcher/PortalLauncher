// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  JvmPolicy: from facts about the PC, the Java and the instance to the heap
 *  size, garbage collector and flags for one launch. Pure and deterministic:
 *  the same facts always give the same plan, and nothing here touches the
 *  system. Every flag comes out of the table in JvmFlags.h, so none is ever
 *  passed to a Java that does not know it.
 *
 *  Rules in short (each has a test):
 *    - a collector the user already chose is never overruled, and then no
 *      collector flag at all is added; the same goes for any single flag
 *      the user set themselves
 *    - Java 8: tuned G1 (the Aikar style set), never ZGC
 *    - Java 9 to 16: tuned G1. Java 17 to 20: tuned G1, ZGC only on request
 *    - Java 21 and newer: generational ZGC when the PC has 12 GB or more and
 *      the heap is 4 GB or more, otherwise tuned G1
 *    - Java 25 and newer: compact object headers
 *    - AlwaysPreTouch only when the heap is at most a quarter of the RAM
 *    - the heap follows the mod count and the RAM, always leaves the system
 *      the larger of 4 GB and 35 percent, and is capped (a bigger heap than
 *      needed makes collections longer, not the game faster)
 *    - vanilla 26.x gets 4 GB like Mojang's launcher
 *    - large pages are never turned on automatically
 */
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "minecraft/runtime/JvmFlags.h"
#include "minecraft/runtime/RuntimeTypes.h"

namespace Runtime {

struct JvmFacts {
    QString minecraftVersion;
    Loader loader = Loader::Vanilla;
    /** 8, 17, 21, 25 ... 0 when unknown */
    int javaMajor = 0;
    /** the java.vendor string, e.g. "Microsoft", "Eclipse Adoptium", "Azul Systems, Inc." */
    QString javaVendor;
    qint64 physicalRamMiB = 0;
    int logicalCores = 0;
    /**
     * Physical cores of the best efficiency class: every core on an ordinary
     * CPU, the P cores on a hybrid one. 0 when unknown.
     */
    int performanceCores = 0;
    GpuVendor gpuVendor = GpuVendor::Unknown;
    /** The instance's own JVM arguments (the custom arguments field), never changed by Portal. */
    QStringList userArgs;
    /** Mods in the instance, not counting libraries Portal adds itself. */
    int modCount = 0;
    bool shaderPacks = false;
};

enum class GcPreference {
    Auto,
    G1,
    Zgc,  // the user asked for ZGC
};

struct JvmOptions {
    GcPreference gc = GcPreference::Auto;
    /** The user asked for large pages. The only way the flag is ever emitted. */
    bool largePages = false;
    /** Replaces the default heap cap of 10 GB when above 0. */
    qint64 maxHeapCapMiB = 0;
};

enum class GcChoice {
    None,        // no collector flags: unknown Java, or a JVM that is not HotSpot
    UserChosen,  // the user's own arguments choose one
    G1,
    Zgc,
};

struct JvmDecision {
    /** "heap", "gc", "pretouch", "headers", "threads", "strings", "pages", "user", "java", "memory" */
    QString topic;
    /** A sentence for a person. */
    QString text;
    /** The arguments this decision produced, if any. */
    QStringList args;
};

/** One line of "what Portal changed". */
struct ArgChange {
    enum class Kind { Added, Changed, Removed };

    Kind kind = Kind::Added;
    /** The argument's key, e.g. "Xmx" or "UseG1GC" */
    QString key;
    /** The whole argument as it was, empty for Added. */
    QString before;
    /** The whole argument as it is now, empty for Removed. */
    QString after;
    QString reason;
};

struct JvmPlan {
    struct Arg {
        QString text;
        QString key;
        /** index into `decisions` */
        int decision = -1;
    };

    /** 0 for both when the user's own arguments set the heap and Portal left it alone */
    qint64 heapMinMiB = 0;
    qint64 heapMaxMiB = 0;
    GcChoice gc = GcChoice::None;
    /** Portal's arguments in the order they are passed: collector and flags first, the heap last. */
    QList<Arg> args;
    QList<JvmDecision> decisions;
    QStringList warnings;
    /** Copied from the facts, so merging knows what is the user's and must stay. */
    QStringList userArgs;

    /** Portal's arguments, nothing else. */
    QStringList arguments() const;
    /**
     * The launcher's own arguments with Portal's applied: same-key arguments
     * and the launcher's collector preset (when Portal picks a collector) are
     * replaced, the user's own arguments are never touched. Heap goes last.
     */
    QStringList mergeInto(const QStringList& launcherArgs) const;
    /** What mergeInto changes, for a "what Portal changed" list. */
    QList<ArgChange> diffAgainst(const QStringList& launcherArgs) const;
    /** The explanation behind one argument key, empty when Portal did not produce it. */
    QString reasonFor(const QString& key) const;
};

class JvmPolicy {
   public:
    static JvmPlan plan(const JvmFacts& facts, const JvmOptions& options = JvmOptions());

    /** The heap Portal would pick, with the reasoning in `why`. */
    static qint64 recommendedHeapMiB(const JvmFacts& facts, const JvmOptions& options = JvmOptions(), QString* why = nullptr);
    /**
     * The heap a launch with these facts ends up with: the user's own when their arguments set one,
     * Portal's otherwise. For saying before a launch what it is going to take.
     */
    static qint64 expectedHeapMiB(const JvmFacts& facts, const JvmOptions& options = JvmOptions());
    /** True when the logical core count is more than SMT alone explains, so some cores are slower ones. */
    static bool hybridCpu(const JvmFacts& facts);
    static bool userChoseCollector(const QStringList& userArgs);
};

enum class JavaFlavor {
    HotSpot,
    OpenJ9,   // IBM Semeru and friends: own flags, ignores HotSpot's
    GraalVM,  // HotSpot with a different JIT
};
JavaFlavor javaFlavorFromVendor(const QString& vendor);

}  // namespace Runtime
