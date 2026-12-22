// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  The per-user "high performance GPU" preference for one program, the thing
 *  Windows' Settings > Graphics page edits. It lives in
 *
 *      HKCU\Software\Microsoft\DirectX\UserGpuPreferences
 *
 *  as a string value named after the full path of the executable, with data
 *  like "GpuPreference=2;" (0 let Windows decide, 1 power saving, 2 high
 *  performance). Windows may keep other settings in the same string
 *  ("SwapEffectUpgradeEnable=1;"), so they are carried along untouched.
 *
 *  Portal remembers what it wrote in a small JSON file, so that clear() can
 *  undo exactly that and nothing the user did themselves: a preference Portal
 *  did not set is never removed, and one the user changed afterwards is left
 *  as they made it.
 *
 *  All registry access goes through RegistryAccess, all adapter knowledge
 *  through AdapterEnumerator. Nothing here needs elevation.
 */
#pragma once

#include <QList>
#include <QMap>
#include <QPair>
#include <QString>
#include <QStringList>

#include "minecraft/runtime/GpuAdapters.h"
#include "minecraft/runtime/Registry.h"

namespace Runtime {

enum class GpuPrefValue {
    NotSet,           // no entry, or an entry without GpuPreference
    Automatic,        // 0: let Windows decide
    PowerSaving,      // 1
    HighPerformance,  // 2
    Other,            // some number we do not know
};

struct GpuPrefState {
    QString exe;
    GpuPrefValue value = GpuPrefValue::NotSet;
    /** The registry string as it is, empty when there is none. */
    QString raw;
    /** Portal wrote the current preference and has not undone it. */
    bool setByPortal = false;
};

struct GpuPrefResult {
    bool ok = false;
    /** Something was written or removed. False for "already as wanted" and "left alone". */
    bool changed = false;
    /** A sentence for a person. */
    QString message;
    GpuPrefState state;
};

class GpuPreference {
   public:
    /** `storePath`: the JSON file where Portal remembers what it set. Created on first use. */
    GpuPreference(RegistryAccess& registry, const QString& storePath) : m_registry(registry), m_storePath(storePath) {}

    static QString registrySubKey();
    /** Absolute, backslashes, cleaned: the form Windows uses as the value name. */
    static QString normalizedExePath(const QString& path);

    GpuPrefState read(const QString& exePath) const;
    GpuPrefResult setHighPerformance(const QString& exePath);
    /** Undoes what Portal set for this program, and only that. */
    GpuPrefResult clear(const QString& exePath);

    /**
     * Sets the preference when the PC is a hybrid system, else does nothing: on a
     * PC with one GPU the preference has no effect and is not worth a registry entry.
     */
    GpuPrefResult applyIfHybrid(AdapterEnumerator& adapters, const QString& exePath);

    /**
     * What a launch of this program wants: set, or as it was before Portal. When no other game runs (`alone`), what
     * Portal set for a Java that is no longer the one in use goes back too, so a switched off or moved on player keeps
     * nothing of it.
     */
    GpuPrefResult decide(AdapterEnumerator& adapters, const QString& exePath, bool wanted, bool alone);

    /** Every program Portal currently holds a preference for, in normalized form. */
    QStringList programsSetByPortal() const;

    // the string format, public so it can be tested on its own
    struct Pairs {
        QList<QPair<QString, QString>> items;
        QString value(const QString& key) const;
        void set(const QString& key, const QString& value);
        void remove(const QString& key);
        bool isEmpty() const { return items.isEmpty(); }
    };
    static Pairs parsePairs(const QString& raw);
    static QString serializePairs(const Pairs& pairs);

   private:
    struct Entry {
        QString exe;
        QString previousPref;  // empty: there was no GpuPreference before
        bool hadPrevious = false;
        QString wrote;
    };
    // `readable` is false when the file is there but cannot be read; nothing may be saved over it then.
    QMap<QString, Entry> loadStore(bool* readable = nullptr) const;
    bool saveStore(const QMap<QString, Entry>& entries, QString* error) const;
    static QString storeKey(const QString& exePath);
    static GpuPrefValue valueFrom(const QString& pref);
    GpuPrefState stateFor(const QString& exePath, const QMap<QString, Entry>& store) const;

    RegistryAccess& m_registry;
    QString m_storePath;
};

}  // namespace Runtime
