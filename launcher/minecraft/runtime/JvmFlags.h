// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  Every JVM flag Portal can ever emit, with the Java versions that accept it.
 *  An unknown -XX flag aborts the JVM at startup, so JvmPolicy builds its
 *  arguments only through this table and a flag outside its range cannot be
 *  produced at all.
 */
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace Runtime {

enum class FlagKind {
    Boolean,  // -XX:+Name / -XX:-Name
    Value,    // -XX:Name=value
    Heap,     // -Xms6144m, -Xmx6144m
};

struct FlagSpec {
    QLatin1String key;  // "UseG1GC", or "Xmx" for the heap flags
    FlagKind kind;
    int minJava;         // first Java major that knows the flag
    int maxJava;         // last Java major that accepts it, 0 for no end
    bool experimental;   // needs -XX:+UnlockExperimentalVMOptions in front of it
    bool automatic;      // false: Portal only adds it when the user asked for it
    QLatin1String what;  // one line for people
};

/** The table, in no particular order. */
const QList<FlagSpec>& jvmFlagTable();
const FlagSpec* findJvmFlag(const QString& key);
bool flagAllowedOn(const FlagSpec& flag, int javaMajor);

/** "-XX:+Name" or "-XX:-Name". */
QString renderBooleanFlag(const FlagSpec& flag, bool on);
/** "-XX:Name=value". */
QString renderValueFlag(const FlagSpec& flag, const QString& value);
/** "-Xmx6144m". */
QString renderHeapFlag(const FlagSpec& flag, qint64 mib);

/** One JVM argument taken apart. `key` matches the table's keys; "D:name" for -Dname=value. */
struct JvmArg {
    QString text;
    QString key;
    QString value;
    bool isBoolean = false;
    bool on = false;
};
JvmArg parseJvmArg(const QString& text);

/** "4096m", "4G", "512k" or plain bytes, as the JVM reads them. Nullopt for anything else. */
std::optional<qint64> parseMemoryMiB(const QString& text);

/**
 * The most heap these arguments let the JVM take, in MiB. The last one wins, as it does in the JVM,
 * and -XX:MaxHeapSize is the same setting as -Xmx. 0 when none of them says.
 */
qint64 heapLimitMiB(const QStringList& args);

/**
 * These arguments for a 32-bit Java. The heap has to fit into what it can reach in one piece, and one that is too large ends
 * the start before the game: then the heap is lowered to a size there is room for on nearly every PC. One that can fit stays.
 */
QStringList heapFor32Bit(const QStringList& args);

/** True for -XX:+UseG1GC, -XX:+UseZGC, -XX:-UseSerialGC and the like, the way the launcher itself tests for it. */
bool selectsGarbageCollector(const QString& arg);

/** Keys that only mean something together with a collector: G1 tuning, ZGC mode, pause goals and so on. */
bool isCollectorKey(const QString& key);

}  // namespace Runtime
