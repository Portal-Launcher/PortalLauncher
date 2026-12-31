// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>

#include <optional>

#include "GuestLists.h"

namespace PortalAccount {

// On which evenings friends were in a world of this PC, for one question: whether they keep it going together from now
// on. It is asked after the second such evening, on that evening only, and once for a world, ever. Kept on this PC and
// with nothing in it but that; no network and no window.
class WorldNights {
   public:
    // Shorter than this was a look around.
    static constexpr qint64 kLongEnough = 20 * 60 * 1000;
    struct Offer {
        WorldKey world;
        QString name;
        QStringList people;
    };

    static WorldNights read(const QJsonValue& kept);
    // Nothing when a newer Portal wrote what was read.
    std::optional<QJsonObject> json() const;

    // What comes after midnight belongs to the evening before.
    static QString evening(const QDateTime& now);
    // An ordinary world was left, and these friends were in it for long enough. True when something changed.
    bool note(const WorldKey& world, const QString& name, const QStringList& people, const QString& evening);
    std::optional<Offer> offer(const QString& evening) const;
    // Answered, whichever way.
    void done(const WorldKey& world);

   private:
    bool m_newer = false;
    QJsonObject m_worlds;
};

}  // namespace PortalAccount
