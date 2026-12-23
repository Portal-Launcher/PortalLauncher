// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QSet>
#include <QString>
#include <QStringList>

// What has to be true before Play can start the game, worked out from plain facts so the
// new window can say it on the button and ask it in its own dialog, before anything is
// started. The classic window keeps its old boxes; nothing here opens a widget.
namespace PlayFlow {

struct Facts {
    // The account the start would use, as far as can be told without asking Microsoft.
    //   ready     signed in, nothing to check
    //   check     has to be checked with Microsoft first (that happens on the way, no question)
    //   expired   the sign-in ran out; only signing in again fixes it
    //   none      no account at all
    //   choose    accounts exist but none is the default and the instance names none
    //   noGame    the account does not own Minecraft
    QString account = QStringLiteral("ready");
    QString accountName;
    QString accountId;
    // Offline mode was asked for (the menu's "Play offline"); no account is needed then.
    bool offline = false;

    // Already started by something else: the classic window, or a start still being torn down.
    bool runningElsewhere = false;
    // The version files are broken, or the instance cannot be started for another reason.
    bool cantLaunch = false;
    QString cantLaunchWhy;

    // It went to another version, and the mods its worlds were tried with are not there yet.
    bool modsMissing = false;

    // It came back from its archive without this many of its files, because no site had them that moment.
    int filesMissing = 0;

    // Java: only checked when the launcher will not find or fetch one itself.
    bool javaChosenByHand = false;
    bool javaFound = true;
    QString javaPath;

    // Memory in MiB. available is 0 when it could not be read.
    quint64 maxMemory = 0;
    quint64 availableMemory = 0;
    quint64 totalMemory = 0;
    bool warnLowMemory = true;

    // A managed pack whose newer version is waiting, and the instance asked to be offered it on Play.
    bool packUpdateWaiting = false;
    bool packUpdateOnPlay = false;
    QString packFrom;
    QString packTo;
};

// The first thing in the way of a start.
struct Stop {
    enum class Kind {
        Go,     // nothing in the way
        Block,  // cannot start; `fix` is the one thing that changes that
        Ask,    // can start, but the player chooses first
    };
    Kind kind = Kind::Go;
    // block: running, cantLaunch, signIn, signInAgain, chooseAccount, noGame, java
    // ask:   worldMods, missingFiles, memory, packUpdate
    QString what;
    // What the button says while this is so ("Sign in to play"), and the sentence under it.
    QString word;
    QString title;
    QString detail;
    // The key of the thing that fixes it, and its label. Empty when there is none.
    QString fix;
    QString fixLabel;

    bool go() const { return kind == Kind::Go; }
};

// Goes through the checks in the order a player would want them, skipping the questions
// already answered in this start (by their `what`).
Stop firstStop(const Facts& facts, const QSet<QString>& answered = {});

// The same for the account alone, which is the one thing worth saying on every Play
// before it is pressed. Go when the account is fine.
Stop accountStop(const Facts& facts);

// True when the memory the instance asks for would not fit in what is free, by the same
// rule the launch step uses (70% of the most it may take).
bool lowMemory(quint64 maxMemory, quint64 availableMemory);

// The fix to offer next to a reason a start failed with: "files", "java", "signInAgain", "memory", or empty.
QString fixForReason(const QString& reason);

}  // namespace PlayFlow
