// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

#include "discover/DiscoverFetch.h"
#include "updates/UpdateFacts.h"

namespace MoveVersion {

// How many of the mods there are for each of several Minecraft versions. CurseForge says it for all of them in one answer, and
// Modrinth for one version at a time, so those go out a few at a time, the versions most people would take first.
class MoveCounts : public QObject {
    Q_OBJECT

   public:
    MoveCounts(const QList<Updates::Have>& haves, const QString& loader, const QStringList& versions, const QStringList& channels, QObject* parent = nullptr);
    void start();
    void stop() { m_ended = true; }

    // The mods that are on and that a site knows. What is counted is counted out of these.
    int total() const { return static_cast<int>(m_mods.size()); }
    // -1 while it is not known.
    int ready(const QString& version) const { return m_ready.value(version, -1); }
    bool running() const { return m_running; }
    // Discovery's word for what went wrong, empty when nothing did. What was counted before it stands.
    QString problem() const { return m_problem; }

   signals:
    void changed();

   private:
    void byProject();
    void next();
    void count(const QString& version, const QSet<QString>& found);
    void answered(const Discovery::Reply& reply, const std::function<void(const QByteArray&)>& read);
    void fail(const QString& problem);

    QList<Updates::Have> m_mods;
    QString m_loader;
    QStringList m_versions;
    QStringList m_channels;
    QStringList m_queue;
    QHash<QString, Updates::Build> m_current;
    QHash<QString, QSet<QString>> m_flame;  // version -> the projects that are out for it
    QHash<QString, QList<Updates::Build>> m_builds;  // of the projects whose file is not known by its hash
    QHash<QString, int> m_ready;
    QString m_problem;
    int m_first = 0;
    int m_open = 0;
    bool m_running = false;
    bool m_ended = false;
};

}  // namespace MoveVersion
