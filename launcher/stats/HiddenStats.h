// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

namespace Portal {

// The instances the player left out of their statistics: a copy to try something in, a world for testing. What is
// played in them is written down like everything else, so nothing is lost and taking one back in brings all of it.
//
// Kept in the launcher's settings by the instance's folder and its own ID. A folder that was renamed is still the same
// instance, and a new instance in the folder of a deleted one is not.
class HiddenStats : public QObject {
    Q_OBJECT
   public:
    static HiddenStats* get();

    bool has(const QString& instanceId) const;
    void set(const QString& instanceId, bool hidden);
    // Every one of them, those whose instance was deleted since included: their hours stay out too.
    QSet<QString> ids() const;

   signals:
    void changed();

   private:
    explicit HiddenStats(QObject* parent);
    QHash<QString, QString> kept() const;
};

}  // namespace Portal
