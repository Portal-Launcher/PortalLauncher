// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>

#include <QAbstractListModel>
#include <QHash>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include "crashfix/LogRuns.h"

class LaunchTask;
class LogModel;
namespace Portal {
class LogUpload;
}
class ThreadDump;

namespace Portal {

class InstanceItem;

// The rows of the console, for a list that draws only what is on screen.
class LogLines : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

   public:
    enum Roles { TextRole = Qt::UserRole + 1, LevelRole };

    explicit LogLines(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(m_text.size()); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return static_cast<int>(m_text.size()); }

    // `heads` is true where a warning or an error begins (see LogText::Chunk).
    void append(const QStringList& lines, const QList<int>& levels, const QList<bool>& heads);
    void clear();
    // A warning or error whose first lines leave begins at the first line that stays, so what is
    // left of it still counts.
    void trimFront(int n);

    QString textAt(int i) const { return m_text.at(i); }
    int levelAt(int i) const { return m_level.at(i); }
    bool headAt(int i) const { return m_head.at(i); }
    // How many warnings (1) or errors (2) begin in the lines held.
    int heads(int level) const { return level == 1 || level == 2 ? m_heads[static_cast<size_t>(level)] : 0; }
    const QStringList& all() const { return m_text; }
    const QList<int>& allLevels() const { return m_level; }
    qsizetype chars() const { return m_chars; }

   signals:
    void countChanged();

   private:
    void counted(int i, int delta);

    QStringList m_text;
    QList<int> m_level;
    QList<bool> m_head;
    std::array<int, 3> m_heads{};
    qsizetype m_chars = 0;
};

