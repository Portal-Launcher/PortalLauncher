// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

// What has to come out of a log before it leaves the PC: sign-in tokens, the Windows user name
// (in paths and anywhere else), the player's account names and ids, and email addresses. What is
// left still says everything that matters about a crash.
namespace LogScrub {

struct Known {
    // Minecraft profile names and ids of the accounts on this PC.
    QStringList names;
    QStringList ids;
    // The Windows account name, and anything else that names the person (the PC's own name).
    QStringList people;
};

QString scrub(const QString& text, const Known& known);

// Paste services keep so many lines; a longer log keeps its start and its end (where a crash is) and
// says what was left out. maxLines 0 keeps everything.
QString fit(const QString& text, int maxLines);

}  // namespace LogScrub
