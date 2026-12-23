// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

#include <atomic>
#include <memory>

namespace Portal {

// The copy of an instance's worlds that is made before a search for a broken mod asks the player to play until the game
// crashes: a crash can hurt a world, and the backup before each launch is off unless somebody switched it on. No test
// starts before the copy is there, or the player said to go on without it.
class HuntWorlds : public QObject {
    Q_OBJECT

   public:
    explicit HuntWorlds(QObject* parent = nullptr);
    ~HuntWorlds() override;

    // Copies what changed since its newest backup. Answers with changed().
    void copy(const QString& instanceRoot, const QString& worldsDir);
    void again();
    void goWithout();
    // The search is over or waits: a copy under way stops after the world it is at.
    void drop();
    // Whether a test may start.
    bool settled() const { return m_state != QLatin1String("copying") && m_state != QLatin1String("failed"); }
    // { state: ""|"copying"|"done"|"failed"|"without", at, of, problem }. "" when there is no world to copy.
    QVariantMap view() const;

   signals:
    void changed();

   private:
    void set(const QString& state, const QString& problem = {});

    QString m_root;
    QString m_worlds;
    QString m_state;
    QString m_problem;
    int m_at = 0;
    int m_of = 0;
    // Tells an answer of an earlier copy from this one's.
    int m_round = 0;
    std::shared_ptr<std::atomic_bool> m_stop;
};

}  // namespace Portal
