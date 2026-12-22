// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QString>

// A settings file that could not be read whole is copied next to itself as
// "<name>.bad" before anything can write over it, and the window says so.
// The readers (INIFile, the account list, the instance groups) call keep();
// the window takes what was kept and shows it.
namespace SetAside {

struct Kept {
    QString file;  // the damaged file
    QString copy;  // where the copy went, empty when it could not be made
    enum class What { Damaged, Unreadable, NotSaved, Newer } what = What::Damaged;  // the middle two: just now, not for good
    QString why;  // in words, for the toast
};

// A name next to `path` for a copy of it: "<name>.bad", or a dated one when that is taken. A copy kept earlier stays.
QString freeName(const QString& path);

// In both: `why` is what the window tells the player; empty says nothing, for a store that tells by itself or a file that
// means nothing to anybody. `copy` is where it went.

// Copies `path` aside. True when a copy is there: made now, or earlier in this run of the same damaged file. False when none
// could be made, and then the file must not be written over.
bool keep(const QString& path, const QString& why, QString* copy = nullptr);

// Renames `path` aside: nothing is left under its own name. Also for a file that cannot be read, and so not copied either.
bool moveAside(const QString& path, const QString& why, QString* copy = nullptr);

// Tells the window that a file cannot be read just now, once per file per run. Nothing is copied or written.
void waiting(const QString& path, const QString& why);

// The same for one that a newer Portal wrote: nothing is wrong with it.
void newer(const QString& path, const QString& why);

// The same for one that cannot be saved.
void notSaved(const QString& path);

// What was kept since the last call, oldest first.
QList<Kept> take();

// Says when something was kept, so a window that is up hears about it.
class Notifier : public QObject {
    Q_OBJECT
   signals:
    void kept();
};
Notifier* notifier();

}  // namespace SetAside
