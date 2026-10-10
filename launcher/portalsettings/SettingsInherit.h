// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>
#include <QVariant>

#include <functional>

// How an instance's settings stand next to the launcher's.
//
// The launcher's values are defaults. An instance keeps a few switches
// ("gates"), each over a handful of values: while a gate is off the instance
// reads the launcher's values, once it is on it reads its own for that whole
// handful. The page does not show gates. It shows rows, and each row either
// follows the default or is set for this instance. These three functions are
// what turns one into the other.
namespace PortalSettings {

// Where the values are read and written. `own` answers the way the launcher
// does: the instance's value while the gate is on, the launcher's otherwise.
struct InheritStore {
    std::function<QVariant(const QString& id)> own;
    std::function<QVariant(const QString& id)> base;
    std::function<void(const QString& id, const QVariant& value)> put;
};

// Values come back from the settings file as text and from the defaults as what they are,
// so 512 and "512" have to count as the same.
inline bool sameValue(const QVariant& a, const QVariant& b)
{
    return a == b || a.toString() == b.toString();
}

// A row is the instance's own when its gate is on and one of its values really differs.
inline bool isOwn(const InheritStore& store, const QString& gate, const QStringList& rowIds)
{
    if (gate.isEmpty() || !store.own(gate).toBool())
        return false;
    for (const QString& id : rowIds) {
        if (!sameValue(store.own(id), store.base(id)))
            return true;
    }
    return false;
}

// Switches the gate off again when nothing behind it differs from the default any more.
inline void settle(const InheritStore& store, const QString& gate, const QStringList& gateIds)
{
    if (gate.isEmpty() || !store.own(gate).toBool())
        return;
    for (const QString& id : gateIds) {
        if (!sameValue(store.own(id), store.base(id)))
            return;
    }
    store.put(gate, false);
}

// Gives the instance its own value. The neighbours behind the same gate keep
// what they showed a moment ago, so setting one row never blanks another.
inline void setOwn(const InheritStore& store, const QString& gate, const QStringList& gateIds, const QString& id, const QVariant& value)
{
    if (gate.isEmpty()) {
        store.put(id, value);
        return;
    }
    if (!store.own(gate).toBool()) {
        QVariantList current;
        for (const QString& other : gateIds)
            current.append(store.base(other));
        store.put(gate, true);
        for (qsizetype i = 0; i < gateIds.size(); i++)
            store.put(gateIds.at(i), current.at(i));
    }
    store.put(id, value);
    settle(store, gate, gateIds);
}

// Puts a row back on the launcher default, leaving the other rows of its gate as they are.
inline void resetOwn(const InheritStore& store, const QString& gate, const QStringList& gateIds, const QStringList& rowIds)
{
    if (gate.isEmpty() || !store.own(gate).toBool())
        return;
    for (const QString& id : rowIds)
        store.put(id, store.base(id));
    settle(store, gate, gateIds);
}

}  // namespace PortalSettings
