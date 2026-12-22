// SPDX-FileCopyrightText: 2022 Sefa Eyeoglu <contact@scrumplex.net>
//
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "FileSystem.h"
#include "Filter.h"
#include "tasks/Task.h"

#include <QFuture>
#include <QFutureWatcher>
#include <functional>

/*
 * Migrate existing data from other MMC-like launchers.
 */

class DataMigrationTask : public Task {
    Q_OBJECT
   public:
    explicit DataMigrationTask(const QString& sourcePath, const QString& targetPath, Filter pathmatcher);
    ~DataMigrationTask() override = default;

    // Called once there is room for everything and before the first file is copied.
    void whenCopyStarts(std::function<void()> then) { m_starts = std::move(then); }
    // Portal was used on the target since the copy stopped: what is there is the player's, and stays.
    void keepWhatIsThere() { m_copy.keepExisting(true); }
    // The files that could not be copied.
    QStringList failedFiles() const { return m_copy.failed(); }

   protected:
    virtual void executeTask() override;

   protected slots:
    void dryRunFinished();
    void dryRunAborted();
    void copyFinished();
    void copyAborted();

   private:
    const QString m_sourcePath;
    const QString m_targetPath;
    const Filter m_pathMatcher;

    FS::copy m_copy;
    int m_toCopy = 0;
    std::function<void()> m_starts;
    QFuture<bool> m_copyFuture;
    QFutureWatcher<bool> m_copyFutureWatcher;
};
