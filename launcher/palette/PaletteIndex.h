// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

// What the command palette can find inside the instances: their worlds, their
// servers, their mods, resource packs and shaders. Reading an instance only looks at files, so it is
// safe on a worker thread; searching is plain text matching over what was read.
namespace Portal::Palette {

struct Item {
    enum Kind { World, Server, Mod, ResourcePack, ShaderPack };
    Kind kind = World;
    QString name;      // as shown
    QString key;       // the save folder, the server address or the file's name
    QString same;      // a mod or pack: what it is called in every instance, whatever its version
    bool off = false;  // a mod that is switched off
    qint64 when = 0;   // a world: when it was last played, ms since epoch
    QString hay;       // lower case, what the typed words are looked for in
};

struct InstanceScan {
    // What the scan was made from. The same stamp means nothing changed.
    QString stamp;
    QList<Item> items;
};

// At most this many of each per instance, newest worlds first, so one instance
// with thousands of files cannot make every search slow.
constexpr int worldsPerInstance = 200;
constexpr int modsPerInstance = 3000;
constexpr int packsPerInstance = 300;

// Reads <gameRoot>/saves, <gameRoot>/servers.dat and the folders of mods, resource packs and shaders. `cached` is
// what an earlier call returned for the same instance.
InstanceScan scanInstance(const QString& gameRoot, const InstanceScan* cached = nullptr);

// The file name of a mod or pack without ".jar" or ".zip" and ".disabled"; `off` says whether it had the latter.
QString modFileTitle(const QString& fileName, bool* off = nullptr);
// The same without its version: "sodium-fabric-0.6.0+mc1.21" is "sodium fabric" in every instance.
QString withoutVersion(const QString& title);
// The name and file name a mod's index file (.index/<slug>.pw.toml) gives, empty when it has none.
struct IndexEntry {
    QString name;
    QString fileName;
};
IndexEntry parseIndexFile(const QString& text);

// The typed text as lower case words.
QStringList words(const QString& text);
// Every word has to be in `hay` (lower case). A word at the very start counts most,
// one at the start of a later word next; -1 when a word is missing.
int score(const QString& hay, const QStringList& words);

struct Hit {
    QString instanceId;
    int index = 0;  // into that instance's items
    int score = 0;
    int instances = 1;  // how many have it, itself included
};

// The best `limit` items of one kind. Better matches first; among equals the
// instance that comes first in `order` (the one played last) wins, then the
// item that comes first in its instance. A mod or pack is there once, however many instances have it.
QList<Hit> find(const QStringList& order, const QHash<QString, InstanceScan>& scans, Item::Kind kind, const QStringList& words, int limit);

}  // namespace Portal::Palette
