// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include "modplatform/ModIndex.h"
#include "net/NetJob.h"
#include "tasks/Task.h"

namespace Discovery {

// One file to put into one folder of an instance, with the project it belongs to.
struct InstallStep {
    ModPlatform::IndexedPack pack;
    ModPlatform::IndexedVersion version;
    QString folder;
    QString indexDir;
    QString title;
    bool dependency = false;
    QString dependentOn;
    QString previousFile;
    QString packOrigin;
    bool userUpdated = false;
};

// Downloads the files of an install, checks them against the hashes the sites
// gave, and writes the .index entries the launcher reads installed content from.
// It is what ResourceDownloadTask does, without the retry window a failed
// download would open, so the page can say what went wrong itself.
class FilesTask : public Task {
    Q_OBJECT

   public:
    FilesTask(QList<InstallStep> steps, const QString& gameVersion, const QString& loader);

    bool abort() override;
    // The steps whose file could not be had, and the HTTP status each one got (0 when none arrived).
    struct Failure {
        int step = -1;
        int status = 0;
    };
    QList<Failure> failures() const { return m_failures; }
    const QList<InstallStep>& steps() const { return m_steps; }

   protected:
    void executeTask() override;

   private:
    void finishFiles();

    QList<InstallStep> m_steps;
    QString m_gameVersion;
    QString m_loader;
    NetJob::Ptr m_job;
    QList<Failure> m_failures;
    // Steps served from the content pool need no download and no pooling afterwards.
    QList<bool> m_pooled;
    // Which step each download is for; its address can change on the way.
    QHash<const Net::Request*, int> m_stepOf;
};

// Writes the entry that says where a file came from, replacing the one of an older
// version (and removing that version's file).
void writeIndexEntry(const InstallStep& step);

// "The newest of what fits", worded as a person would say it, for a download that failed with this status.
QString downloadProblem(const QString& title, int status, const QString& raw);

// The name a pack's new instance gets: its own, or with " (2)", " (3)" after it when the
// library already has an instance called that, so two copies can be told apart.
QString freeInstanceName(const QString& wanted, const QStringList& taken);

// An updated pack's instance name: the old version in it becomes the new one. A name without
// the old version in it, or a pack that never had its version written down, stays as it is.
QString updatedInstanceName(const QString& name, const QString& oldVersion, const QString& newVersion);

}  // namespace Discovery
