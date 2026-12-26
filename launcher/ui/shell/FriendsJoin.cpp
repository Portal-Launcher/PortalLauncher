// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsJoin.h"

#include <QJsonDocument>
#include <QTimer>

#include <memory>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "modplatform/modrinth/shared/ModrinthSharedJoinTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedSyncTask.h"
#include "tasks/Task.h"

namespace Portal {

PackJoin::PackJoin(PortalSocial::SocialApi* api, const QString& packId, const QString& name, const QString& linkId, QObject* parent)
    : QObject(parent), m_api(api), m_packId(packId), m_name(name), m_linkId(linkId)
{
}

void PackJoin::cancel()
{
    m_cancelled = true;
    if (m_task)
        m_task->abort();
}

void PackJoin::finish(bool ok, const QString& error, const QString& instanceId)
{
    if (m_done)
        return;
    m_done = true;
    emit finished(ok, error, instanceId);
}

void PackJoin::decline(const QString& error, const QString& instanceId)
{
    m_declined = true;
    finish(false, error, instanceId);
}

QString PackJoin::existingInstance() const
{
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); i++) {
        BaseInstance* instance = list->at(i);
        const auto attachment = ModrinthShared::Attachment::load(instance->instanceRoot());
        if (attachment && attachment->id == m_packId)
            return instance->id();
    }
    return {};
}

void PackJoin::start()
{
    emit progress(tr("Getting the pack"), 0.02);
    // A pending invite is accepted before the pack can be read; one that is gone already counts as accepted.
    const auto accepted = [this](const ModrinthShared::Response& res) {
        if (m_cancelled)
            return decline(tr("Cancelled."));
        if (!res.ok && res.status != 404)
            return finish(false, res.error.isEmpty() ? tr("Modrinth did not accept the invite.") : res.error);
        emit progress(tr("Getting the pack"), 0.06);
        m_api->latestVersion(this, m_packId, [this](const ModrinthShared::Response& version) {
            if (m_cancelled)
                return decline(tr("Cancelled."));
            if (!version.ok || !version.json.isObject())
                return finish(false, version.error.isEmpty() ? tr("The pack could not be read.") : version.error);
            if (const QString joined = existingInstance(); !joined.isEmpty())
                return decline(tr("You already joined this pack."), joined);
            createInstance(version.json.object());
        });
    };
    if (m_linkId.isEmpty())
        m_api->acceptPendingInvite(this, m_packId, accepted);
    else
        m_api->acceptInvite(this, m_packId, m_linkId, accepted);
}

void PackJoin::createInstance(const QJsonObject& version)
{
    emit progress(tr("Creating the instance"), 0.1);
    auto* creation = new ModrinthSharedJoinTask(m_packId, m_name, version);
    Task* staged = APPLICATION->instances()->wrapInstanceTask(creation);
    m_task = staged;
    connect(staged, &Task::status, this, [this](const QString& status) { emit progress(status, 0.1); });
    connect(staged, &Task::succeeded, this, [this] {
        m_task = nullptr;
        const QString id = existingInstance();
        if (id.isEmpty())
            return finish(false, tr("The instance was created but could not be found in your library."));
        download(id);
    });
    connect(staged, &Task::failed, this, [this](const QString& reason) {
        m_task = nullptr;
        finish(false, reason.isEmpty() ? tr("The instance could not be created.") : reason);
    });
    connect(staged, &Task::aborted, this, [this] {
        m_task = nullptr;
        decline(tr("Cancelled."));
    });
    connect(staged, &Task::finished, staged, &QObject::deleteLater);
    if (Activity* activity = Activity::current())
        activity->track(staged, QStringLiteral("share"), tr("Joining %1").arg(m_name));
    staged->start();
}

void PackJoin::download(const QString& instanceId)
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
    if (!instance)
        return finish(false, tr("The instance is gone."));
    // The invite was accepted before anybody could say what is in the pack. What nobody has checked, the owner's files
    // and settings, is asked about here like that of any other pack.
    ModrinthShared::PackAsker ask;
    if (m_trust) {
        ask = [this, trust = m_trust, name = m_name](const ModrinthShared::PackQuestion& question, std::function<void(bool)> answer) {
            emit progress(tr("Waiting for your answer"), 0.9);
            // Not from inside the task: the question waits in a loop of its own, and the task may end meanwhile.
            QTimer::singleShot(0, this, [trust, name, question, answer] { answer(trust(name, question)); });
        };
    }
    Task* sync = m_api->updateTask(instance, -1, std::move(ask));
    sync->setParent(this);
    m_task = sync;
    emit progress(tr("Getting the files"), 0.15);
    connect(sync, &Task::status, this, [this](const QString& status) {
        if (!status.isEmpty())
            emit progress(status, 0.15);
    });
    connect(sync, &Task::progress, this, [this](qint64 current, qint64 total) {
        if (total > 0)
            emit progress(tr("Downloading files"), 0.15 + 0.85 * static_cast<double>(current) / static_cast<double>(total));
    });
    connect(sync, &Task::succeeded, this, [this, instanceId] {
        m_task = nullptr;
        finish(true, QString(), instanceId);
    });
    connect(sync, &Task::failed, this, [this, instanceId, sync](const QString& reason) {
        m_task = nullptr;
        if (auto* live = qobject_cast<ModrinthSharedSyncTask*>(sync); live && live->declined())
            return finish(false, tr("The pack is in your library without its files. Press Play on it to be asked again, or delete it."), instanceId);
        // The instance is in the library; the first press of Play tries the download again.
        finish(false, tr("The pack is in your library, but its files did not finish downloading: %1").arg(reason), instanceId);
    });
    connect(sync, &Task::aborted, this, [this, instanceId] {
        m_task = nullptr;
        finish(false, tr("The download was cancelled. The pack is in your library."), instanceId);
    });
    connect(sync, &Task::finished, sync, &QObject::deleteLater);
    if (Activity* activity = Activity::current())
        activity->track(sync, QStringLiteral("share"), tr("Getting the files of %1").arg(m_name), instanceId);
    sync->start();
}

}  // namespace Portal
