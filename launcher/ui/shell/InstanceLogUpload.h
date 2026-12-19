// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QString>

#include "crashfix/LogScrub.h"
#include "net/NetJob.h"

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
    // The last link made for an instance in this run of the launcher, for a note to a pack's owner.
    static QString lastLink(const QString& instanceId) { return s_links.value(instanceId); }

    bool busy() const { return m_running; }
    void start(const QString& text, const QString& instanceId);

   signals:
    void finished(const QString& link, const QString& error);

   private:
    void send(const QString& text, const QString& instanceId);

    NetJob::Ptr m_job;
    bool m_running = false;
    static QHash<QString, QString> s_links;
};

}  // namespace Portal