// The game's console: the run in progress, or the last one left on disk.
class InstanceLog : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(QObject* lines READ lines CONSTANT)
    Q_PROPERTY(int warningCount READ warningCount NOTIFY countsChanged)
    Q_PROPERTY(int errorCount READ errorCount NOTIFY countsChanged)
    Q_PROPERTY(bool live READ live NOTIFY liveChanged)
    Q_PROPERTY(int crashLine READ crashLine NOTIFY crashLineChanged)
    // Why the game in this log stopped: [{ line, title }], the likeliest first. Filled in a moment after the lines, for the
    // console once the game is over and for every file that is opened.
    Q_PROPERTY(QVariantList causes READ causes NOTIFY causesChanged)
    Q_PROPERTY(int hitCount READ hitCount NOTIFY hitsChanged)
    Q_PROPERTY(bool reading READ reading NOTIFY readingChanged)
    Q_PROPERTY(int maxLines READ maxLines CONSTANT)
    // Older lines that made room, or were not read: how many, or -1 for more than were counted.
    Q_PROPERTY(double droppedLines READ droppedLines NOTIFY droppedLinesChanged)
    // True while the game is being asked what its threads are doing.
    Q_PROPERTY(bool dumping READ dumping NOTIFY dumpingChanged)
    Q_PROPERTY(bool uploading READ uploading NOTIFY uploadChanged)
    // The link the last upload of this log made, the service uploads go to, and whether the person has
    // already said yes to sending logs there (the page asks once per service).
    Q_PROPERTY(QString uploadLink READ uploadLink NOTIFY uploadChanged)
    // The log went on after that upload, so it is worth sending again.
    Q_PROPERTY(bool uploadBehind READ uploadBehind NOTIFY uploadChanged)
    Q_PROPERTY(QString uploadHost READ uploadHost NOTIFY uploadChanged)
    Q_PROPERTY(bool uploadAgreed READ uploadAgreed NOTIFY uploadChanged)
    Q_PROPERTY(QString uploadError READ uploadError NOTIFY uploadChanged)
    // Nothing is read until the page says the console is on screen, and it is let go again when it is not.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QVariantList logs READ logs NOTIFY logsChanged)
    // What the log on screen says that the last good game before it did not: { lines, than }, the lines where such a warning
    // or error first stands and when that game was ("yesterday 21:02"). Empty until compare() was asked.
    Q_PROPERTY(QVariant news READ news NOTIFY newsChanged)
    // There is a good game to compare it with.
    Q_PROPERTY(bool comparable READ comparable NOTIFY logsChanged)
    Q_PROPERTY(bool comparing READ comparing NOTIFY newsChanged)
    Q_PROPERTY(QString selectedLog READ selectedLog WRITE setSelectedLog NOTIFY selectedLogChanged)

   public:
    explicit InstanceLog(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QObject* lines() const { return m_lines; }
    int warningCount() const { return m_warnings; }
    int errorCount() const { return m_errors; }
    bool live() const;
    int crashLine() const { return m_crashLine; }
    QVariantList causes() const { return m_causes; }
    int maxLines() const;
    double droppedLines() const { return static_cast<double>(m_dropped); }
    bool dumping() const { return m_dumping; }
    bool uploading() const;
    QString uploadLink() const;
    bool uploadBehind() const { return m_uploadBehind; }
    QString uploadHost() const;
    bool uploadAgreed() const;
    QString uploadError() const { return m_uploadError; }
    bool active() const { return m_active; }
    void setActive(bool on);

    QVariantList logs() const { return m_logs; }
    QString selectedLog() const { return m_selectedLog; }
    void setSelectedLog(const QString& id);
    // Every log there is: [{ id, name, end }]. The games come first, the newest on top, each named by when it was played
    // and how it ended with its crash report under it; the rest goes by its file name.
    Q_INVOKABLE void refreshLogs();
    Q_INVOKABLE void compare();
    QVariant news() const { return m_news; }
    bool comparing() const { return m_comparing; }
    bool comparable() const { return !goodBefore().isEmpty(); }
    Q_INVOKABLE void clear();
    // Looks for the text in every line, off this thread; searched() says when the answer is in. Lines that come
    // later are looked at as they arrive, so nothing is searched twice.
    Q_INVOKABLE void search(const QString& query);
    Q_INVOKABLE int hitAt(int i) const;
    Q_INVOKABLE bool isHit(int line) const;
    int hitCount() const { return static_cast<int>(m_hits.size()); }
    // A log on disk is being read; until it is, having no lines says nothing.
    bool reading() const { return m_reading; }
    // The lines where a warning (1) or an error (2) begins, in order: what warningCount and errorCount count,
    // so stepping through them meets each one once and not every line of its stack trace.
    Q_INVOKABLE QVariantList atLevel(int level) const;
    // The first line where a warning (1) or an error (2) begins, or -1.
    Q_INVOKABLE int firstAt(int level) const;
    Q_INVOKABLE void copyAll();
    Q_INVOKABLE void copyLine(int index);
    Q_INVOKABLE void copyLines(int from, int to);
    // Asks the running game for the state of its threads and writes it into the log.
    Q_INVOKABLE void dumpThreads();
    Q_INVOKABLE void openFolder();
    // Sends the log on screen, with what names the person taken out. agree records the yes to the question.
    Q_INVOKABLE void upload(bool agree = false);
    Q_INVOKABLE void copyLink();

    // Level of a console line: 0 plain, 1 warning, 2 error. A line of a stack
    // trace takes the level of the line it belongs to.
    static int levelOf(const QString& line, int previous);
    // Where the last block of errors begins, or -1.
    static int crashStart(const QList<int>& levels, const QStringList& lines);

   signals:
    void instanceChanged();
    void countsChanged();
    void liveChanged();
    void crashLineChanged();
    void causesChanged();
    void trimmed(int removed);
    void hitsChanged();
    // Lines left the front, and this many hits went with them.
    void hitsShifted(int removed);
    void searched();
    void readingChanged();
    void droppedLinesChanged();
    void dumpingChanged();
    // A thread dump is in the log, on these lines.
    void dumped(int first, int last);
    void activeChanged();
    void logsChanged();
    void newsChanged();
    void selectedLogChanged();
    void uploadChanged();

   private:
    void start();
    void loadFromDisk();
    void follow(LaunchTask* task);
    void take(const QStringList& lines, const QList<int>& floors);
    void push(const QStringList& lines, const QList<int>& levels, const QList<bool>& heads);
    void flushPending();
    void setDropped(qint64 lines);
    void setReading(bool on);
    void lookFrom(int from);
    // What the console holds as one text, with a note in front when older lines are missing.
    QString whole() const;
    void writeDump(const QStringList& lines);
    void recompute();
    // Where the run that is over went wrong, once its last lines are here.
    void findCrash();
    // Whether the end of the run is among the lines.
    bool hasEnd() const;
    // All lines this log has had, also those that made room or were cleared away.
    qint64 seenLines() const;
    void checkUpload();
    // Another log is on screen, or a new run began: its upload is another one.
    void resetUpload();
    void findCauses();
    // The log of the last good game before the one on screen, by its id, or empty.
    QString goodBefore() const;
    void dropNews();
    void nameLogs();
    void setCauses(const QVariantList& causes);

    QPointer<InstanceItem> m_item;
    LogLines* m_lines;
    int m_warnings = 0;
    int m_errors = 0;
    int m_crashLine = -1;
    QVariantList m_causes;
    QTimer m_causesSoon;
    int m_generation = 0;
    // The search: what is looked for, the lines that have it in rising order, and what tells a late answer apart.
    QString m_query;
    QList<int> m_hits;
    int m_searchRound = 0;
    int m_trimRound = 0;
    bool m_searching = false;
    bool m_reading = false;
    int m_previous = 0;
    bool m_previousFrame = false;
    bool m_active = false;
    QVariantList m_logs;
    // What is known of the files by their id, and the time each had when it was read.
    QHash<QString, QPair<double, LogRuns::Run>> m_runs;
    int m_runsRound = 0;
    QTimer m_logsSoon;
    QVariant m_news;
    bool m_comparing = false;
    int m_newsRound = 0;
    QString m_selectedLog;
    QPointer<LogModel> m_source;
    QList<QMetaObject::Connection> m_links;
    // Lines that wait to be hidden, cut and given a level; that happens on a worker, one batch at a time.
    QStringList m_pendingText;
    QList<int> m_pendingLevel;
    qsizetype m_pendingChars = 0;
    bool m_preparing = false;
    qsizetype m_inWork = 0;  // how many lines that batch has
    QTimer m_flush;
    qint64 m_dropped = 0;
    qint64 m_cleared = 0;
    ThreadDump* m_dump = nullptr;
    QPointer<LaunchTask> m_dumpTask;
    bool m_dumping = false;
    // How the dump under way begins in the log and how many lines it has, until it arrives there.
    QString m_dumpMark;
    int m_dumpLines = 0;
    LogUpload* m_upload = nullptr;
    QString m_uploadError;
    bool m_uploadBehind = false;
    // The log on screen was read from disk after the run it is of had ended.
    bool m_readAfter = false;
    // The instance, log and run the upload under way was made from.
    QString m_uploadFor;
    QString m_uploadLog;
    QPointer<LaunchTask> m_uploadRun;
};

}  // namespace Portal
