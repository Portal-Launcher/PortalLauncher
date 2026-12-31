// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "evenings/YearBook.h"

namespace Portal {

class Library;
class StatsBackend;
class Window;

// A year of playing told in full, in QML as `Year`: from the Portal account, which knows every PC, or from what this
// PC has when there is none. The account is asked when somebody opens the page, once a day at most.
class YearBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)

   public:
    explicit YearBackend(Window* window);
    ~YearBackend() override;
    static YearBackend* of(Window* window);
    // The statistics kept with this account are deleted, and with them what this PC kept of them.
    static void forget(const QString& account);

    int revision() const { return m_revision; }

    // Asks the account about a year when it is time to.
    Q_INVOKABLE void want(int year);
    // Again, after it did not work.
    Q_INVOKABLE void again(int year);
    // { state (ready, loading, offline, failed), source (account, here), at (when the account said so), year, seconds, plays,
    // daysPlayed, longest, first: { start, pack }, firstEver, previous: { seconds, plays }, months: [{ from, to, seconds }],
    // packs: [{ name, seconds, instanceId }], people: [{ id, name, evenings, plays }], servers: [{ name, seconds }],
    // mods: [{ name, seconds, site, project }], advancements: [{ id, name, at }], advancementCount }. `account`: whether the
    // player keeps statistics with a Portal account. A state other than ready can still carry an older answer.
    Q_INVOKABLE QVariantMap year(int year, bool account) const;

   signals:
    void changed();

   private:
    QVariantMap fromAccount(int year, const QJsonObject& body) const;
    QVariantMap fromHere(int year) const;
    void ask(int year);
    void save();
    void bump();

    QPointer<Window> m_window;
    QPointer<Library> m_library;
    QPointer<StatsBackend> m_stats;
    Evenings::YearBook m_book;
    // How asking stands, by account and year: "loading", "offline" or "failed".
    QHash<QString, QString> m_state;
    mutable QHash<int, QVariantMap> m_here;
    QThreadPool m_writer;
    QTimer m_again;
    int m_revision = 0;
};

}  // namespace Portal
