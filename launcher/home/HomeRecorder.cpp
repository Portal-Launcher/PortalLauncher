// SPDX-License-Identifier: GPL-3.0-only
#include "HomeRecorder.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "settings/SettingsObject.h"

namespace Portal::Home {

QPointer<SessionRecorder> SessionRecorder::s_instance;

SessionRecorder* SessionRecorder::ensure(const QString& path)
{
    if (!s_instance)
        s_instance = new SessionRecorder(path, qApp);
    return s_instance;
}

SessionRecorder::SessionRecorder(const QString& path, QObject* parent) : QObject(parent), m_log(path)
{
    if (!m_log.load())
        qWarning() << "The play history could not be read and was set aside:" << m_log.setAsidePath();

    InstanceList* list = APPLICATION->instances();
    connect(list, &QAbstractItemModel::rowsInserted, this, &SessionRecorder::attach);
    connect(list, &QAbstractItemModel::modelReset, this, &SessionRecorder::attach);
    attach();
}

// Instances can be added, and rebuilt under the same id, at any time; connecting
// again to one that is already connected does nothing.
void SessionRecorder::attach()
{
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); i++) {
        connect(list->at(i), &BaseInstance::minecraftRunningChanged, this, &SessionRecorder::gameChanged, Qt::UniqueConnection);
    }
}

// A game that was already up before this existed is not counted: its start is not known.
void SessionRecorder::gameChanged(bool up)
{
    auto* instance = qobject_cast<BaseInstance*>(sender());
    if (!instance)
        return;
    const QString id = instance->id();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (up) {
        m_tracker.started(id, now);
        return;
    }
    const auto session = m_tracker.ended(id, now);
    // Someone who turned game time off asked not to be tracked.
    if (!session || !instance->settings()->get("RecordGameTime").toBool())
        return;
    if (!m_log.append(*session, now))
        qWarning() << "The play history could not be written to" << m_log.path();
    emit recorded();
}

}  // namespace Portal::Home
