// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

// The log files of an instance as the games they are from: when one was played, for how long and how it ended. All of it
// is read from the files themselves, and where the times do not add up nothing is claimed.
namespace LogRuns {

enum class End { Unknown, Fine, Crashed };

struct Run {
    // When it began and how long it ran; 0 and -1 when the log does not say.
    double start = 0;
    int seconds = -1;
    End end = End::Unknown;
    bool operator==(const Run&) const = default;
};

// Takes a log in pieces of any size, from the beginning.
class Reader {
   public:
    void feed(const QByteArray& piece);
    // `name` is the file's name and `changed` when it was last written, in ms. The game's own names carry the day
    // ("2026-12-19-2.log.gz"); latest.log was written until its last line.
    Run finish(const QString& name, double changed);

   private:
    void take(const QByteArray& line);

    QByteArray m_rest;
    QByteArray m_tail;
    int m_first = -1;
    int m_last = -1;
    bool m_midnight = false;
    bool m_stopping = false;
};

// A log of the game itself, not of a mod or the debug log beside it.
bool isGameLog(const QString& name);
// When a crash report was written, by its name ("crash-2026-12-19_20.26.11-client.txt"), or else by the file's time.
double timeOfReport(const QString& name, double changed);
// Whether something written then came out of this game.
bool within(const Run& run, double when);

// "Today 20:14, crashed after 12 min", "Yesterday 21:02, 1 h 40 min, fine". Empty when the time is not known.
QString nameOf(const Run& run, const QDateTime& now);
// "today 20:14", to stand in a sentence.
QString whenOf(double when, const QDateTime& now, bool begins);

// What kind of line it is: without its time, its thread and every number, so the same trouble of two days reads the same.
QString kindOf(const QString& line);
// Which of these lines (warnings and errors, by index into `lines`) are of a kind that `before` does not have, each kind once.
QList<int> newKinds(const QStringList& lines, const QList<int>& marked, const QSet<QString>& before);

struct Words {
    Q_DECLARE_TR_FUNCTIONS(LogRuns)
};

}  // namespace LogRuns
