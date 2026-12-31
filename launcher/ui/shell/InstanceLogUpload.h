// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>

#include "crashfix/LogScrub.h"
#include "net/NetJob.h"

class LaunchTask;

namespace Portal {

// Sends one log to the paste service chosen in Settings, after taking out what names the person
// (see crashfix/LogScrub), and brings the link back. Nothing is sent before the page has asked.
class LogUpload : public QObject {
    Q_OBJECT
   public:
    explicit LogUpload(QObject* parent = nullptr);

    // The service as Settings has it: its host for the question, and whether a run may use it.
    static QString host();
    static QString base();
    // The text as it would leave: scrubbed and cut to what the service keeps.
    static QString prepared(const QString& text);
    // Who uses this PC and plays on it, to be taken out of a log.
    static LogScrub::Known known();

    // What an upload made: the address, the run of the game the log belonged to, and how many lines the log had.
    struct Link {
        QString address;
        QPointer<LaunchTask> run;
        qint64 lines = 0;
        bool over = false;  // the run had ended when the log was read, so its end is in there
    };
    // The link of one log of an instance (its place under the game's folder, empty for the console), or an empty one.
    // A new run writes a new log, so a link only counts while `run` is still the one it was made in. Null is the time
    // before the first run in this session.
    static Link linkOf(const QString& instanceId, const QString& log, LaunchTask* run);
    static void keep(const QString& instanceId, const QString& log, const Link& link);
    // The address of a whole log of this run, for a note about how it ended.
    static QString linkOfEnd(const QString& instanceId, LaunchTask* run);

    bool busy() const { return m_running; }
    void start(const QString& text, const QString& instanceId, const QString& log = {}, LaunchTask* run = nullptr, qint64 lines = 0, bool over = false);

   signals:
    void finished(const QString& link, const QString& error);

   private:
    // `link` has no address yet.
    void send(const QString& text, const QString& instanceId, const QString& log, const Link& link);

    NetJob::Ptr m_job;
    bool m_running = false;
    static QHash<QString, Link> s_links;
};

}  // namespace Portal
