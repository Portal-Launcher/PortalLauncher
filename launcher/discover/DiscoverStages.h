// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QVariantMap>

// A project page is published in parts, each as soon as its own request has
// answered: what the project is (header, gallery, links), its description, its
// versions, who made it, and the names of what its versions need. This keeps
// where each part stands, so every part has its own placeholder and its own
// failure and nothing waits for the slowest request. Plain values only.
namespace Discovery {

class ProjectStages {
   public:
    enum Part { Detail, Description, Versions, Members, Names, PartCount };

    // A request for the part is out. A part that is already there stays shown while it is asked for again.
    void begin(Part part);
    // The part is there. `saved` marks the copy kept from an earlier run: a fresh answer may still follow.
    void arrived(Part part, bool saved = false);
    // The request failed. A part that is already there stays; only a part with nothing to show is in error.
    void failed(Part part, const QString& problem);
    // The request was called off before it answered: the part is where it was before.
    void cancelled(Part part);
    // Forgets what was there (the versions of another instance are not this one's).
    void clear(Part part);

    bool has(Part part) const { return m_parts[part].has; }
    bool loading(Part part) const { return m_parts[part].loading; }
    bool saved(Part part) const { return m_parts[part].has && m_parts[part].saved; }
    QString problem(Part part) const { return m_parts[part].has ? QString() : m_parts[part].problem; }
    // "idle", "loading", "ready" or "error", as the page reads it.
    QString state(Part part) const;
    // Any request still out.
    bool busy() const;

    // For the page: { detail, description, versions, members, names } with a state each,
    // "<part>Error" with the kind of failure, and `saved` when something shown is a kept copy.
    QVariantMap toMap() const;

    // The page as a whole. It cannot do without what the project is and its versions:
    // "loading" until both have settled, then "ready" when either is there and "error"
    // when neither is. A project the site does not have is an error at once.
    QString pageState() const;
    // "missing", "rateLimited", "server" or "offline" when the page is in error.
    QString pageError() const;

    static QString name(Part part);

   private:
    struct One {
        bool has = false;
        bool loading = false;
        bool saved = false;
        bool tried = false;
        QString problem;
    };
    bool settled(Part part) const { return m_parts[part].has || (m_parts[part].tried && !m_parts[part].loading); }

    One m_parts[PartCount];
};

// Loading ahead of a click is a guess, so it is held to a few projects a minute
// for each site and to none for a while after a site asked for fewer requests.
class PrefetchBudget {
   public:
    // True when one more project may be loaded ahead from `source` now; it is then counted.
    bool take(const QString& source, qint64 nowMs, int perMinute);
    // Nothing more from `source` until then.
    void holdOff(const QString& source, qint64 untilMs);
    int taken(const QString& source, qint64 nowMs) const;

   private:
    QHash<QString, QList<qint64>> m_taken;
    QHash<QString, qint64> m_hold;
};

}  // namespace Discovery
