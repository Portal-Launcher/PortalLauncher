// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include <memory>

#include "modplatform/ModIndex.h"
#include <functional>

#include "net/ContentCache.h"
#include "net/NetJob.h"
#include "store/ContentSwap.h"
#include "tasks/Task.h"

namespace Discovery {

// One file to put into one folder of an instance, with the project it belongs to.
struct InstallStep {
    ModPlatform::IndexedPack pack;
    ModPlatform::IndexedVersion version;
    QString folder;
    QString indexDir;
    // The world it goes into, when it goes into one: deleted meanwhile, its folder must not come back without it.
    QString world;
    QString title;
    bool dependency = false;
    QString dependentOn;
    QString previousFile;
    QString packOrigin;
    bool userUpdated = false;
    // The file itself when it is on this PC already, fetched by hand. It is copied, never moved.
    QString local;
    // What this takes the place of is switched off and not thrown away, unless its SHA-1 is one of `portalPut`: only
    // what Portal put there itself goes without a trace.
    bool switchOff = false;
    QStringList portalPut;
};

// Downloads the files of an install, checks them against the hashes the sites
// gave, and writes the .index entries the launcher reads installed content from.
// It is what ResourceDownloadTask does, without the retry window a failed
// download would open, so the page can say what went wrong itself.
//
// Everything goes in as one: the files are gathered beside the instance's own, and only when all of them
// are there do they take their places together with their entries. Stopped, failed or cut off by a power
// cut, the instance is what it was before.
class FilesTask : public Task {
    Q_OBJECT

   public:
    FilesTask(QList<InstallStep> steps, const QString& gameVersion, const QString& loader);
    // The instance they go into. Without it each folder is changed on its own.
    void setInstance(const QString& instanceRoot, const QString& gameRoot);

    bool abort() override;
    // The steps whose file could not be had, and the HTTP status each one got (0 when none arrived).
    struct Failure {
        int step = -1;
        int status = 0;
        // Set when it was this PC that would not take the file: a full drive, a folder that may not be written to.
        QString problem;
    };
    QList<Failure> failures() const { return m_failures; }
    const QList<InstallStep>& steps() const { return m_steps; }
    // What something else needed and turned out to be there already, from the other site or put in by hand.
    QStringList alreadyThere() const { return m_alreadyThere; }
    // Something the install needs that is there and switched off. It is switched on in the same change.
    struct Wake {
        QString folder;
        QString fileName;
        QString title;
    };
    void setWake(const QList<Wake>& wake) { m_wake = wake; }
    // The other way round: these are switched off in the same change.
    void setRest(const QList<Wake>& rest) { m_rest = rest; }
    // What was switched on, by name.
    QStringList woken() const { return m_woken; }

   protected:
    void executeTask() override;

   private:
    struct Place {
        std::shared_ptr<ContentSwap> swap;
        QString root;
        QString staged;
    };
    void gather();
    bool worldsThere() const;
    // The files of these steps that have to come from the site, once the store has given what it has.
    void download(const QList<int>& steps);
    void finishFiles();
    // Files fetched by hand are measured once more here: between being found and being copied they could be changed.
    void checkLocal(std::function<void()> then);
    // Takes these into the store, off this thread, and goes on when it is done.
    void keepInStore(const QList<int>& steps, std::function<void()> then);
    QList<int> arrived(const QSet<int>& missing) const;
    QList<ContentCache::Wanted> wanted(const QList<int>& steps) const;
    void failDownload(const QString& reason);
    void lookForTwins();
    // A mod that is in the instance under another name or from another site, or twice in this very install.
    struct Twins {
        struct There {
            QString fileName;
            bool off = false;
        };
        QHash<int, There> there;
        QSet<int> doubles;
        // Files that make room and that Portal put there itself (see InstallStep::portalPut).
        QSet<QString> ours;
    };
    void putIn(const Twins& twins);
    // The one moment in which anything the player has is touched.
    void change(const QStringList& indexDirs);
    QString rootOf(const QString& folder) const;
    std::shared_ptr<ContentSwap> swapFor(const QString& root);
    void failWith(const QString& reason);
    // Whatever was gathered goes, and the next one may work on this instance.
    void letGo();

    QString m_instanceRoot;
    QString m_gameRoot;
    QHash<QString, std::shared_ptr<ContentSwap>> m_swaps;
    QList<Place> m_places;
    QStringList m_alreadyThere;
    QList<Wake> m_wake;
    QList<Wake> m_rest;
    QStringList m_woken;
    bool m_over = false;

    QList<InstallStep> m_steps;
    QString m_gameVersion;
    QString m_loader;
    NetJob::Ptr m_job;
    Task::Ptr m_storing;
    QList<Failure> m_failures;
    // Steps served from the content pool need no download and no pooling afterwards.
    QList<bool> m_pooled;
    // Which step each download is for; its address can change on the way.
    QHash<const Net::Request*, int> m_stepOf;
};

// Writes the entry that says where a file came from, replacing the one of an older
// version (and removing that version's file). False when the entry could not be written or the old file
// would not go.
bool writeIndexEntry(const InstallStep& step);

// "The newest of what fits", worded as a person would say it, for a download that failed with this status.
QString downloadProblem(const QString& title, int status, const QString& raw);

// The name a pack's new instance gets: its own, or with " (2)", " (3)" after it when the
// library already has an instance called that, so two copies can be told apart.
QString freeInstanceName(const QString& wanted, const QStringList& taken);

// An updated pack's instance name: the old version in it becomes the new one. A name without
// the old version in it, or a pack that never had its version written down, stays as it is.
// Only the version as a whole counts: the "1" of a pack is not the one in "1.20.1".
QString updatedInstanceName(const QString& name, const QString& oldVersion, const QString& newVersion);

}  // namespace Discovery
