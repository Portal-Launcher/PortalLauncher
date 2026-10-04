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

#include <atomic>

#include "InstanceTask.h"
#include "LauncherScanner.h"
#include "QObjectPtr.h"

namespace Technic {
class TechnicPackProcessor;
}

/** Turns an instance found in another launcher into one of ours. MultiMC-format
 *  instances are copied whole and keep their settings; everything else gets
 *  its game folder copied (minus the old launcher's own files) and a fresh
 *  component list for the game version and loader the scanner read. The
 *  source is never modified.
 */
class LauncherImportTask : public InstanceTask {
    Q_OBJECT

   public:
    explicit LauncherImportTask(LauncherImport::FoundInstance found) : m_found(std::move(found)) {}
    virtual ~LauncherImportTask() = default;

    /** The top-level names a copy of this instance leaves behind (the old launcher's own files). */
    static QStringList excludesFor(const LauncherImport::FoundInstance& found);

    /** Hard-link the mods and packs instead of copying them, where the two folders share a drive. */
    void setLinkShared(bool on) { m_linkShared = on; }

    /** What the copy stored here and what it linked instead, once it has run. */
    qint64 storedBytes() const { return m_storedBytes; }
    qint64 linkedBytes() const { return m_linkedBytes; }

    /** Stops between files; the task ends as aborted once the copy has really stopped. */
    bool abort() override;

   protected:
    void executeTask() override;

   private slots:
    void copyFinished();

   private:
    void finishMultiMC();
    void finishGeneric();
    void finishTechnic();

    QFuture<bool> m_copyFuture;
    std::atomic<bool> m_cancel{ false };
    bool m_linkShared = false;
    std::atomic<qint64> m_storedBytes{ 0 };
    std::atomic<qint64> m_linkedBytes{ 0 };
    QString m_copyError;
    QFutureWatcher<bool> m_copyFutureWatcher;
    const LauncherImport::FoundInstance m_found;
    shared_qobject_ptr<Technic::TechnicPackProcessor> m_technicProcessor;
};
