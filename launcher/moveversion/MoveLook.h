// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <memory>

#include "MovePlan.h"
#include "discover/DiscoverFetch.h"
#include "discover/FittingBuild.h"
#include "minecraft/runtime/ModCheck.h"

namespace Updates {
class TargetLook;
}

namespace MoveVersion {

// Finds out what a move to one version does to an instance. The sites are asked first, and as soon as they answered there is
// a plan to show. Then the new jars are asked whether they start beside each other, and an older build is taken where the
// newest does not. Changes nothing.
class MoveLook : public QObject {
    Q_OBJECT

   public:
    struct Ask {
        QList<Updates::Have> haves;
        Discovery::Target target;
        Runtime::LoaderFacts loader;
        QStringList channels;
        QString game;       // the instance's own game folder, which is only read
        QString downloads;  // where the player's browser puts files
        QString keep;       // where what is used of those is kept
    };

    explicit MoveLook(Ask ask, QObject* parent = nullptr);
    ~MoveLook() override;

    void start();
    // The player has fetched something by hand.
    void lookInDownloads();

    const Discovery::Target& target() const { return m_ask.target; }
    const Plan& plan() const { return m_plan; }
    // There is a plan to look at.
    bool planned() const { return m_planned; }
    // And nothing about it will change any more by itself.
    bool settled() const { return m_settled; }
    // Discovery's word for what went wrong with a site, empty when nothing did.
    QString problem() const { return m_problem; }

   signals:
    void changed();

   private:
    void takeIn();
    void downloadsFirst(const std::function<void()>& then);
    void fit();
    void fitted(const QStringList& keys, const QList<Discovery::JarChoice>& choices);
    void olderOf(const QStringList& keys);
    void workOut();
    void settle();
    void fail(const QString& problem);

    Ask m_ask;
    Facts m_facts;
    Plan m_plan;
    Updates::TargetLook* m_look = nullptr;
    QHash<QString, QList<Updates::Build>> m_older;  // by project, newest first
    std::shared_ptr<std::atomic_bool> m_stop = std::make_shared<std::atomic_bool>(false);
    int m_rounds = 0;
    int m_pending = 0;
    bool m_planned = false;
    bool m_settled = false;
    QString m_problem;
};

}  // namespace MoveVersion
