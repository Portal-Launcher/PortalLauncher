// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceSharing.h"

#include <QtConcurrentRun>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceItem.h"
#include "ShellApp.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"

namespace Portal {

InstanceSharing::InstanceSharing(QObject* parent) : QObject(parent) {}

QObject* InstanceSharing::instance() const
{
    return m_item;
}

QString InstanceSharing::pendingDetail() const
{
    return m_pending ? tr("Mods or settings changed since the last push") : QString();
}

namespace {

MinecraftAccountPtr signedIn()
{
    AccountList* list = APPLICATION->accounts();
    MinecraftAccountPtr account = list->defaultAccount();
    if (!account && list->count() > 0)
        account = list->at(0);
    return account;
}

}  // namespace

QString InstanceSharing::ownName() const
{
    const MinecraftAccountPtr account = signedIn();
    return account ? account->profileName() : QString();
}

QUrl InstanceSharing::ownFace() const
{
    const MinecraftAccountPtr account = signedIn();
    // An account that has no skin yet has no face to show; the letter stays.
    if (!account || account->profileId().isEmpty() || account->getFace(8, 8).isNull())
        return {};
    return QUrl(QStringLiteral("image://face/") + account->profileId());
}

QUrl InstanceSharing::faceOf(const QString& name) const
{
    return !name.isEmpty() && name == ownName() ? ownFace() : QUrl();
}

void InstanceSharing::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    m_item = item;
    emit instanceChanged();
    if (m_item) {
        connect(m_item, &InstanceItem::changed, this, &InstanceSharing::refresh);
        connect(m_item, &InstanceItem::activityChanged, this, &InstanceSharing::refresh);
    }
    refresh();
}

void InstanceSharing::refresh()
{
    if (!m_item || !m_item->instance()) {
        m_role.clear();
        m_version = -1;
        m_lastChange.clear();
        m_pending = false;
        emit changed();
        return;
    }
    const QString root = m_item->instance()->instanceRoot();
    const QString gameRoot = m_item->instance()->gameRoot();
    const int generation = ++m_generation;
    QPointer<InstanceSharing> self(this);
    // The fingerprint walks the mods and configs, so it is read away from the GUI thread.
    (void)QtConcurrent::run([self, root, gameRoot, generation] {
        QString role;
        int version = -1;
        QStringList log;
        bool pending = false;
        if (const auto attachment = ModrinthShared::Attachment::load(root)) {
            role = attachment->role;
            version = attachment->appliedVersion;
            log = attachment->lastChangeLog;
            if (attachment->isOwner() && !attachment->quickFingerprint.isEmpty()) {
                const bool configs = !attachment->configSpec.isEmpty() && attachment->configSpec != QLatin1String("none");
                pending = ModrinthShared::quickContentFingerprint(gameRoot, configs) != attachment->quickFingerprint;
            }
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, role, version, log, pending, generation] {
                if (!self || generation != self->m_generation)
                    return;
                self->m_role = role;
                self->m_version = version;
                self->m_lastChange = log;
                self->m_pending = pending;
                emit self->changed();
            },
            Qt::QueuedConnection);
    });
}

void InstanceSharing::push()
{
    if (m_item && App::current())
        App::current()->openLegacy(QStringLiteral("share"), m_item->instanceId());
}

void InstanceSharing::pull()
{
    if (m_item && App::current())
        App::current()->openLegacy(QStringLiteral("updatePack"), m_item->instanceId());
}

}  // namespace Portal
