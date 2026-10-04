// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceSharing.h"

#include <QtConcurrentRun>

#include "Application.h"
#include "BaseInstance.h"
#include "FriendsSharing.h"
#include "InstanceItem.h"
#include "ShellWindow.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"

namespace Portal {

InstanceSharing::InstanceSharing(QObject* parent) : QObject(parent) {}

QObject* InstanceSharing::instance() const
{
    return m_item;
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

QString InstanceSharing::describeChanges(const QVariantMap& changes)
{
    const qsizetype updated = changes.value(QStringLiteral("updated")).toList().size();
    const qsizetype added = changes.value(QStringLiteral("added")).toList().size();
    const qsizetype removed = changes.value(QStringLiteral("removed")).toList().size();
    QStringList parts;
    if (updated > 0)
        parts.append(updated == 1 ? tr("1 file updated") : tr("%1 files updated").arg(updated));
    if (added > 0)
        parts.append(added == 1 ? tr("1 added") : tr("%1 added").arg(added));
    if (removed > 0)
        parts.append(removed == 1 ? tr("1 removed") : tr("%1 removed").arg(removed));
    return parts.join(QLatin1String(", "));
}

QVariantList InstanceSharing::members() const
{
    QVariantList out;
    if (!m_pack || !m_pack->membersKnown())
        return out;
    for (const QVariant& value : m_pack->members()) {
        const QVariantMap member = value.toMap();
        out.append(QVariantMap{ { "name", member.value(QStringLiteral("name")) },
                                { "role", member.value(QStringLiteral("role")) },
                                { "avatar", member.value(QStringLiteral("avatar")) },
                                { "you", member.value(QStringLiteral("you")) },
                                // Not known; see memberVersionsKnown.
                                { "upToDate", true } });
    }
    return out;
}

bool InstanceSharing::membersKnown() const
{
    return m_pack && m_pack->membersKnown() && !m_pack->members().isEmpty();
}

double InstanceSharing::lastPushed() const
{
    return m_pack ? m_pack->lastPush() : 0;
}

int InstanceSharing::pendingChanges() const
{
    if (m_pack)
        return m_pack->role() == QLatin1String("owner") ? m_pack->changeCount() : 0;
    return m_pending ? 1 : 0;
}

QString InstanceSharing::pendingDetail() const
{
    if (pendingChanges() == 0)
        return {};
    const QString listed = m_pack && m_pack->changesKnown() ? describeChanges(m_pack->changes()) : QString();
    return listed.isEmpty() ? tr("Mods or settings changed since the last push") : listed;
}

bool InstanceSharing::updateAvailable() const
{
    return m_pack && m_pack->updateAvailable();
}

bool InstanceSharing::busy() const
{
    return m_pack && !m_pack->busy().isEmpty();
}

double InstanceSharing::progress() const
{
    return m_pack ? m_pack->progress() : 0;
}

QString InstanceSharing::ownerName() const
{
    if (m_role == QLatin1String("owner"))
        return ownName();
    return m_pack ? m_pack->ownerName() : QString();
}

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
    if (name.isEmpty())
        return {};
    if (m_pack) {
        for (const QVariant& value : m_pack->members()) {
            const QVariantMap member = value.toMap();
            if (member.value(QStringLiteral("name")).toString() == name && !member.value(QStringLiteral("avatar")).toString().isEmpty())
                return QUrl(member.value(QStringLiteral("avatar")).toString());
        }
    }
    return name == ownName() ? ownFace() : QUrl();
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
    // What the library already knows shows at once; the attachment is read behind it.
    m_role = m_item ? m_item->shareRole() : QString();
    m_version = -1;
    m_lastChange.clear();
    m_pending = false;
    findPack();
    emit changed();
    refresh();
}

// The pack as the Friends backend knows it. Only asked for an instance that is shared, so an
// instance that is not never wakes that backend up.
void InstanceSharing::findPack()
{
    SharedPack* pack = nullptr;
    if (m_item && !m_role.isEmpty()) {
        if (Sharing* sharing = Sharing::forWindow(Window::active())) {
            if (!m_listening) {
                m_listening = true;
                // Packs come and go as the attachments are read again.
                connect(sharing, &Sharing::changed, this, [this] {
                    findPack();
                    emit changed();
                });
            }
            pack = qobject_cast<SharedPack*>(sharing->packFor(m_item));
        }
    }
    if (pack == m_pack)
        return;
    if (m_pack)
        disconnect(m_pack, nullptr, this, nullptr);
    m_pack = pack;
    if (m_pack) {
        connect(m_pack, &SharedPack::changed, this, &InstanceSharing::changed);
        connect(m_pack, &SharedPack::busyChanged, this, &InstanceSharing::changed);
        connect(m_pack, &SharedPack::progressChanged, this, &InstanceSharing::changed);
    }
}

void InstanceSharing::refresh()
{
    if (!m_item || !m_item->instance()) {
        m_role.clear();
        m_version = -1;
        m_lastChange.clear();
        m_pending = false;
        findPack();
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
                if (role == self->m_role && version == self->m_version && log == self->m_lastChange && pending == self->m_pending)
                    return;
                self->m_role = role;
                self->m_version = version;
                self->m_lastChange = log;
                self->m_pending = pending;
                self->findPack();
                emit self->changed();
            },
            Qt::QueuedConnection);
    });
}

}  // namespace Portal
