// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 */

#pragma once

#include <QFuture>
#include <QFutureWatcher>
#include <QList>
#include <atomic>

#include "store/StoreTakeIn.h"
#include "tasks/Task.h"

/** One pass of the shared mod store over the given instances, as a task: every
 *  mod, resource pack and shader pack that is stored already becomes a name of
 *  the stored copy (bytes compared first), new ones go into the store, and what
 *  nothing uses any more is let go. Files a running game holds are skipped,
 *  never broken. The launcher runs the same pass by itself (StoreKeeper); this
 *  is for the classic window's menu, which asks for it now. */
class ContentPoolDedupTask : public Task {
    Q_OBJECT

   public:
    explicit ContentPoolDedupTask(QList<StoreTakeIn::Instance> instances, QObject* parent = nullptr);

    StoreTakeIn::Report report() const { return m_report; }
    StoreTakeIn::Sweep swept() const { return m_swept; }

    bool abort() override;

   protected:
    void executeTask() override;

   private:
    QList<StoreTakeIn::Instance> m_instances;
    StoreTakeIn::Report m_report;
    StoreTakeIn::Sweep m_swept;
    std::atomic_bool m_aborted = false;

    QFuture<void> m_future;
    QFutureWatcher<void> m_watcher;
};
