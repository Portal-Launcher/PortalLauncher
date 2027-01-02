// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QProcess>
#include <QString>
#include <QStringList>

namespace Sandbox {

// How a game is put in its box when its process is made.
struct Ticket {
    QString box;
    // Mods may start other programs. Those are in the same box.
    bool helpers = false;

    bool isValid() const { return !box.isEmpty(); }
};

// Makes the next start() of this process a start in the box. With `suspended` the program waits until somebody lets it go.
// False when Windows refused to make what it takes; the process is then not to be started.
bool putInBox(QProcess* process, const Ticket& ticket, bool suspended, QString* why = nullptr);

// A wrapper command starts the game itself, so it is handed Portal in the place of Java: Portal with these words puts the game in
// the box, passes on what it says and ends when it does.
QStringList wordsForWrapper(const Ticket& ticket, const QString& java, const QStringList& arguments);
// At the very start of the launcher: does that and returns the game's exit code. -1 when this start is an ordinary one.
int runForWrapper(int argc, char* argv[]);

}  // namespace Sandbox
