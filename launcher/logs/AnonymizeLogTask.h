// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFutureWatcher>
#include <QString>

#include <functional>

#include "crashfix/LogScrub.h"
#include "tasks/Task.h"

// Gets a log ready to leave the PC (see anonymizeLog) without holding up the window. Stopping it leaves everything as it was.
class AnonymizeLogTask : public Task {
    Q_OBJECT
   public:
    // `first` is run on the text before anything else, on the same worker: to cut it short, say.
    AnonymizeLogTask(QString log, LogScrub::Known known, std::function<QString(const QString&)> first = {});

    // Below this a log is done before anybody notices, and needs no task.
    static constexpr qsizetype WorthAWorker = 200000;

    // Once it has succeeded.
    QString result() const { return m_result; }

    bool canAbort() const override { return true; }

   protected:
    void executeTask() override;

   private:
    QString m_log;
    LogScrub::Known m_known;
    std::function<QString(const QString&)> m_first;
    QFutureWatcher<QString> m_working;
    QString m_result;
};
