// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <functional>

#include "modplatform/ModIndex.h"
#include "portalaccount/SameMods.h"

// Where the mods of a friend's world can be had. The friend's launcher only named them and gave their sums;
// everything about a download comes from Modrinth and CurseForge.
//
// That a site knows a file says nothing about anybody having looked at it: anyone can upload, and a lookup by its
// sum also finds what is hidden or still waiting for review. So a file counts as listed only when its project is
// public and approved, and only when the sum the site gives is the very one the friend's PC gave. What arrives is
// measured against the friend's sum once more by whoever downloads it.
namespace Discovery {

struct WorldMatch {
    enum class Where {
        Modrinth,
        CurseForge,
        // On CurseForge, by an author who lets nobody but CurseForge hand it out: the person fetches it there.
        CurseForgePage,
        // On neither, or not listed there. Named, never fetched.
        NotListed,
        // A site that may have it did not answer.
        Unknown,
    };
    Where where = Where::NotListed;
    PortalAccount::WorldMod mod;
    // Not for NotListed and Unknown. The version carries the friend's own sum.
    ModPlatform::IndexedPack pack;
    ModPlatform::IndexedVersion version;
    QString title;
    // The project's page.
    QString page;
};

// What the sites answered, read without trusting it. `wanted` by SHA-1. Each returns only what fits.
QHash<QString, WorldMatch> readModrinthFiles(const QByteArray& body, const QHash<QString, PortalAccount::WorldMod>& wanted);
QHash<QString, WorldMatch> readCurseforgeFiles(const QByteArray& body, const QHash<QString, PortalAccount::WorldMod>& wanted);
// Fills in the projects and keeps only what belongs to one that is public and approved.
void listedOnModrinth(QHash<QString, WorldMatch>& found, const QByteArray& projects);
void listedOnCurseforge(QHash<QString, WorldMatch>& found, const QByteArray& projects);

class WorldModsFind : public QObject {
    Q_OBJECT
   public:
    // `done` hears of every mod once, in the order they were given, and is not called after this is destroyed.
    using Done = std::function<void(const QList<WorldMatch>& matches)>;
    WorldModsFind(QList<PortalAccount::WorldMod> mods, Done done, QObject* parent);
    void start();

   private:
    void askModrinth();
    void askModrinthProjects();
    void askCurseforge();
    void askCurseforgeProjects();
    void finish();
    // Sends one request for each part of a list and goes on when all have answered.
    void inParts(const QStringList& all, int most, const std::function<void(const QStringList& part, std::function<void()> answered)>& send, const std::function<void()>& then);
    QHash<QString, PortalAccount::WorldMod> left() const;

    QList<PortalAccount::WorldMod> m_mods;
    Done m_done;
    QHash<QString, WorldMatch> m_found;
    QHash<QString, WorldMatch> m_looking;
    // Somebody did not answer, so what was not found may still be there.
    bool m_unsure = false;
};

}  // namespace Discovery
