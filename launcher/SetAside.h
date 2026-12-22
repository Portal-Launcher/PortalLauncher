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
    QString why;  // in words, for the toast
    bool closed = false;  // nothing is wrong with it as far as anybody knows: it could not be opened
};

// Copies `path` aside, once per file per run. Returns the copy's path, or empty when it could not be made.
QString keep(const QString& path, const QString& why);

// Says that `path` has not opened for a while, by the same way. Nothing is copied, since nothing could be.
void unopened(const QString& path, const QString& why);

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
