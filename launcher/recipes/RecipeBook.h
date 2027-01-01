// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <memory>

#include "RecipeFile.h"

// Every recipe of an instance, read from the game's jar, its mods and its data packs without starting the game.
namespace Recipes {

// Where to look. All of it is only read.
struct Places {
    QString gameJar;
    QString loaderJar;    // NeoForge and Forge keep the tags of their own in a jar of theirs
    QStringList mods;
    QStringList packs;    // data packs for the whole instance: zips and folders
    QList<std::pair<QString, QStringList>> worlds;  // the name of a world and its own packs
    QString assetsIndex;  // names in other languages than English aren't in the jar
    QString assetsObjects;
    QString language;     // "de_de", as the game has it
    QString loader;       // "neoforge", which counts as a mod that is there
    bool newLayout = true;  // data/<mod>/recipe since 1.21, recipes before
    // Looking at the mods for what they bring: the list has their items only, those without a recipe as well. The rest
    // is there for the names and pictures of what goes into them.
    bool modsOnly = false;
};

// One jar inside a mod, or the mod's own.
struct Part {
    QString file;
    QString inner;  // "META-INF/jarjar/x.jar"
    QList<QByteArray> assets;  // the names under assets/
};

struct Card {
    Kind kind = Kind::Other;
    QByteArray id;
    QByteArray type;
    int width = 0;
    int height = 0;
    int ticks = 0;
    float experience = 0;
    QString world;
    QList<Slot> in;
    QList<Slot> out;
};

class Book {
   public:
    // `done` hears how many of the files are through. Nothing when it was stopped.
    static std::shared_ptr<Book> open(const Places& places, const QString& cacheFile, const std::atomic_bool* stop, const std::function<void(int, int)>& done = {});

    // The things that can be looked up, by name. A number stands for one of them from here on.
    const QList<int>& listed() const { return m_listed; }
    QByteArray thing(int number) const { return m_things.value(number); }
    int find(const QByteArray& thing) const { return m_numbers.value(thing, -1); }
    QString name(int number) const;
    QString nameOf(const QByteArray& thing) const;
    // Whose it is: "Create".
    QString ownerOf(const QByteArray& thing) const;
    // The ones a search means, the likeliest first.
    QList<int> search(const QString& text) const;

    // What a slot takes, with every tag looked up. Things nobody here has are left out.
    QList<QByteArray> choices(const Slot& slot) const;
    QList<QByteArray> inTag(const QByteArray& tag) const;

    QList<int> madeBy(int number) const;
    QList<int> usedIn(int number) const;
    Card card(int recipe) const;

    int recipes() const { return static_cast<int>(m_recipes.size()); }
    int unreadable() const { return m_unreadable; }
    // Those of the mods themselves.
    int ofMods() const { return m_ofMods; }
    // Files read anew, the rest was known from last time.
    int fresh() const { return m_fresh; }
    bool has(const QByteArray& mod) const { return m_mods.contains(mod); }
    const QList<Part>& parts() const { return m_parts; }

   private:
    struct Entry {
        int id = 0;
        int type = 0;
        int world = -1;
        Kind kind = Kind::Other;
        quint8 width = 0;
        quint8 height = 0;
        qint32 ticks = 0;
        float experience = 0;
        // Into m_words: for each place how many things it takes and then those, three numbers each.
        int from = 0;
        int in = 0;
        int out = 0;
    };
    class Builder;

    QString written(int number) const;
    void allIn(int tag, QList<int>* to, QSet<int>* seen) const;

    QList<QByteArray> m_things;
    QHash<QByteArray, int> m_numbers;
    QHash<int, QString> m_names;
    QHash<QByteArray, QString> m_mods;
    QHash<int, QList<int>> m_tags;   // a tag to what it has
    QHash<int, QList<int>> m_inTags;  // a thing to the tags it is in
    QList<Entry> m_recipes;
    QList<int> m_words;
    QHash<int, QList<int>> m_made;
    QHash<int, QList<int>> m_used;
    QStringList m_worlds;
    QSet<int> m_here;  // what is listed
    QList<int> m_listed;
    QStringList m_folded;  // the names of m_listed for searching
    QList<Part> m_parts;
    int m_unreadable = 0;
    int m_ofMods = 0;
    int m_fresh = 0;
};

}  // namespace Recipes
