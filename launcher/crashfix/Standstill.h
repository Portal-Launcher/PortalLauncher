// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>

#include "crashfix/CrashTrace.h"

// A game whose picture stands still, told from the lines the runtime's helper writes every second (see RunNotes and
// FrameMeter.java), and what it stands in, told from a list of its threads. Text in, facts out.
namespace Standstill {

// Reads the helper's lines as they come, in pieces of any size.
class Meter {
   public:
    void feed(const QByteArray& piece);
    // Seconds without a single picture up to the last line; 0 when there was one in it.
    int still() const;
    // It stands still for longer than any game does by itself: a minute after a world has loaded, three while one loads.
    // Never before a world was there: starting a big pack takes as long as it takes.
    bool stuck() const;

   private:
    QByteArray m_rest;
    qint64 m_world = -1;
    qint64 m_from = -1;
    qint64 m_last = -1;
};

struct Place {
    // The list says what the picture waits for at all. Without it nothing is known.
    bool known = false;
    // It only waits for the screen to take the next picture, as a game does whose window is hidden.
    bool onScreen = false;
    // The mod whose code it stands in, and its file. Empty for the game itself, a library, or a package nobody has.
    QString mod;
    QString file;
    // The lines of that thread, as an error has them.
    QStringList frames;
};
Place placeIn(const QStringList& threads, const CrashTrace::Owners& owners);

// What is kept when the player ends such a game, in the form of a crash report, so everything that reads one reads this.
constexpr const char* kHead = "---- The game stood still, noted by Portal ----";
QString reportOf(const Place& place, int seconds, const QStringList& threads, const QDateTime& now);

}  // namespace Standstill
