// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

class BaseInstance;

// The mods a search for a broken mod has switched off for one of its tests, and the way back.
//
// A held mod has the same name a player's own "off" gives it (`x.jar.disabled`), so older versions of
// Portal and other launchers know it. What tells the two apart is the search's journal,
// `.portal-hunt.json` in the instance folder: it lists exactly the files the search switched off, and
// it is written before a file is renamed. Whoever is about to use the mods folder asks here first.
namespace ModHold {

QString journalOf(const QString& instanceRoot);
QJsonObject read(const QString& instanceRoot);
// False when it is not safely on disk; nothing may be switched off then.
bool write(const QString& instanceRoot, const QJsonObject& journal);

// The files a journal says are switched off, by the name they have when on.
QStringList offIn(const QJsonObject& journal);

// Files are switched off by a search right now, or the journal is there and cannot be read, so they may be. One look at a
// small file, nothing when there is none.
bool held(const QString& instanceRoot);
// False when the journal is there and cannot be read.
bool readable(const QString& instanceRoot);

struct Released {
    int back = 0;
    // Files that could not be renamed. They stay in the journal, and held() stays true.
    QStringList stuck;
};
// Puts back what a search switched off. Can be called any number of times. The rest of the journal
// stays, so the search can be picked up again.
Released release(const QString& instanceRoot, const QString& modsDir);

// A search is open for this instance in this run of the launcher: what is off is off on purpose, and a
// start of the game is one of its tests.
bool live(const QString& instanceRoot);
void setLive(const QString& instanceRoot, bool on);

// What to do before something reads or changes the mods folder as the player's own set.
enum class Answer {
    Free,    // nothing is held, or it was just put back
    Search,  // a search is open; what is off belongs to its test
    Busy,    // the game is running, so nothing can be renamed now
    Stuck,   // a file could not be put back
    Unread,  // the journal is there and another program has it, so nobody knows
};
Answer settle(const QString& instanceRoot, const QString& modsDir, bool gameRunning, QStringList* stuck = nullptr);
// The answer in words, empty for Free.
QString reason(Answer answer, const QStringList& stuck);
// Both for an instance: empty once its mods are the player's own set, else why they are not.
QString unsettled(const BaseInstance* instance);

}  // namespace ModHold
