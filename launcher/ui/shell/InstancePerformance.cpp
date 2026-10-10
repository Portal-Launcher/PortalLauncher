// SPDX-License-Identifier: GPL-3.0-only
#include "InstancePerformance.h"

#include <QCoreApplication>
#include <QtConcurrentRun>

#include <cmath>

#include "InstanceItem.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/runtime/LaunchStore.h"

namespace Portal {

namespace {

int seconds(qint64 millis)
{
    return millis > 0 ? std::max(1, static_cast<int>(std::lround(static_cast<double>(millis) / 1000.0))) : 0;
}

}  // namespace

InstancePerformance::InstancePerformance(QObject* parent) : QObject(parent) {}

QObject* InstancePerformance::instance() const
{
    return m_item;
}

InstancePerformance::Facts InstancePerformance::factsFrom(const QList<::Runtime::LaunchRecord>& records)
{
    Facts facts;
    QList<::Runtime::LaunchRecord> complete;
    for (const ::Runtime::LaunchRecord& record : records) {
        if (record.complete && record.totalMillis > 0)
            complete.append(record);
    }
    facts.launchCount = static_cast<int>(complete.size());
    if (complete.isEmpty())
        return facts;
    const ::Runtime::LaunchRecord latest = complete.takeLast();
    facts.measuredAt = static_cast<double>(latest.when.toMSecsSinceEpoch());
    facts.startupSeconds = seconds(latest.totalMillis);
    // The runtime's own comparison: a median, and nothing at all with too little to go by.
    facts.usualStartupSeconds = seconds(::Runtime::LaunchStore::summarize(latest, complete).usualMillis);
    return facts;
}

void InstancePerformance::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    m_item = item;
    emit instanceChanged();
    if (m_item) {
        // A game that just closed may have left a new launch behind.
        connect(m_item, &InstanceItem::activityChanged, this, [this] {
            if (m_item && !m_item->running() && !m_item->launching())
                refresh();
        });
    }
    if (m_facts != Facts()) {
        m_facts = Facts();
        emit changed();
    }
    refresh();
}

void InstancePerformance::refresh()
{
    const int generation = ++m_generation;
    if (!m_item)
        return;
    const QString id = m_item->instanceId();
    const QString dir = RuntimeLaunch::dataDir(QStringLiteral("launches"));
    QPointer<InstancePerformance> self(this);
    (void)QtConcurrent::run([self, id, dir, generation] {
        const Facts facts = factsFrom(::Runtime::LaunchStore(dir).recent(id));
        QMetaObject::invokeMethod(
            qApp,
            [self, facts, generation] {
                if (!self || generation != self->m_generation || facts == self->m_facts)
                    return;
                self->m_facts = facts;
                emit self->changed();
            },
            Qt::QueuedConnection);
    });
}

}  // namespace Portal
