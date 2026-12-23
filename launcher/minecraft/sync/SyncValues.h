// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  What a value looks like, and whether two values can stand in for each
 *  other. The same key has been written as a number, a bare word and a quoted
 *  string over the years; a value in the wrong form can make the game discard
 *  the setting or stop reading the file, so we only copy like onto like.
 */
#pragma once

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace Sync {

enum class ValueShape {
    Empty,
    Boolean,
    Integer,
    Decimal,
    QuotedString,
    List,                 // ["a","b"]
    Word,                 // en_us, none, fast
    LegacyLocale,         // en_US, as written up to 1.10
    KeyName,              // key.keyboard.w, key.mouse.left, scancode.86
    KeyNameWithModifier,  // key.keyboard.k:CONTROL, Forge and NeoForge only
    KeyCode,              // 17, -100: LWJGL 2 codes, 1.12 and older
    KeyCodeWithModifier,  // 33:CONTROL
};

/** The key matters: only key binds carry key codes and only `lang` carries locales. */
ValueShape shapeOf(const QString& key, const QString& value);

/**
 * Whether a stored value may replace the instance's current one.
 * `targetWritesKeyModifiers` says the instance's own file already has a bind
 * with a modifier in it, which is how we know its loader understands them.
 */
bool shapesCompatible(ValueShape stored, ValueShape current, bool targetWritesKeyModifiers);

/**
 * A switch with a third word, all three written without quotes: the clouds (true, false, fast) and two lights of
 * OptiFine's shaders (true, false, default). There a word and a true are written in the same way.
 */
bool isSwitchWithThirdWord(const QString& key, const QString& stored, const QString& current);

/** "a named key", "a number with decimals": for the sentence that explains a skip. */
QString shapeText(ValueShape shape);

inline bool isKeyBind(const QString& key)
{
    return key.startsWith(QLatin1String("key_"));
}

/** Undoes java.util.Properties escaping, which Iris and OptiFine apply to pack names. */
QString unescapeProperty(const QString& raw);

namespace PackList {

struct Entry {
    QString raw;  // the token exactly as written, quotes included
    QString id;   // what it says: "vanilla", "file/Faithful.zip"
};

/** Reads `["a","b"]`. False for anything that is not a flat list of strings. */
bool parse(const QString& value, QList<Entry>& entries);

/** Packs the game or a mod loader always provides, so there is no file to look for. */
bool isBuiltIn(const QString& id);

struct Merged {
    bool ok = false;      // false when either side is not a list
    QString value;        // the list to write
    QStringList dropped;  // stored packs this instance does not have
};

/**
 * The stored order, limited to packs this instance has, followed by whatever
 * else the instance had switched on. `installed` holds the names found in the
 * instance's resourcepacks folder.
 */
Merged merge(const QString& stored, const QString& current, const QSet<QString>& installed);

}  // namespace PackList

}  // namespace Sync
