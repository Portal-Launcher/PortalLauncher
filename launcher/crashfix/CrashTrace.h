// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include "minecraft/runtime/ModCheck.h"

// The error a game stopped in, read line by line: which code was running, and which mod that code is from. A mod
// is named by what its jar holds, so a crash report of a loader that prints no mod names can still be read. Plain
// text in, plain facts out: no files, no instance.
namespace CrashTrace {

// One "at ..." line.
struct Frame {
    // The class, with dots, and the method in it.
    QString owner;
    QString method;
    // The mod the line itself names, for a loader or a mixin that writes it: an id, not looked up yet.
    QString mod;
    // The jar the line names, when it does.
    QString jar;
    // Where the line starts in the text it was read from.
    qsizetype at = -1;
};

// An exception with its lines. "Caused by" starts another one.
struct Trace {
    QString error;    // java.lang.NullPointerException
    QString message;  // what it says after the colon, first line only
    QList<Frame> frames;
    qsizetype at = -1;
};

// The error the game stopped in and what caused it, outermost first. From the crash report when the text holds one,
// else from the last place the log says the game fell over. Empty when it only has errors the game went on after.
QList<Trace> crashIn(const QString& text);

// Minecraft, Java, the mod loader or a library everything shares: never somebody's mod.
bool isPlatform(const QString& owner);
// Minecraft's own code.
bool isGame(const QString& owner);

// Whose code a class is, asked of the jars in the mods folder.
class Owners {
   public:
    explicit Owners(const QList<::Runtime::ModFile>& mods);

    bool isEmpty() const { return m_mods.isEmpty(); }
    // The one mod file a class is from, by its package. Empty for a package no jar has or several have: a wrong name is
    // worse than none.
    QString ofClass(const QString& owner) const;
    // The one mod file for an id, a title or a jar's name.
    QString ofName(const QString& name) const;
    // The mod file a line of an error is from: what the line itself says first, then the package.
    QString of(const Frame& frame) const;
    // What a mod file calls itself, its id, and its version.
    QString nameOf(const QString& file) const;
    QString idOf(const QString& file) const;
    QString versionOf(const QString& file) const;
    // A mod whose work is to hand calls on to others (Fabric API, Architectury): in the trail of nearly every crash.
    bool passesOn(const QString& file) const;

   private:
    const ::Runtime::ModSays* saysOf(const QString& file) const;

    QList<::Runtime::ModFile> m_mods;
    // Package folder to file; empty for one that several jars have.
    QHash<QString, QString> m_on;
    QHash<QString, QString> m_off;
};

// Where a crash showed: the first line of the deepest cause that is a mod's.
struct Place {
    QString file;  // the mod's jar, empty when only the line's own word for it is known
    QString mod;   // what to call it: its title, or the id the line gave
    qsizetype at = -1;
};
Place placeOf(const QList<Trace>& crash, const Owners& owners);

// A method, class or field one piece of code asked for that is not there.
struct Missing {
    bool found = false;
    QString what;       // net.foo.Bar.baz
    QString owner;      // net.foo.Bar
    QString askedBy;    // the mod file that asked, empty when unknown
    QString askedByName;
    QString askedOf;    // the mod file it was asked of, empty when no mod here has it
    QString askedOfName;
    bool ofGame = false;    // it was asked of Minecraft
    bool ofLoader = false;  // or of the mod loader
    qsizetype at = -1;
};
Missing missingIn(const QList<Trace>& crash, const Owners& owners);
// The same without a crash around it, for a log that only has the line.
QString missingName(const QString& error, const QString& message);

// What makes two crashes the same one: the kind, the mod, the error and the first lines that are a mod's, without line
// numbers and without the parts of a name that are made up anew at every start.
QString signature(const QString& kind, const QString& mod, const QList<Trace>& crash);
QString plainFrame(const Frame& frame);

// The folder a class is in, cut the way the jars' list is: "com/foo/bar".
QString folderOf(const QString& owner);

}  // namespace CrashTrace
