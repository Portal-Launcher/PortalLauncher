// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>

#include <optional>

// A game that is set aside: its window is hidden, it stands still and its memory is given back, until it is woken where
// it was. What is done to the process is here; when, and that the world was saved before, is up to who calls it.
namespace PlayFlow {

struct AsideGame {
    qint64 pid = 0;
    // When the process started, as the system counts it. Another one that gets the same id later is never touched.
    quint64 started = 0;
    // The windows that were hidden.
    QList<quint64> windows;
    // How much memory it held before and after, in bytes.
    qint64 before = 0;
    qint64 after = 0;
};

// Windows can, the others have nobody who could hide another program's window.
bool canSetAside(qint64 pid);

// What the player would do: a press of Escape. With `front` the game first takes itself for the window in front.
bool pressEscape(qint64 pid, bool front);
// As if the player had gone to another window, which is when Minecraft pauses by itself.
void lookAway(qint64 pid);

// Minecraft says this each time it pauses a world of the player's own, and saves it then.
bool saysItSaves(const QString& line);
// Everything the process has written so far, so that it can be told when it is done. -1 when nobody knows.
qint64 writtenBy(qint64 pid);

// Hides it, stops it and gives its memory back. Nothing when that did not work; then the game goes on as before.
std::optional<AsideGame> setAside(qint64 pid);
// Lets it go on and shows its windows. False when there is no such game any more.
bool wake(const AsideGame& game, bool show = true);

// The games that are aside are written down, so that the next start can wake them if Portal goes down without having
// done it: nobody else could reach them.
bool writeAside(const QString& path, const QList<AsideGame>& games);
QList<AsideGame> readAside(const QString& path);
// Wakes what the file names, and removes it.
int wakeLeftBehind(const QString& path);

}  // namespace PlayFlow
