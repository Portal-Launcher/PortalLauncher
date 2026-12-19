// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>

class QProcess;

// Asks a running game what each of its threads is doing, for a game that hangs. A JDK has the tools
// for it (jcmd, jstack); the smaller runtimes most games start with do not, so any JDK on this PC
// will do, and on Linux and macOS the game can be asked directly.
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
    };

    explicit ThreadDump(QObject* parent = nullptr) : QObject(parent) {}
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

   signals:
    void finished(const QStringList& lines);
    // The game was asked directly and writes the answer into its own log.
    void askedGame();
    // No tool was there at all, or the ones there got no answer (`found`).
    void failed(bool found);

   private:
    void next();
    void run(const QStringList& arguments, bool listing);
    void ended(const QString& output, bool listing);
    bool signalGame() const;

    Game m_game;
    QList<Way> m_ways;
    Way m_way;
    QProcess* m_process = nullptr;
    qint64 m_pid = -1;
    int m_run = 0;
    bool m_found = false;
    bool m_busy = false;
};
