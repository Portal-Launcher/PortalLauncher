// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "InstanceScreenshots.h"
#include "evenings/Evening.h"

namespace Portal {

class Library;
class StatsBackend;
class Window;

// What stands behind a day, a month or a year of the statistics, and what was played with whom, in QML as `Evenings`:
// the play history with the record of where each session was (evenings/EveningKeeper), and beside it the pictures, the
// advancements and the changed mods of that time. All of it is on this PC, and nothing here asks anybody.
class EveningsBackend : public QObject {
    Q_OBJECT
    // Goes up whenever an answer below may have changed.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    // The logs of the time before this record are being read: what was played with whom may still grow.
    Q_PROPERTY(bool looking READ looking NOTIFY changed)

   public:
    explicit EveningsBackend(Window* window);
    ~EveningsBackend() override;
    static EveningsBackend* of(Window* window);

    int revision() const { return m_revision; }
    bool looking() const;

    // What was played from one moment to another, ms since 1970, in one instance (empty: in all) and by one player (a
    // Minecraft ID; empty: by everybody): { byPack, seconds, rows: [{ instanceId, name, known, start, end, seconds, times,
    // places: [{ kind, key, folder, name, address, seconds, there }], people: [{ id, name, friend, seconds }], others,
    // pictures: [{ shotId, thumbnail, taken }] (the first six), shots: [shotId], advancements: [{ id, name, at }],
    // mods: { added, removed, updated }, crashes }] }. Up to a week it is one row for each sitting, oldest first; a longer
    // time has one row for each instance, the longest first. `known`: the instance is still here. The pictures, the
    // advancements and the mods come a moment later, with another revision.
    Q_INVOKABLE QVariantMap between(double from, double to, const QString& instanceId = {}, const QString& player = {}) const;
    // The days that filled one hour of the week (Stats.play().hours), newest first: [{ from, to, seconds }].
    Q_INVOKABLE QVariantList hourDays(int slot, const QString& instanceId = {}, const QString& player = {}) const;
    // Instances that are gone and were played here, the longest first: [{ instanceId, name, seconds, last,
    // pack }]. `pack` is "modrinth:<project>" or "curseforge:<project>" where it came from a site.
    Q_INVOKABLE QVariantList gone(const QString& player = {}) const;

    // What was played with somebody: { evenings, atLeast, first, last, seconds, packs: [{ instanceId, name, known, evenings }],
    // worlds: [{ instanceId, folder, name, there, evenings }], pictures: { instanceId, count } }. `evenings` is 0 when there is nothing, or when they
    // are blocked. `atLeast`: there may have been more than Portal kept.
    Q_INVOKABLE QVariantMap together(const QString& id) const;
    // The evenings with somebody, the newest first: [{ from, to, instanceId, name, known, place, seconds }].
    Q_INVOKABLE QVariantList eveningsWith(const QString& id) const;
    // Everybody you were in a game with, most evenings first: [{ id, name, friend, evenings, atLeast, last, instanceId, pack }].
    // `player`: only what this one played, which leaves out meetings from before Portal noted who was playing.
    Q_INVOKABLE QVariantList company(const QString& player = {}) const;

    // The accounts of this launcher that have played: [{ id, name, current }], the one that plays now first.
    Q_INVOKABLE QVariantList players() const;
    // Sessions nobody was noted for; they count for everybody together only.
    Q_INVOKABLE int unnamed() const;

    // Who was in the games of one instance, and when: [{ id, name, spans: [from, to, from, to, ...] }], most evenings first.
    Q_INVOKABLE QVariantList companyIn(const QString& instanceId) const;
    // Who was there at a moment: [{ id, name }].
    Q_INVOKABLE QVariantList withAt(const QString& instanceId, double at) const;

    // The last time a world was played: { start, seconds, people, others, advancements: [name] }. Empty when Portal did not
    // note it.
    Q_INVOKABLE QVariantMap lastIn(const QString& instanceId, const QString& folder) const;

    // The line after a game: { shown, seconds, people: [{ id, name, friend }], others, pictures: [shotId], offer }. Shown until
    // five in the morning or the next game, after ten minutes with somebody. `offer` is at most one: { kind: "send", world,
    // name } | { kind: "add", id, name, evenings } | { kind: "keep", folder, world, id, name }, or empty.
    Q_INVOKABLE QVariantMap after(const QString& instanceId) const;
    // An offer was taken or turned down: no other comes this evening, and this one not for a while.
    Q_INVOKABLE void answered(const QVariantMap& offer);

    // Where a first of the lifetime record was done, when that was on this PC: { instanceId, pack, known, kind, key, folder,
    // name, there }, or empty.
    Q_INVOKABLE QVariantMap firstAt(const QString& player, const QString& what, double at) const;

    // For the year (YearBackend): what an instance is or was called, and who somebody is; nothing for somebody blocked or
    // without a name.
    QString instanceName(const QString& id) const;
    QVariantMap person(const QString& id) const;

   signals:
    void changed();

   private:
    // The pictures of an instance, newest first, as last read from its folder.
    struct Pictures {
        QList<InstanceScreenshots::Found> all;
        qint64 readAt = 0;
        bool reading = false;
    };
    using Stretch = QPair<qint64, qint64>;
    // Those there are now; a folder that was not looked at for a moment is read again, and what is new comes with `changed`.
    const QList<InstanceScreenshots::Found>& pictures(const QString& instanceId) const;
    QVariantMap rowOf(const Evenings::Sitting& row, const QList<Stretch>& times, bool wanting) const;
    QVariantMap placeMap(const QString& instanceId, const Evenings::Place& place) const;
    QVariantMap personMap(const QString& id, const QString& then) const;
    QVariantList peopleOf(const QList<Evenings::Person>& people) const;
    // Of a sitting those it was played with: on a server full of strangers that is only friends.
    QVariantList companyOf(const Evenings::Sitting& sitting, int* others) const;
    QVariantMap offerFor(const QString& instanceId, const Evenings::Sitting& sitting) const;
    const QHash<QString, Evenings::Together>& everybody() const;
    // What an instance is or was called, and whether it is still here.
    QString instanceName(const QString& id, const QString& then, bool* known) const;
    const QHash<QString, QString>& goneNames() const;
    QString gameRoot(const QString& instanceId) const;
    void bump();
    void bumpSoon();

    QPointer<Window> m_window;
    QPointer<Library> m_library;
    QPointer<StatsBackend> m_stats;
    mutable QHash<QString, Pictures> m_pictures;
    mutable QHash<QString, Evenings::Together> m_everybody;
    mutable int m_everybodyAt = -1;
    mutable QHash<QString, QString> m_names;
    mutable QHash<QString, QString> m_gone;
    mutable int m_goneAt = -1;
    mutable QThreadPool m_pool;
    QTimer m_soon;
    // Five in the morning, while there is a line that ends then.
    mutable QTimer m_over;
    int m_revision = 0;
};

}  // namespace Portal
