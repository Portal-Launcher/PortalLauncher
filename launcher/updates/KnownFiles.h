// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

#include <functional>

#include "UpdateFacts.h"
#include "UpdateScan.h"
#include "discover/DiscoverFetch.h"

namespace Updates {

// What every file in the folders of an instance is. Most of them have an entry that says it. The ones somebody put there by
// hand have none, so both sites are asked about what is in them. A file neither site knows stays a stranger.
class KnownFiles : public QObject {
    Q_OBJECT

   public:
    explicit KnownFiles(QList<Place> places, QObject* parent = nullptr);
    // Of the files without an entry, only these are asked about.
    void setOnly(const QSet<QString>& files) { m_only = files; }
    void start();

    const QList<Have>& haves() const { return m_haves; }
    // The key of a file nobody knows is its name and not a project's.
    static bool stranger(const QString& key);
    // "create-1.21.1-6.0.6.jar" as "create", for a file with no better name.
    static QString plainTitle(const QString& fileName);

   signals:
    // `problem` is Discovery's word for what went wrong with a site, empty when nothing did.
    void finished(const QString& problem);

   private:
    void ask();
    void askFlame();
    void name();
    void part(const Discovery::Reply& reply, const std::function<void(const QByteArray&)>& read);
    void end(const QString& problem);

    QList<Place> m_places;
    QSet<QString> m_only;
    QList<Have> m_haves;
    QHash<QString, QString> m_prints;  // a stranger's key -> CurseForge's own kind of hash
    QSet<QString> m_found;
    std::function<void()> m_next;
    int m_pending = 0;
    bool m_ended = false;
};

}  // namespace Updates
