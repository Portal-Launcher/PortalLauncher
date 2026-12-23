// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

namespace WorldTest {

// What the game says while a copy of a world is open in it, line by line.
class TrialLog {
   public:
    void add(const QString& line);

    // The player stands in the world. Said by the game's own server, the same in every language.
    bool entered() const { return m_entered; }
    // The world is being opened: from here on the game is past its title screen.
    bool opening() const { return m_opening; }
    // The game has come up. A question of its own can only come after this.
    bool up() const { return m_up; }
    // Everything of the world is on the disk.
    bool saved() const { return m_saved; }
    // Lines about land it could not read.
    int badLand() const { return m_badLand; }
    // Names of mods' blocks, things and creatures it did not know, and how often it said so.
    const QHash<QByteArray, int>& unknown() const { return m_unknown; }
    // The end of it, for finding out why it stopped.
    QString tail() const { return m_tail.join(QLatin1Char('\n')); }

   private:
    bool m_entered = false;
    bool m_opening = false;
    bool m_up = false;
    bool m_saved = false;
    int m_badLand = 0;
    QHash<QByteArray, int> m_unknown;
    QStringList m_tail;
};

}  // namespace WorldTest
