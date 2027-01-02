// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <functional>

class QProcess;

// Asks a running game what each of its threads is doing, for a game that hangs. A JDK has the tools
// for it (jcmd, jstack); the smaller runtimes most games start with do not, so any JDK on this PC
// will do, and on Linux and macOS the game can be asked directly.
//
// Nothing here waits on the interface thread: the tools are looked for on a worker and run as processes
// of their own. One attempt has about 20 seconds in all, however many tools there are; when they run out
// it ends with askedGame() or failed(), the same as when the last tool got no answer.
class ThreadDump : public QObject {
    Q_OBJECT
   public:
    // One program that can ask: what it is given is `before`, the process number, `after`.
    struct Way {
        QString program;
        QStringList before;
        QStringList after;
        // It can also list the games that run, for when the number is that of a program around the game.
        bool lists = false;
    };
    struct Game {
        qint64 pid = -1;
        // The Java it was started with, and others on this PC that may have the tools.
        QString java;
        QStringList otherJavas;
        // Looks for more of them when those have no tool. Called on a worker thread.
        std::function<QStringList()> findOthers;
        // Nothing was put in front of the game, so a signal sent to the process reaches Java itself.
        bool direct = false;
        // A game in the sandbox, which no tool gets at, answers for itself. False when it cannot be asked.
        std::function<bool(QObject* context, std::function<void(const QStringList&)> done)> inside;
    };

    explicit ThreadDump(QObject* parent = nullptr);
    ~ThreadDump() override;

    // The programs on disk that could do it, best first: those of the game's own Java, then the others.
    // Reads the disk.
    static QList<Way> ways(const QString& java, const QStringList& otherJavas);
    // The process number of the game in what `jcmd -l` prints, or -1 when there is none or more than one.
    static qint64 onlyGame(const QString& listed);
    // The dump in a tool's output, without what the tool says around it; empty when it holds none.
    static QStringList linesOf(const QString& output);

    bool busy() const { return m_busy; }
    void start(const Game& game);
    // The last attempt ended because its time was up, not because every tool had been tried.
    bool timedOut() const { return m_timedOut; }

   signals:
    void finished(const QStringList& lines);
    // The game was asked directly and writes the answer into its own log.
    void askedGame();
    // No tool was there at all (`found` false), or the ones there got no answer in the time there is (`found`
    // true, and timedOut() says whether the time ran out).
    void failed(bool found);

   private:
    void next();
    void run(const QStringList& arguments, bool listing);
    void ended(const QString& output, bool listing);
    // The end of an attempt no tool answered: the game is asked directly where that can be done.
    void askGameItself();
    // The time for the whole attempt is up.
    void outOfTime();
    bool signalGame() const;

    Game m_game;
    QList<Way> m_ways;
    Way m_way;
    QProcess* m_process = nullptr;
    qint64 m_pid = -1;
    int m_run = 0;
    bool m_found = false;
    bool m_busy = false;
    bool m_timedOut = false;
    // Runs from start() to the end of the attempt, over the search and every tool together.
    QTimer m_deadline;
};
