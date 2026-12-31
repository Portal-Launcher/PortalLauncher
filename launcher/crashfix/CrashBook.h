// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

// What is known about the crashes of one instance on this PC: each crash, what was tried after it, and how that went.
// The next game answers for every way that was tried, so nobody is offered twice what did not help, and what helped
// once is offered first the next time. Kept beside the instance in portal-crashes.json; it never leaves the PC.
namespace CrashBook {

// How a way that was tried went.
enum class Answer {
    Waiting,  // no game since
    No,       // the same crash again
    Yes,      // the game got past the point where it crashed
    Unknown,  // another crash, too early to say
};

struct Way {
    QString key;   // as in CrashLadder: "memory", "update"
    // What exactly was done, for telling "updated to 0.6.3" from "updated to 0.6.4": "update:0.6.4". What it was is the key.
    QString mark;
    // What to call it in a sentence: "More memory", "Sodium 0.6.4".
    QString what;
    double when = 0;
    Answer answer = Answer::Waiting;
    bool operator==(const Way&) const = default;
};

struct Entry {
    double when = 0;
    QString identity;
    QString signature;
    QString kind;
    // What happened, in a sentence.
    QString title;
    // The mod it leads to, when one does. `sure` when the report or a search says it was this one.
    QString modId;
    QString modFile;
    QString mod;
    QString modVersion;
    bool sure = false;
    int stage = 0;
    int seconds = -1;
    int worldSeconds = 0;
    // What was different from the last game that went well ("Sodium 0.6.1 to 0.6.2").
    QStringList changed;
    QList<Way> ways;
    bool solved = false;
    double solvedAt = 0;
    // The way that did it; empty when it just did not come back.
    QString solvedBy;
    QString solvedWhat;
    // It was taken for solved and came back.
    bool back = false;
    // The crash before this one was another, and is gone.
    bool another = false;
    // The player put the row away.
    bool dismissed = false;
    // Where its log was uploaded to, by the player.
    QString link;

    bool operator==(const Entry&) const = default;
};

struct Book {
    QList<Entry> entries;  // newest first
    bool operator==(const Book&) const = default;
};

constexpr int kKept = 30;

// A game that ended without a crash.
struct Good {
    double when = 0;
    int stage = 0;
    int worldSeconds = 0;
};

bool same(const Entry& a, const Entry& b);

// Writes a crash down and lets it answer for what was tried after the one before. One that is there already only has its
// facts brought up to date.
void crashed(Book& book, Entry entry);
// A game went well: far enough past the last crash, and that one is solved. True when something changed.
bool wentWell(Book& book, const Good& game);
// The player took a way out of the newest crash, or took that back.
void tried(Book& book, const Way& way);
bool untried(Book& book, const QString& mark);
// A search for a broken mod ended with this one.
void foundBySearch(Book& book, const QString& file, const QString& id, const QString& name, const QString& version);

const Entry* newest(const Book& book);
const Entry* find(const Book& book, const QString& identity);
// The crash before this one with the same signature, when there is one.
const Entry* before(const Book& book, const Entry& entry);
// Every way that was tried for this crash and did not help, over all the times it came, the last one first.
QList<Way> failed(const Book& book, const Entry& entry);
// Whether a way was tried in vain. "memory" is one way whatever the number; the others are told apart by what was done.
bool inVain(const Book& book, const Entry& entry, const QString& key, const QString& mark);
// The way that ended this crash, here or in another instance on this PC.
std::optional<Way> cure(const QList<Book>& books, const QString& signature);
// The crash a mod is named for that still counts for the version that is there now: a mod updated since has a clean slate
// once its crash is solved.
const Entry* ofMod(const Book& book, const QString& file, const QString& id, const QString& version);

// The words for it.
struct Words {
    Q_DECLARE_TR_FUNCTIONS(CrashBook)
};
// "today", "yesterday", "on Friday", "on 3 December": to follow a verb.
QString dayOf(double when, double now);
// What the page says under a crash: whether it is the same one as before, what did not help, what is being tried.
// Empty for a crash that is new and untouched.
QString storyOf(const Book& book, const Entry& entry, double now);
// "Stopped the game on Friday with 6.2" for the mod's own row.
QString rowLine(const Entry& entry, double now);

// The file. One written by a newer Portal is neither read nor written over: `newer` says so.
QByteArray toJson(const Book& book);
std::optional<Book> fromJson(const QByteArray& json, bool* newer = nullptr);
QString fileOf(const QString& instanceRoot);
// Any thread; reading waits for a change that is being written.
Book load(const QString& instanceRoot);
// Reads, changes and writes in one go. Nothing is written when `edit` changed nothing. Returns what is known now.
Book change(const QString& instanceRoot, const std::function<void(Book&)>& edit);
// For a copy of the instance.
void forget(const QString& instanceRoot);

}  // namespace CrashBook
