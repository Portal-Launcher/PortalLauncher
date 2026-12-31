// SPDX-License-Identifier: GPL-3.0-only
#include "HuntWorlds.h"

#include <QCoreApplication>
#include <QDebug>
#include <QPointer>
#include <QtConcurrentRun>

#include "minecraft/WorldBackup.h"

namespace Portal {

HuntWorlds::HuntWorlds(QObject* parent) : QObject(parent) {}

HuntWorlds::~HuntWorlds()
{
    if (m_stop)
        m_stop->store(true);
}

void HuntWorlds::copy(const QString& instanceRoot, const QString& worldsDir)
{
    if (m_stop)
        m_stop->store(true);
    m_root = instanceRoot;
    m_worlds = worldsDir;
    m_at = 0;
    m_of = 0;
    const int round = ++m_round;
    const auto stop = std::make_shared<std::atomic_bool>(false);
    m_stop = stop;
    QPointer<HuntWorlds> self(this);
    set(QStringLiteral("copying"));
    (void)QtConcurrent::run([self, round, stop, instanceRoot, worldsDir] {
        const WorldBackup::HuntResult result = WorldBackup::backupForHunt(instanceRoot, worldsDir, [self, round, stop](int at, int of) {
            if (stop->load())
                return false;
            QMetaObject::invokeMethod(
                qApp,
                [self, round, at, of] {
                    if (!self || self->m_round != round)
                        return;
                    self->m_at = at;
                    self->m_of = of;
                    emit self->changed();
                },
                Qt::QueuedConnection);
            return true;
        });
        if (!result.error.isEmpty())
            qWarning() << "The worlds could not be copied before the search for a broken mod:" << result.error;
        QMetaObject::invokeMethod(
            qApp,
            [self, round, result] {
                if (!self || self->m_round != round || result.stopped)
                    return;
                if (!result.error.isEmpty())
                    self->set(QStringLiteral("failed"), result.error);
                else
                    self->set(result.worlds > 0 ? QStringLiteral("done") : QString());
            },
            Qt::QueuedConnection);
    });
}

void HuntWorlds::again()
{
    if (m_state == QLatin1String("failed"))
        copy(m_root, m_worlds);
}

void HuntWorlds::goWithout()
{
    if (m_state == QLatin1String("failed"))
        set(QStringLiteral("without"));
}

void HuntWorlds::drop()
{
    if (m_stop)
        m_stop->store(true);
    m_stop.reset();
    ++m_round;
    m_state.clear();
    m_problem.clear();
}

void HuntWorlds::set(const QString& state, const QString& problem)
{
    m_state = state;
    m_problem = problem;
    emit changed();
}

QVariantMap HuntWorlds::view() const
{
    return { { QStringLiteral("state"), m_state },
             { QStringLiteral("at"), m_at },
             { QStringLiteral("of"), m_of },
             { QStringLiteral("problem"), m_problem } };
}

}  // namespace Portal
