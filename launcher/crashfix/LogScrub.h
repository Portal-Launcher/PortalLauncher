// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

// What has to come out of a log: sign-in tokens, the name of the person's account on this PC, the
// player's account names and ids, servers kept private and email addresses. What is left still says everything that
// matters about a crash.
//
// There are two depths. hide() is for the log on screen, and what the new window copies from it: tokens,
// session ids, email addresses and the user folder are gone, the player's own name is still there.
// scrub() is for what leaves the PC and takes out the player too, and network addresses. Both can be
// run over their own output without changing it again.
namespace LogScrub {

struct Known {
    // Minecraft profile names and ids of the accounts on this PC.
    QStringList names;
    QStringList ids;
    // The name of the account on this PC, and anything else that names the person (the PC's own name).
    QStringList people;
    // The tokens of the accounts, so one is found wherever it turns up and not only where it is named.
    QStringList secrets;
    // The person's home folder, for a home that is not where the system usually puts it.
    QStringList homes;
    // The servers this person keeps private, without their port.
    QStringList servers;
};

// What this PC says about who is using it: the account name, the PC's name, the home folder and the
// servers kept private.
Known ofThisPc();

// Only what can be used to act as the person: sign-in tokens, keys, cookies and passwords in addresses.
// Cheap on a line that has none of them, so the launcher runs it over every line before it reaches the disk.
QString secrets(const QString& text);

QString hide(const QString& text, const Known& known);
QString scrub(const QString& text, const Known& known);

// Paste services keep so many lines; a longer log keeps its start and its end (where a crash is) and
// says what was left out. maxLines 0 keeps everything.
QString fit(const QString& text, int maxLines);

}  // namespace LogScrub
