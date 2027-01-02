// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsSharing.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJSEngine>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtConcurrentRun>

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "FriendsBackend.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "PrivateServers.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellNull.h"
#include "ShellWindow.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/ServersDat.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "modplatform/modrinth/shared/ModrinthSharedPublishTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedSettle.h"
#include "modplatform/modrinth/shared/ModrinthSharedSyncTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#include "portalaccount/Service.h"
#include "portalaccount/Worlds.h"
#include "portalsocial/PackLive.h"
#include "portalsocial/SocialLink.h"
#include "portalaccount/PlayLedger.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#include "portalsocial/SocialApiRecorded.h"
#endif

namespace Portal {

using namespace PortalSocial;
using ModrinthShared::Attachment;
using Response = ModrinthShared::Response;

namespace {

double nowMs()
{
    return static_cast<double>(QDateTime::currentMSecsSinceEpoch());
}

// A scripted run leaves the owner's clipboard alone.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

bool sharesConfigs(const Attachment& attachment)
{
    return !attachment.configSpec.isEmpty() && attachment.configSpec != QLatin1String("none");
}

QVariantList toList(const QList<Change>& changes)
{
    QVariantList out;
    for (const Change& change : changes) {
        out.append(QVariantMap{ { QStringLiteral("name"), change.name },
                                { QStringLiteral("version"), change.version },
                                { QStringLiteral("source"), change.source },
                                { QStringLiteral("size"), change.size } });
    }
    return out;
}

QVariantMap toMap(const Changes& changes)
{
    QVariantList updated;
    for (const Replaced& one : changes.updated)
        updated.append(QVariantMap{ { QStringLiteral("name"), one.name }, { QStringLiteral("from"), one.from }, { QStringLiteral("to"), one.to } });
    return QVariantMap{ { QStringLiteral("added"), toList(changes.added) },
                        { QStringLiteral("updated"), updated },
                        { QStringLiteral("removed"), toList(changes.removed) } };
}

QVariantMap noChanges()
{
    return toMap(Changes());
}

// Minecraft and the mod loader, when the owner's version runs on others than this copy does.
QVariantList baseChanges(BaseInstance* instance, const RemoteVersion& remote)
{
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    PackProfile* profile = minecraft ? minecraft->loadedPackProfile() : nullptr;
    if (!profile)
        return {};
    static const QList<std::array<QString, 3>> loaders{ { QStringLiteral("fabric"), QStringLiteral("net.fabricmc.fabric-loader"), QStringLiteral("Fabric") },
                                                        { QStringLiteral("quilt"), QStringLiteral("org.quiltmc.quilt-loader"), QStringLiteral("Quilt") },
                                                        { QStringLiteral("forge"), QStringLiteral("net.minecraftforge"), QStringLiteral("Forge") },
                                                        { QStringLiteral("neoforge"), QStringLiteral("net.neoforged"), QStringLiteral("NeoForge") } };
    QVariantList out;
    const auto row = [&out](const QString& name, const QString& from, const QString& to) {
        out.append(QVariantMap{ { QStringLiteral("name"), name }, { QStringLiteral("from"), from }, { QStringLiteral("to"), to } });
    };
    const QString game = profile->getComponentVersion(QStringLiteral("net.minecraft"));
    if (!remote.gameVersion.isEmpty() && remote.gameVersion != game)
        row(QStringLiteral("Minecraft"), game, remote.gameVersion);

    QString had, hadVersion, gets;
    for (const auto& [key, uid, name] : loaders) {
        if (had.isEmpty() && profile->getComponent(uid)) {
            had = name;
            hadVersion = profile->getComponentVersion(uid);
        }
        if (key == remote.loader)
            gets = name;
    }
    if (!gets.isEmpty() && !remote.loaderVersion.isEmpty()) {
        if (gets == had && hadVersion != remote.loaderVersion)
            row(gets, hadVersion, remote.loaderVersion);
        else if (gets != had)
            row(Sharing::tr("Mod loader"), had.isEmpty() ? Sharing::tr("none") : had + QLatin1Char(' ') + hadVersion, gets + QLatin1Char(' ') + remote.loaderVersion);
    } else if (remote.loader == QLatin1String("vanilla") && !had.isEmpty()) {
        row(Sharing::tr("Mod loader"), had + QLatin1Char(' ') + hadVersion, Sharing::tr("none"));
    }
    return out;
}

QString baseName(const QString& rel)
{
    const qsizetype slash = rel.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? rel : rel.mid(slash + 1);
}

}  // namespace

// ---------------------------------------------------------------------------
// One pack

SharedPack::SharedPack(const QString& packId, const QString& instanceId, QObject* parent)
    : QObject(parent), m_packId(packId), m_instanceId(instanceId), m_changes(noChanges())
{
}

QString SharedPack::link() const
{
    if (!m_attachment.isOwner())
        return {};
    // The service hands out modrinth.com/share links. Portal passes on the same invite at its own address, which opens
    // Portal for a friend who has it and offers the download to one who has not. Anything unexpected goes out as it came.
    const QString id = ModrinthShared::parseInviteRef(m_attachment.lastInviteLink);
    return id.isEmpty() ? m_attachment.lastInviteLink : PortalSocial::joinLink(id);
}

QString SharedPack::lastChangelog() const
{
    // The service carries no note with a push. What a member has is the launcher's own list of
    // what the last update changed on this PC.
    return m_attachment.isMember() ? m_attachment.lastChangeLog.join(QLatin1Char('\n')) : QString();
}

QVariantList SharedPack::held() const
{
    QVariantList out;
    if (!m_attachment.isOwner())
        return out;
    for (const auto& file : m_notes.held)
        out.append(QVariantMap{ { QStringLiteral("path"), file.path }, { QStringLiteral("why"), file.why } });
    return out;
}

int SharedPack::changeCount() const
{
    const int listed = static_cast<int>(m_changes.value(QStringLiteral("added")).toList().size() + m_changes.value(QStringLiteral("updated")).toList().size() +
                                        m_changes.value(QStringLiteral("removed")).toList().size());
    // Something changed that the list does not show (a config file, or there is no list): still one thing to push.
    return listed > 0 ? listed : m_unpushed ? 1 : 0;
}

QVariant SharedPack::update() const
{
    return m_update.isEmpty() ? jsNull() : QVariant(m_update);
}

QVariantMap SharedPack::health() const
{
    int others = 0;
    for (const QVariant& member : m_members)
        others += member.toMap().value(QStringLiteral("role")).toString() != QLatin1String("owner") ? 1 : 0;
    // Nobody reports back which version they run or whether it crashed, so only the head count is real.
    return QVariantMap{ { QStringLiteral("total"), others },
                        { QStringLiteral("behind"), 0 },
                        { QStringLiteral("crashed"), 0 },
                        { QStringLiteral("silent"), others },
                        { QStringLiteral("latest"), version() } };
}

// ---------------------------------------------------------------------------
// The upload

ShareJob::ShareJob(QObject* parent)
    : QObject(parent)
    , m_files(new ShareRows({ QStringLiteral("name"), QStringLiteral("size"), QStringLiteral("sent"), QStringLiteral("status") }, this))
{
}

double ShareJob::progress() const
{
    if (m_phase == QLatin1String("done") || m_phase == QLatin1String("linking"))
        return 1;
    if (m_fileCount <= 0)
        return 0;
    return std::min(1.0, static_cast<double>(m_doneCount) / m_fileCount);
}

void ShareJob::setPhase(const QString& phase)
{
    if (phase == m_phase)
        return;
    m_phase = phase;
    emit phaseChanged();
    emit changed();
}

// ---------------------------------------------------------------------------
// Sharing

Sharing::Sharing(Friends* friends, Library* library, App* app, QObject* parent)
    : QObject(parent), m_friends(friends), m_library(library), m_app(app), m_job(new ShareJob(this))
{
    m_friends->setPackSource([this] { return packRefs(); }, [this] { return joinedIds(); });
    m_friends->setServerSource([this](const QString& instanceId) { return serverOf(instanceId); });
    m_friends->setTrustAsker([library = QPointer<Library>(library)](const QString& pack, const ModrinthShared::PackQuestion& question) { return library && library->askAboutPack(pack, question); });

    if (m_app) {
        connect(m_app, &App::toastActionTriggered, this, [this](const QString& key) {
            static const QString letGo = QStringLiteral("sharing.letGo:");
            if (!key.startsWith(letGo))
                return;
            for (SharedPack* pack : std::as_const(m_packs)) {
                if (pack->m_instanceId == key.mid(letGo.size()) && pack->m_attachment.isOwner() && pack->m_busy.isEmpty()) {
                    detach(pack);
                    return;
                }
            }
        });
    }

    // Instances come and go, and so do their attachments (a join, the older dialogs); one pass a moment later covers a burst.
    m_reloadTimer.setSingleShot(true);
    m_reloadTimer.setInterval(400);
    connect(&m_reloadTimer, &QTimer::timeout, this, [this] { reload(false); });
    connect(m_library, &Library::changed, this, [this] { m_reloadTimer.start(); });

    // A member only learns about an update by asking.
    m_pollTimer.setInterval(5 * 60 * 1000);
    connect(&m_pollTimer, &QTimer::timeout, this, [this] { refresh(); });

    connect(m_friends, &Friends::packSessionChanged, this, [this] {
        // Another account, or none, sees other packs and may not be allowed to read these.
        qDeleteAll(m_manifests);
        m_manifests.clear();
        for (SharedPack* pack : std::as_const(m_packs)) {
            pack->m_membersKnown = false;
            pack->m_remoteAsked = -1;
        }
        if (m_friends->packsSignedIn())
            m_pollTimer.start();
        else
            m_pollTimer.stop();
        reload(true);
    });
    connect(m_friends, &Friends::packInstalled, this, [this] { reload(true); });
    connect(PortalAccount::Service::get(), &PortalAccount::Service::heard, this, &Sharing::inviteHeard);

    if (m_friends->packsSignedIn())
        m_pollTimer.start();
    reload(true);
}

Sharing::~Sharing()
{
    if (m_job->m_task)
        m_job->m_task->abort();
}

Sharing* Sharing::forWindow(Window* window)
{
    if (!window)
        return nullptr;
    if (auto* existing = window->findChild<Sharing*>(QString(), Qt::FindDirectChildrenOnly))
        return existing;
    Friends* friends = Friends::forWindow(window);
    return friends ? new Sharing(friends, window->library(), window->app(), window) : nullptr;
}

SocialApi* Sharing::api() const
{
    return m_friends->packApi();
}

void Sharing::toast(const QString& kind, const QString& title, const QString& detail)
{
    if (m_app)
        m_app->toast(kind, title, detail);
}

QVariantMap Sharing::capabilities() const
{
    return QVariantMap{ // Which version a member is on, when they last played.
                        { QStringLiteral("memberVersions"), false },
                        { QStringLiteral("crashReports"), false },
                        // The service lists who has access, not who has yet to answer.
                        { QStringLiteral("pendingInvites"), false },
                        // A note that travels with an update.
                        { QStringLiteral("changelog"), false },
                        { QStringLiteral("linkUses"), false },
                        // The push counts files, not bytes.
                        { QStringLiteral("uploadBytes"), false },
                        { QStringLiteral("shrinkEstimate"), false } };
}

QVariantList Sharing::packs() const
{
    QVariantList out;
    for (SharedPack* pack : m_packs)
        out.append(QVariant::fromValue(static_cast<QObject*>(pack)));
    return out;
}

int Sharing::updateCount() const
{
    return static_cast<int>(std::count_if(m_packs.begin(), m_packs.end(), [](const SharedPack* p) { return p->m_attachment.isMember() && p->updateAvailable(); }));
}

int Sharing::unpushedCount() const
{
    return static_cast<int>(std::count_if(m_packs.begin(), m_packs.end(), [](const SharedPack* p) { return p->m_attachment.isOwner() && p->changeCount() > 0; }));
}

SharedPack* Sharing::cast(QObject* pack) const
{
    auto* one = qobject_cast<SharedPack*>(pack);
    return one && m_packs.contains(one) ? one : nullptr;
}

InstanceItem* Sharing::itemOf(const QString& instanceId) const
{
    return qobject_cast<InstanceItem*>(m_library->byId(instanceId));
}

QObject* Sharing::packFor(QObject* instance) const
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (!item)
        return nullptr;
    for (SharedPack* pack : m_packs) {
        if (pack->m_instanceId == item->instanceId())
            return pack;
    }
    return nullptr;
}

QObject* Sharing::byId(const QString& packId) const
{
    for (SharedPack* pack : m_packs) {
        if (pack->m_packId == packId)
            return pack;
    }
    return nullptr;
}

QObject* Sharing::manifest(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (!item)
        return nullptr;
    ShareManifest*& manifest = m_manifests[item->instanceId()];
    if (!manifest) {
        manifest = new ShareManifest(api(), item, this);
        QJSEngine::setObjectOwnership(manifest, QJSEngine::CppOwnership);
    } else {
        // The instance may have changed since the last look.
        manifest->reload();
    }
    return manifest;
}

QObject* Sharing::choices(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (!item)
        return nullptr;
    ShareManifest*& manifest = m_manifests[item->instanceId()];
    if (!manifest) {
        manifest = new ShareManifest(api(), item, this);
        QJSEngine::setObjectOwnership(manifest, QJSEngine::CppOwnership);
    }
    manifest->startOver();
    return manifest;
}

QSet<QString> Sharing::joinedIds() const
{
    QSet<QString> ids;
    for (const SharedPack* pack : m_packs)
        ids.insert(pack->m_packId);
    return ids;
}

QList<PackRef> Sharing::packRefs() const
{
    QList<PackRef> out;
    for (const SharedPack* pack : m_packs) {
        PackRef ref;
        ref.packId = pack->m_packId;
        ref.instanceId = pack->m_instanceId;
        ref.name = pack->m_name;
        ref.memberIds = QSet<QString>(pack->m_memberIds.begin(), pack->m_memberIds.end());
        ref.membersKnown = pack->m_membersKnown;
        if (!pack->m_attachment.sharedServers.isEmpty())
            ref.server = pack->m_attachment.sharedServers.first().address;
        out.append(ref);
        // A friend's copy carries the name the pack has on Modrinth, which a copy here may not
        // (an instance made from an invite gets its Minecraft version added to its name).
        if (!pack->m_remoteName.isEmpty() && pack->m_remoteName.compare(pack->m_name, Qt::CaseInsensitive) != 0) {
            ref.name = pack->m_remoteName;
            out.append(ref);
        }
    }
    return out;
}

QString Sharing::serverOf(const QString& instanceId) const
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
    if (!instance)
        return {};
    // Read fresh: the first download is what brings the owner's server list.
    const auto attachment = Attachment::load(instance->instanceRoot());
    return attachment && !attachment->sharedServers.isEmpty() ? attachment->sharedServers.first().address : QString();
}

void Sharing::nudge(const QString& instanceId)
{
    // The library reads the share state through a cache that trusts itself for a few seconds.
    const auto poke = [this, instanceId] {
        if (InstanceItem* item = itemOf(instanceId))
            emit item->changed();
    };
    poke();
    QTimer::singleShot(5200, this, poke);
}

// ---------------------------------------------------------------------------
// What is on this PC

void Sharing::refresh()
{
    for (SharedPack* pack : std::as_const(m_packs)) {
        pack->m_remoteAsked = -1;
        pack->m_scannedFingerprint.clear();
    }
    reload(true);
}

void Sharing::reload(bool askModrinth)
{
    QList<Local> locals;
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); i++) {
        BaseInstance* instance = list->at(i);
        Local local;
        local.instanceId = instance->id();
        local.name = instance->name();
        local.root = instance->instanceRoot();
        local.gameRoot = instance->gameRoot();
        locals.append(local);
    }
    const int generation = ++m_generation;
    QPointer<Sharing> self(this);
    // An attachment lists every file of its pack, and the fingerprint walks the mods folder.
    (void)QtConcurrent::run([self, locals, generation, askModrinth] {
        QList<Local> shared;
        QVariantList damaged;
        for (Local local : locals) {
            if (!QFile::exists(Attachment::filePath(local.root)))
                continue;
            const auto attachment = Attachment::load(local.root);
            if (!attachment || attachment->id.isEmpty()) {
                damaged.append(QVariantMap{ { QStringLiteral("instanceId"), local.instanceId }, { QStringLiteral("name"), local.name } });
                continue;
            }
            // An owner's attachment without a version is a first upload that did not finish; the job has it.
            if (attachment->isOwner() && attachment->appliedVersion < 0)
                continue;
            local.attachment = *attachment;
            local.notes = ShareNotes::load(local.root);
            if (attachment->isOwner())
                local.fingerprint = ModrinthShared::quickContentFingerprint(local.gameRoot, sharesConfigs(*attachment));
            shared.append(local);
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, shared, damaged, generation, askModrinth] {
                if (self && generation == self->m_generation)
                    self->apply(shared, damaged, askModrinth);
            },
            Qt::QueuedConnection);
    });
}

void Sharing::apply(const QList<Local>& locals, const QVariantList& damaged, bool askModrinth)
{
    m_damaged = damaged;
    QList<SharedPack*> next;
    QList<SharedPack*> fresh;
    for (const Local& local : locals) {
        SharedPack* pack = nullptr;
        for (SharedPack* old : std::as_const(m_packs)) {
            if (old->m_instanceId == local.instanceId && old->m_packId == local.attachment.id)
                pack = old;
        }
        if (!pack) {
            pack = new SharedPack(local.attachment.id, local.instanceId, this);
            QJSEngine::setObjectOwnership(pack, QJSEngine::CppOwnership);
            fresh.append(pack);
        }
        const bool versionMoved = pack->m_attachment.appliedVersion != local.attachment.appliedVersion || liveMark(pack->m_attachment.live) != liveMark(local.attachment.live);
        pack->m_name = local.name;
        pack->m_root = local.root;
        pack->m_gameRoot = local.gameRoot;
        pack->m_attachment = local.attachment;
        pack->m_notes = local.notes;
        pack->m_fingerprint = local.fingerprint;
        if (local.attachment.isOwner()) {
            pack->m_ownerId = m_friends->packsId();
            pack->m_ownerName = m_friends->packsMe().value(QStringLiteral("name")).toString();
            pack->m_ownerAvatar = QUrl(m_friends->packsMe().value(QStringLiteral("avatar")).toString());
            pack->m_unpushed = hasUnpushedChanges(local.attachment.quickFingerprint, local.fingerprint);
            if (!pack->m_unpushed) {
                pack->m_changes = noChanges();
                pack->m_changesKnown = false;
            }
        } else {
            if (versionMoved) {
                pack->m_update.clear();
                pack->m_remoteAsked = -1;
            }
            describeOptional(pack);
        }
        next.append(pack);
    }
    // Sorted the way the page lists them: what you own first, then by name.
    std::stable_sort(next.begin(), next.end(), [](const SharedPack* a, const SharedPack* b) {
        if (a->m_attachment.isOwner() != b->m_attachment.isOwner())
            return a->m_attachment.isOwner();
        return a->m_name.compare(b->m_name, Qt::CaseInsensitive) < 0;
    });
    QList<SharedPack*> gone;
    for (SharedPack* old : std::as_const(m_packs)) {
        if (!next.contains(old))
            gone.append(old);
    }
    m_packs = next;
    m_loadedOnce = true;
    emit changed();
    for (SharedPack* pack : std::as_const(m_packs))
        emit pack->changed();
    for (SharedPack* pack : std::as_const(gone)) {
        if (pack->m_task)
            pack->m_task->abort();
        pack->deleteLater();
    }
    m_friends->packsChanged();

    for (SharedPack* pack : std::as_const(m_packs)) {
        if (askModrinth || fresh.contains(pack))
            askAbout(pack);
        else if (pack->m_attachment.isOwner() && m_friends->packsSignedIn())
            scanChanges(pack);
    }
}

// ---------------------------------------------------------------------------
// What Modrinth knows

void Sharing::askAbout(SharedPack* pack)
{
    // Signed out, the page shows no packs, and nothing is asked on nobody's behalf.
    if (!m_friends->packsSignedIn())
        return;
    if (pack->m_attachment.isOwner())
        scanChanges(pack);
    askMembers(pack);
    if (pack->m_attachment.isMember())
        askVersion(pack);
    QPointer<SharedPack> guard(pack);
    api()->instanceInfo(this, pack->m_packId, [this, guard](const Response& res) {
        if (!guard || !m_packs.contains(guard) || !res.ok)
            return;
        const QString name = res.json.object().value(QStringLiteral("name")).toString().trimmed();
        if (name == guard->m_remoteName)
            return;
        guard->m_remoteName = name;
        m_friends->packsChanged();
    });
}

void Sharing::askMembers(SharedPack* pack)
{
    QPointer<SharedPack> guard(pack);
    api()->members(this, pack->m_packId, [this, guard](const Response& res) {
        // A list that could not be read leaves the last one standing.
        if (!guard || !m_packs.contains(guard) || !res.ok)
            return;
        const QStringList ids = parseMemberIds(res.json);
        const QString ownerId = parseOwnerId(res.json);
        m_friends->lookupPackUsers(ids, [this, guard, ids, ownerId] {
            if (guard && m_packs.contains(guard))
                applyMembers(guard, ids, ownerId);
        });
    });
}

void Sharing::applyMembers(SharedPack* pack, const QStringList& ids, const QString& ownerId)
{
    const QString me = m_friends->packsId();
    const QString owner = pack->m_attachment.isOwner() ? me : ownerId;
    const QSet<QString> before(pack->m_memberIds.begin(), pack->m_memberIds.end());
    const bool knewBefore = pack->m_membersKnown;

    QList<QVariantMap> members;
    QMap<QString, QString> joined;
    for (const QString& id : ids) {
        const UserInfo info = m_friends->user(id);
        const QString name = info.username.isEmpty() ? id : info.username;
        members.append(QVariantMap{ { QStringLiteral("userId"), id },
                                    { QStringLiteral("name"), name },
                                    { QStringLiteral("avatar"), info.avatar },
                                    { QStringLiteral("role"), id == owner ? QStringLiteral("owner") : QStringLiteral("member") },
                                    { QStringLiteral("you"), id == me },
                                    { QStringLiteral("via"), QString() },
                                    { QStringLiteral("version"), 0 },
                                    { QStringLiteral("lastPlayed"), 0.0 },
                                    { QStringLiteral("shares"), false },
                                    { QStringLiteral("crash"), jsNull() } });
        if (knewBefore && !before.contains(id) && id != me)
            joined.insert(id, name);
    }
    // Someone invited from here who is in the list now is no longer waiting.
    const QHash<QString, QString> friends = settleInvites(pack->m_pending, joined, nowMs());
    pack->m_friendOf.insert(friends);
    pack->m_pending.removeIf([&](const QVariant& one) { return ids.contains(one.toMap().value(QStringLiteral("userId")).toString()); });
    for (QVariantMap& member : members)
        member.insert(QStringLiteral("friendId"), pack->m_friendOf.value(member.value(QStringLiteral("userId")).toString()));
    // The owner, then you, then everyone by name.
    std::stable_sort(members.begin(), members.end(), [](const QVariantMap& a, const QVariantMap& b) {
        const auto rank = [](const QVariantMap& m) { return m.value(QStringLiteral("role")).toString() == QLatin1String("owner") ? 0 : m.value(QStringLiteral("you")).toBool() ? 1 : 2; };
        if (rank(a) != rank(b))
            return rank(a) < rank(b);
        return a.value(QStringLiteral("name")).toString().compare(b.value(QStringLiteral("name")).toString(), Qt::CaseInsensitive) < 0;
    });
    pack->m_members.clear();
    for (const QVariantMap& member : std::as_const(members))
        pack->m_members.append(member);
    pack->m_memberIds = ids;
    pack->m_membersKnown = true;
    if (!pack->m_attachment.isOwner()) {
        const UserInfo info = m_friends->user(owner);
        pack->m_ownerId = owner;
        pack->m_ownerName = info.username;
        pack->m_ownerAvatar = QUrl(info.avatar);
    }
    emit pack->changed();
    emit changed();
    m_friends->packsChanged();
    if (pack->m_attachment.isOwner()) {
        for (const QString& name : std::as_const(joined))
            emit memberJoined(pack, name);
    }
}

void Sharing::askVersion(SharedPack* pack)
{
    QPointer<SharedPack> guard(pack);
    api()->latestVersion(this, pack->m_packId, [this, guard](const Response& res) {
        if (!guard || !m_packs.contains(guard))
            return;
        const bool ended = res.status == 403 || res.status == 404 || res.status == 410;
        if (!res.ok || !guard->m_attachment.isMember())
            return tellVersion(guard, ended, res.ok ? parseRemoteVersion(res.json) : std::nullopt);
        // With what friends changed since, which is in no version of the owner's yet.
        withLive(this, guard->m_attachment, res.json.object(), [this, guard](const QJsonObject& version, const QString&) {
            if (guard && m_packs.contains(guard))
                tellVersion(guard, false, parseRemoteVersion(QJsonDocument(version)));
        }, [this](QObject* ctx, const QString& share, int number, ModrinthShared::Callback then) { api()->packVersion(ctx, share, number, std::move(then)); });
    });
}

void Sharing::tellVersion(SharedPack* pack, bool ended, const std::optional<RemoteVersion>& remote)
{
    const bool unchecked = !ended && !remote;
    const bool other = pack->m_ended != ended || pack->m_unchecked != unchecked;
    pack->m_ended = ended;
    pack->m_unchecked = unchecked;
    if (remote)
        pack->m_attachment.ended = false;
    if (ended)
        pack->m_update.clear();
    if (other)
        emit pack->changed();
    if (!remote) {
        emit changed();
        return;
    }
    const UpdateState state = updateState(pack->m_attachment.appliedVersion, remote, liveMark(pack->m_attachment.live));
    const bool uploading = state == UpdateState::Uploading;
    if (remote && (state == UpdateState::Available || state == UpdateState::NotInstalled)) {
        if (pack->m_remoteAsked != remote->version || pack->m_liveAsked != remote->live || pack->m_update.isEmpty())
            describeUpdate(pack, *remote);
        pack->m_ownerUploading = false;
        return;
    }
    const bool had = !pack->m_update.isEmpty();
    pack->m_update.clear();
    pack->m_remoteAsked = -1;
    if (had || uploading != pack->m_ownerUploading) {
        pack->m_ownerUploading = uploading;
        emit pack->changed();
        emit changed();
    }
}

void Sharing::describeUpdate(SharedPack* pack, const RemoteVersion& remote)
{
    pack->m_remoteAsked = remote.version;
    pack->m_liveAsked = remote.live;
    QPointer<SharedPack> guard(pack);
    // The files the owner uploaded come with a new address in every version. Which of them are really new is in
    // the file next to them, when the owner's Portal is one that writes it.
    QString meta;
    bool uploads = false;
    for (const ExternalFile& file : remote.externalFiles) {
        if (file.name == QLatin1String(ModrinthShared::SHARE_META_FILE_NAME))
            meta = file.url;
        else if (file.type != QLatin1String("configs"))
            uploads = true;
    }
    if (uploads && !meta.isEmpty() && ModrinthShared::isTrustedDownloadUrl(QUrl(meta))) {
        api()->shareMeta(this, meta, [this, guard, remote](const Response& res) {
            if (guard)
                describeUpdate(guard, remote, res.ok ? ModrinthShared::uploadHashes(res.body) : QHash<QString, QString>());
        });
        return;
    }
    describeUpdate(pack, remote, {});
}

void Sharing::describeUpdate(SharedPack* pack, const RemoteVersion& remote, const QHash<QString, QString>& hashes)
{
    QPointer<SharedPack> guard(pack);
    const QStringList ids = versionIdsToResolve(pack->m_attachment.managedFiles, remote);
    resolveVersions(api(), this, ids, [this, guard, remote, hashes](const Classification& known) {
        if (!guard || !m_packs.contains(guard) || guard->m_remoteAsked != remote.version || guard->m_liveAsked != remote.live)
            return;
        const Changes changes = diffAgainstRemote(guard->m_attachment.managedFiles, remote, known.facts, known.titles);

        // Files the owner uploaded that this PC does not have yet, or has other bytes of: the part Modrinth
        // cannot vouch for.
        const auto have = [&](const ExternalFile& file) {
            const auto& here = guard->m_attachment.managedFiles;
            const QString said = hashes.value(file.type + QLatin1Char('/') + file.name);
            return std::any_of(here.cbegin(), here.cend(), [&](const auto& one) {
                return versionIdOfSource(one.source).isEmpty() && baseName(one.rel).compare(file.name, Qt::CaseInsensitive) == 0 &&
                       (said.isEmpty() ? ModrinthShared::sameUpload(one, static_cast<qint64>(file.size), ModrinthShared::uploadLink(file.url)) : one.sha1 == said);
            });
        };
        QVariantList external;
        for (const ExternalFile& file : remote.externalFiles) {
            if (file.type == QLatin1String("configs") || file.name == QLatin1String(ModrinthShared::SHARE_META_FILE_NAME) || have(file))
                continue;
            const QString kind = file.type == QLatin1String("mod")            ? tr("Mod")
                                 : file.type == QLatin1String("resourcepack") ? tr("Resource pack")
                                 : file.type == QLatin1String("shader")       ? tr("Shader pack")
                                 : file.type == QLatin1String("datapack")     ? tr("Data pack")
                                                                              : tr("File");
            external.append(QVariantMap{ { QStringLiteral("name"), file.name },
                                         { QStringLiteral("rel"), ModrinthShared::folderForType(file.type) + QLatin1Char('/') + file.name },
                                         { QStringLiteral("size"), std::max(0.0, file.size) }, { QStringLiteral("kind"), kind } });
        }

        QVariantMap update = toMap(changes);
        // The biggest changes first: the game the pack runs on.
        if (guard->m_attachment.appliedVersion >= 0) {
            const QVariantList base = baseChanges(APPLICATION->instances()->getInstanceById(guard->m_instanceId), remote);
            update.insert(QStringLiteral("updated"), base + update.value(QStringLiteral("updated")).toList());
        }
        update.insert(QStringLiteral("version"), remote.version);
        // Changes of friends in it that the owner has made no version of yet.
        update.insert(QStringLiteral("live"), remote.live);
        update.insert(QStringLiteral("liveBy"), remote.liveBy);
        // The owner's version is here already; only what friends changed since is new.
        update.insert(QStringLiteral("onlyLive"), guard->m_attachment.appliedVersion == remote.version);
        update.insert(QStringLiteral("pushedAt"), remote.pushedAt);
        update.insert(QStringLiteral("changelog"), QString());
        update.insert(QStringLiteral("externalFiles"), external);
        update.insert(QStringLiteral("settings"), std::any_of(remote.externalFiles.cbegin(), remote.externalFiles.cend(), [](const ExternalFile& file) { return file.type == QLatin1String("configs"); }));
        // The first download of a pack is an install, not a list of changes.
        update.insert(QStringLiteral("firstInstall"), guard->m_attachment.appliedVersion < 0);
        guard->m_update = update;
        emit guard->changed();
        emit changed();
    });
}

void Sharing::describeOptional(SharedPack* pack)
{
    const Attachment& attachment = pack->m_attachment;
    QVariantList mods;
    QSet<QString> seen;
    for (const auto& file : attachment.managedFiles) {
        if (file.optionalKey.isEmpty() || seen.contains(file.optionalKey))
            continue;
        seen.insert(file.optionalKey);
        // The file's own name stands for it; the launcher keeps no title next to a managed file.
        QString name = baseName(file.rel);
        if (name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive))
            name.chop(4);
        mods.append(QVariantMap{ { QStringLiteral("modId"), file.optionalKey },
                                 { QStringLiteral("name"), name },
                                 { QStringLiteral("detail"), QString() },
                                 { QStringLiteral("enabled"), !QFile::exists(pack->m_gameRoot + QLatin1Char('/') + file.rel + QStringLiteral(".disabled")) },
                                 { QStringLiteral("fresh"), false } });
    }
    pack->m_optionalMods = mods;
}

// ---------------------------------------------------------------------------
// Owner: what changed since the last push

void Sharing::scanChanges(SharedPack* pack)
{
    if (!pack->m_unpushed || pack->m_scannedFingerprint == pack->m_fingerprint)
        return;
    pack->m_scannedFingerprint = pack->m_fingerprint;
    const QString fingerprint = pack->m_fingerprint;
    const QString gameRoot = pack->m_gameRoot;
    QPointer<SharedPack> guard(pack);
    QPointer<Sharing> self(this);
    (void)QtConcurrent::run([self, guard, gameRoot, fingerprint] {
        const ScanResult scan = scanGameRoot(gameRoot);
        QMetaObject::invokeMethod(
            qApp,
            [self, guard, scan, fingerprint] {
                if (!self || !guard || !self->m_packs.contains(guard))
                    return;
                classifyScan(self->api(), self, scan, [self, guard, scan, fingerprint](bool ok, const Classification& known) {
                    if (!self || !guard || !self->m_packs.contains(guard) || guard->m_fingerprint != fingerprint)
                        return;
                    if (!ok) {
                        // Asked again the next time round.
                        guard->m_scannedFingerprint.clear();
                        return;
                    }
                    QList<ManifestRow> rows = buildManifestRows(scan, known);
                    markLeftOut(rows, guard->m_attachment.leftOut);
                    guard->m_current = snapshotOf(rows);
                    guard->m_currentKnown = true;
                    const bool comparable = guard->m_notes.snapshotVersion == guard->m_attachment.appliedVersion && guard->m_notes.snapshotVersion >= 0;
                    guard->m_changesKnown = comparable;
                    guard->m_changes = comparable ? toMap(diffSnapshots(guard->m_notes.snapshot, guard->m_current)) : noChanges();
                    emit guard->changed();
                    emit self->changed();
                });
            },
            Qt::QueuedConnection);
    });
}

// ---------------------------------------------------------------------------
// Sharing for the first time

void Sharing::start(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (!item || !item->instance() || m_job->active() || !m_friends->packsSignedIn())
        return;
    auto* manifest = m_manifests.value(item->instanceId());
    if (!manifest || manifest->loading() || !manifest->error().isEmpty())
        return;

    QList<QVariantMap> files;
    double total = 0;
    for (const QVariant& value : manifest->uploads()) {
        QVariantMap file = value.toMap();
        total += file.value(QStringLiteral("size")).toDouble();
        file.insert(QStringLiteral("sent"), 0.0);
        file.insert(QStringLiteral("status"), QStringLiteral("waiting"));
        files.append(file);
    }
    m_job->m_files->reset(files);
    m_job->m_instanceId = item->instanceId();
    m_job->m_fileCount = static_cast<int>(files.size());
    m_job->m_total = total;
    m_job->m_skippedDisabled = manifest->disabledCount();
    runJob();
}

void Sharing::runJob()
{
    ShareJob* job = m_job;
    InstanceItem* item = itemOf(job->m_instanceId);
    auto* manifest = m_manifests.value(job->m_instanceId);
    if (!item || !item->instance() || !manifest)
        return;

    job->m_doneCount = 0;
    job->m_announced = 0;
    job->m_error.clear();
    job->m_stage.clear();
    for (int i = 0; i < job->m_files->count(); i++)
        job->m_files->set(i, QStringLiteral("status"), QStringLiteral("waiting"));
    job->setPhase(QStringLiteral("packing"));
    emit job->changed();

    Task* task = api()->pushTask(item->instance(), manifest->pushOptions());
    task->setParent(this);
    job->m_task = task;
    const QString instanceId = job->m_instanceId;

    connect(task, &Task::status, this, [job](const QString& status) {
        job->m_stage = status;
        emit job->changed();
    });
    connect(task, &Task::progress, this, [job](qint64 current, qint64 total) {
        // The push counts to six while it gets ready, then starts again at nought with the number
        // of files it was asked to upload, and counts those.
        if (job->m_announced == 0) {
            if (current != 0)
                return;
            job->m_announced = static_cast<int>(total);
            // With nothing to upload it still announces one; the review's own count is the truth then.
            if (job->m_fileCount > 0)
                job->m_fileCount = std::max(job->m_fileCount, job->m_announced);
            job->setPhase(QStringLiteral("uploading"));
            emit job->changed();
            return;
        }
        if (total != job->m_announced)
            return;
        job->m_doneCount = std::min(static_cast<int>(current), job->m_fileCount);
        emit job->fileIndexChanged();
        emit job->changed();
    });
    connect(task, &Task::succeeded, this, [this, job, instanceId, push = QPointer<Task>(task), name = item->name()] {
        tellHeld(qobject_cast<ModrinthSharedPublishTask*>(push.data()), name);
        job->m_doneCount = job->m_fileCount;
        for (int i = 0; i < job->m_files->count(); i++)
            job->m_files->set(i, QStringLiteral("status"), QStringLiteral("done"));
        job->setPhase(QStringLiteral("linking"));
        finishShare(instanceId);
    });
    connect(task, &Task::failed, this, [job](const QString& reason) {
        job->m_error = reason.isEmpty() ? tr("The upload stopped.") : reason;
        job->setPhase(QStringLiteral("failed"));
    });
    connect(task, &Task::aborted, this, [this, job, instanceId] {
        abandonShare(instanceId);
        job->setPhase(QStringLiteral("cancelled"));
    });
    connect(task, &Task::finished, task, &QObject::deleteLater);
    if (Activity* activity = Activity::current())
        activity->track(task, QStringLiteral("share"), tr("Sharing %1").arg(item->name()), instanceId);
    task->start();
}

void Sharing::cancel()
{
    if (m_job->m_task) {
        // The task says when it has stopped; the pack it made on Modrinth is taken back then.
        m_job->m_task->abort();
        return;
    }
    if (m_job->phase() == QLatin1String("failed")) {
        abandonShare(m_job->m_instanceId);
        m_job->setPhase(QStringLiteral("cancelled"));
    }
}

void Sharing::retry()
{
    if (m_job->phase() != QLatin1String("failed"))
        return;
    // The pack that was made on Modrinth before it failed is used again; its files are sent afresh.
    runJob();
}

void Sharing::abandonShare(const QString& instanceId)
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
    if (!instance)
        return;
    const auto attachment = Attachment::load(instance->instanceRoot());
    // Only what this upload made and never finished. A pack with a version is someone's shared pack.
    if (!attachment || !attachment->isOwner() || attachment->appliedVersion >= 0)
        return;
    if (!attachment->id.isEmpty())
        api()->deletePack(this, attachment->id, [](const Response&) {});
    Attachment::remove(instance->instanceRoot());
    ShareNotes::remove(instance->instanceRoot());
    nudge(instanceId);
}

void Sharing::mintLink(const QString& instanceId, int days, int maxUses, std::function<void(bool)> done)
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
    const auto attachment = instance ? Attachment::load(instance->instanceRoot()) : std::nullopt;
    if (!attachment || !attachment->isOwner()) {
        done(false);
        return;
    }
    days = std::clamp(days, 1, 7);
    maxUses = std::clamp(maxUses, 1, 10);
    api()->createInvite(this, attachment->id, days * 24 * 3600, maxUses, [instanceId, days, maxUses, done](const Response& res) {
        const QString id = res.json.object().value(QStringLiteral("id")).toString();
        BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
        if (!res.ok || id.isEmpty() || !instance) {
            done(false);
            return;
        }
        const QString link = ModrinthShared::inviteLink(id);
        if (auto attachment = Attachment::load(instance->instanceRoot())) {
            attachment->lastInviteLink = link;
            attachment->save(instance->instanceRoot());
        }
        ShareNotes notes = ShareNotes::load(instance->instanceRoot());
        notes.link = link;
        notes.linkMadeAt = nowMs();
        notes.linkDays = days;
        notes.linkMaxUses = maxUses;
        notes.save(instance->instanceRoot());
        done(true);
    });
}

void Sharing::finishShare(const QString& instanceId)
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
    if (!instance) {
        m_job->m_error = tr("The instance is gone.");
        m_job->setPhase(QStringLiteral("failed"));
        return;
    }
    // Written down now, because nothing else remembers when the push went out or what was in it.
    ShareNotes notes = ShareNotes::load(instance->instanceRoot());
    notes.lastPushAt = nowMs();
    if (const auto attachment = Attachment::load(instance->instanceRoot())) {
        if (auto* manifest = m_manifests.value(instanceId)) {
            notes.snapshot = snapshotOf(manifest->items());
            notes.snapshotVersion = attachment->appliedVersion;
        }
    }
    notes.save(instance->instanceRoot());
    // A pack shared with friends counts for the play statistics.
    PortalAccount::PlayLedger::count(QStringLiteral("share.pack"));

    mintLink(instanceId, 7, 10, [this, instanceId](bool ok) {
        if (!ok)
            toast(QStringLiteral("warning"), tr("Shared, but the invite link could not be made"), tr("Pick how long a link should last to try again."));
        nudge(instanceId);
        // The pack has to be in the list before the page is told it is done.
        auto* wait = new QObject(this);
        const auto done = [this, wait] {
            wait->deleteLater();
            if (m_job->phase() == QLatin1String("linking"))
                m_job->setPhase(QStringLiteral("done"));
        };
        connect(this, &Sharing::changed, wait, [this, instanceId, done] {
            if (packFor(itemOf(instanceId)))
                done();
        });
        QTimer::singleShot(8000, wait, done);
        reload(true);
    });
}

// ---------------------------------------------------------------------------
// Links and people

void Sharing::setLink(QObject* object, int days, int maxUses)
{
    SharedPack* pack = cast(object);
    if (!pack || !pack->m_attachment.isOwner() || pack->m_linkBusy)
        return;
    pack->m_linkBusy = true;
    emit pack->changed();
    QPointer<SharedPack> guard(pack);
    mintLink(pack->m_instanceId, days, maxUses, [this, guard](bool ok) {
        if (guard) {
            guard->m_linkBusy = false;
            emit guard->changed();
        }
        if (!ok)
            toast(QStringLiteral("error"), tr("Could not make a new invite link"), tr("Check your connection and try again."));
        else
            reload(false);
    });
}

void Sharing::copyLink(QObject* object)
{
    SharedPack* pack = cast(object);
    if (!pack || pack->link().isEmpty())
        return;
    if (!scripted())
        QGuiApplication::clipboard()->setText(pack->link());
    emit linkCopied(pack);
}

QString Sharing::portalLink(QObject* object) const
{
    SharedPack* pack = cast(object);
    if (!pack || pack->link().isEmpty())
        return {};
    return packLink(ModrinthShared::parseInviteRef(pack->link()));
}

QString Sharing::privateServerIn(QObject* object) const
{
    const SharedPack* pack = cast(object);
    const PrivateServers::Store& kept = PrivateServers::Store::get();
    if (!pack || !pack->m_attachment.isOwner() || kept.addresses().isEmpty())
        return {};
    const BaseInstance* instance = APPLICATION->instances()->getInstanceById(pack->m_instanceId);
    if (!instance)
        return {};
    // read now, since a push that started with a game wrote its own
    return ShareNotes::load(instance->instanceRoot()).privateSince(ServersDat::read(QDir(instance->gameRoot()).filePath(QStringLiteral("servers.dat"))), kept);
}

void Sharing::invite(QObject* object, const QStringList& userIds)
{
    SharedPack* pack = cast(object);
    if (!pack || !pack->m_attachment.isOwner() || userIds.isEmpty())
        return;
    QStringList ids;
    for (const QString& id : userIds) {
        const bool in = std::any_of(pack->m_memberIds.cbegin(), pack->m_memberIds.cend(), [&](const QString& member) { return member == id || pack->m_friendOf.value(member) == id; });
        if (!in)
            ids.append(id);
    }
    if (ids.isEmpty())
        return;
    QPointer<SharedPack> guard(pack);
    if (m_friends->source() == QLatin1String("portal")) {
        // Each friend is asked on their own; what is said about it is said once.
        struct Round {
            qsizetype left = 0;
            QStringList out;
            QStringList failed;
        };
        const auto round = std::make_shared<Round>();
        round->left = ids.size();
        for (const QString& id : std::as_const(ids)) {
            inviteThroughPortal(pack, id, [this, guard, round, id](bool out) {
                (out ? round->out : round->failed).append(id);
                if (--round->left == 0 && guard)
                    invitesAnswered(guard, round->out, round->failed);
            });
        }
        return;
    }
    api()->addMembers(this, pack->m_packId, ids, [this, guard, ids](const Response& res) {
        if (!guard || !m_packs.contains(guard))
            return;
        if (!res.ok) {
            toast(QStringLiteral("error"), tr("The invite wasn't sent"), res.error.isEmpty() ? tr("Check your connection and try again.") : res.error);
            invitesAnswered(guard, {}, ids);
            return;
        }
        for (const QString& id : ids) {
            const UserInfo info = m_friends->user(id);
            addPending(guard, QVariantMap{ { QStringLiteral("userId"), id },
                                           { QStringLiteral("name"), info.username.isEmpty() ? id : info.username },
                                           { QStringLiteral("avatar"), info.avatar },
                                           { QStringLiteral("sentAt"), nowMs() } });
        }
        emit guard->changed();
        invitesAnswered(guard, ids, {});
        askMembers(guard);
    });
}

// Somebody asked again has one row, with the time of the last invite.
void Sharing::addPending(SharedPack* pack, const QVariantMap& row)
{
    const QVariant who = row.value(QStringLiteral("userId"));
    pack->m_pending.removeIf([&](const QVariant& one) { return one.toMap().value(QStringLiteral("userId")) == who; });
    pack->m_pending.append(row);
}

void Sharing::inviteHeard(const QJsonObject& message)
{
    const QString kind = message.value(QStringLiteral("t")).toString();
    const bool accepted = kind == QLatin1String("invite.accepted");
    if (!accepted && kind != QLatin1String("invite.declined"))
        return;
    const QString id = message.value(QStringLiteral("id")).toString();
    if (id.isEmpty())
        return;
    for (SharedPack* pack : std::as_const(m_packs)) {
        const auto at = std::find_if(pack->m_pending.begin(), pack->m_pending.end(), [&](const QVariant& one) { return one.toMap().value(QStringLiteral("inviteId")).toString() == id; });
        if (at == pack->m_pending.end())
            continue;
        if (accepted) {
            // On their way, and in the pack once Modrinth's list of members has them.
            QVariantMap row = at->toMap();
            row.insert(QStringLiteral("accepted"), true);
            *at = row;
        } else {
            pack->m_pending.erase(at);
        }
        emit pack->changed();
        return;
    }
}

// Every answer is here. Why one did not go out was said already.
void Sharing::invitesAnswered(SharedPack* pack, const QStringList& out, const QStringList& failed)
{
    if (!out.isEmpty()) {
        const QString name = m_friends->user(out.first()).username;
        toast(QStringLiteral("success"),
              out.size() == 1 ? tr("Invited %1 to %2").arg(name.isEmpty() ? out.first() : name, pack->m_name) : tr("%Ln invites sent", "", static_cast<int>(out.size())),
              m_friends->source() == QLatin1String("portal") ? tr("They'll see it in Portal the next time they're online.") : tr("They get a notification on Modrinth."));
    }
    if (!failed.isEmpty())
        emit invitesFailed(pack, failed);
}

// A Portal friend need not be anybody on Modrinth yet. They get a link of their own, good for one
// person and a week, and their launcher opens it.
void Sharing::inviteThroughPortal(SharedPack* pack, const QString& friendId, const std::function<void(bool)>& then)
{
    QPointer<SharedPack> guard(pack);
    const QString name = m_friends->user(friendId).username;
    const auto failed = [this, name, then](const QString& why) {
        toast(QStringLiteral("error"), tr("The invite to %1 wasn't sent").arg(name), why.isEmpty() ? tr("Check your connection and try again.") : why);
        then(false);
    };
    api()->createInvite(this, pack->m_packId, 7 * 24 * 3600, 1, [this, guard, friendId, name, failed, then](const Response& res) {
        if (!guard || !m_packs.contains(guard))
            return;
        const QString link = res.json.object().value(QStringLiteral("id")).toString();
        if (!res.ok || link.isEmpty()) {
            failed(res.error);
            return;
        }
        PortalAccount::Game game = PortalAccount::gameOf(APPLICATION->instances()->getInstanceById(guard->m_instanceId));
        game.name = guard->m_name;
        game.pack = QStringLiteral("share:") + link;
        const QJsonObject message{ { QStringLiteral("t"), QStringLiteral("invite.send") },
                                   { QStringLiteral("to"), friendId },
                                   { QStringLiteral("kind"), QStringLiteral("pack") },
                                   { QStringLiteral("game"), game.json() } };
        PortalAccount::Service::get()->ask(this, message, [this, guard, friendId, name, failed, then](const PortalAccount::Reply& reply) {
            if (!reply.ok) {
                failed(reply.message);
                return;
            }
            if (!guard || !m_packs.contains(guard))
                return;
            addPending(guard, QVariantMap{ { QStringLiteral("userId"), friendId },
                                           { QStringLiteral("name"), name },
                                           { QStringLiteral("avatar"), QString() },
                                           { QStringLiteral("sentAt"), nowMs() },
                                           { QStringLiteral("inviteId"), reply.body.value(QStringLiteral("id")).toString() },
                                           { QStringLiteral("accepted"), false } });
            emit guard->changed();
            then(true);
        });
    });
}

void Sharing::cancelInvite(QObject* object, const QString& userId)
{
    if (m_friends->source() == QLatin1String("portal")) {
        SharedPack* pack = cast(object);
        if (!pack || !pack->m_attachment.isOwner())
            return;
        const auto at = std::find_if(pack->m_pending.cbegin(), pack->m_pending.cend(), [&](const QVariant& one) { return one.toMap().value(QStringLiteral("userId")).toString() == userId; });
        if (at == pack->m_pending.cend())
            return;
        const QVariantMap row = at->toMap();
        // `id`: this invite, and not one to another pack or to the world. A service from before that goes by `to`.
        const QJsonObject message{ { QStringLiteral("t"), QStringLiteral("invite.cancel") },
                                   { QStringLiteral("to"), userId },
                                   { QStringLiteral("id"), row.value(QStringLiteral("inviteId")).toString() } };
        PortalAccount::Service::get()->ask(this, message, [this, guard = QPointer<SharedPack>(pack), row](const PortalAccount::Reply& reply) {
            if (!guard || !m_packs.contains(guard))
                return;
            if (!reply.ok) {
                toast(QStringLiteral("error"), tr("The invite to %1 was not cancelled").arg(row.value(QStringLiteral("name")).toString()), reply.message);
                return;
            }
            const QVariant id = row.value(QStringLiteral("inviteId"));
            guard->m_pending.removeIf([&](const QVariant& one) { return one.toMap().value(QStringLiteral("inviteId")) == id; });
            emit guard->changed();
        });
        return;
    }
    removeMember(object, userId);
}

void Sharing::removeMember(QObject* object, const QString& userId)
{
    SharedPack* pack = cast(object);
    if (!pack || !pack->m_attachment.isOwner() || userId.isEmpty() || userId == m_friends->packsId())
        return;
    QPointer<SharedPack> guard(pack);
    api()->removeMembers(this, pack->m_packId, { userId }, [this, guard, userId](const Response& res) {
        if (!guard || !m_packs.contains(guard))
            return;
        if (!res.ok) {
            toast(QStringLiteral("error"), tr("Could not remove them from the pack"), res.error.isEmpty() ? tr("Check your connection and try again.") : res.error);
            return;
        }
        QVariantList waiting;
        for (const QVariant& one : std::as_const(guard->m_pending)) {
            if (one.toMap().value(QStringLiteral("userId")).toString() != userId)
                waiting.append(one);
        }
        guard->m_pending = waiting;
        emit guard->changed();
        askMembers(guard);
    });
}

// ---------------------------------------------------------------------------
// Updates going out and coming in

void Sharing::setBusy(SharedPack* pack, const QString& busy, double progress, const QString& stage)
{
    const bool moved = pack->m_busy != busy;
    pack->m_busy = busy;
    pack->m_progress = progress;
    pack->m_stage = stage;
    emit pack->progressChanged();
    if (moved)
        emit pack->busyChanged();
}

void Sharing::tellHeld(const ModrinthSharedPublishTask* task, const QString& name)
{
    if (!task || task->newlyHeld().isEmpty() || !App::current())
        return;
    const auto& held = task->newlyHeld();
    App::current()->toast(QStringLiteral("warning"),
                          held.size() == 1 ? tr("%1 wasn't shared").arg(held.first().path) : tr("%Ln config files of %1 weren't shared", "", held.size()).arg(name),
                          held.size() == 1 ? tr("%1. Friends who play %2 won't get that file's changes. You can send it from the pack's window.").arg(held.first().why, name)
                                           : tr("They may contain passwords or keys. You can see them in the pack's window."));
}

void Sharing::letHeldGo(QObject* object)
{
    SharedPack* pack = cast(object);
    if (!pack || !pack->m_attachment.isOwner() || pack->m_notes.held.isEmpty())
        return;
    ShareNotes notes = ShareNotes::load(pack->m_root);
    // What was on the screen, not what may have been found since.
    for (const auto& file : std::as_const(pack->m_notes.held)) {
        if (!notes.letGo.contains(file.path))
            notes.letGo.append(file.path);
        notes.held.removeIf([&file](const auto& one) { return one.path == file.path; });
    }
    if (!notes.save(pack->m_root)) {
        toast(QStringLiteral("error"), tr("That could not be saved"), tr("The pack's folder cannot be written to right now. Try again in a moment."));
        return;
    }
    pack->m_notes = notes;
    emit pack->changed();
}

void Sharing::push(QObject* object, const QString&)
{
    send(cast(object), PushOptions());
}

void Sharing::pushChoices(QObject* object)
{
    SharedPack* pack = cast(object);
    const auto* manifest = pack ? m_manifests.value(pack->m_instanceId) : nullptr;
    if (!manifest || manifest->loading() || !manifest->error().isEmpty() || !pack->m_busy.isEmpty())
        return;
    PushOptions options = manifest->pushOptions();
    // Which config files go along is not asked here, and a push with nothing to say is none.
    options.setConfigSpec = false;
    options.force = false;
    // The list on the page was made with the choices from before.
    pack->m_currentKnown = false;
    pack->m_scannedFingerprint.clear();
    send(pack, options);
}

void Sharing::send(SharedPack* pack, const PushOptions& options)
{
    BaseInstance* instance = pack ? APPLICATION->instances()->getInstanceById(pack->m_instanceId) : nullptr;
    if (!pack || !instance || !pack->m_attachment.isOwner() || !pack->m_busy.isEmpty() || !m_friends->packsSignedIn())
        return;
    setBusy(pack, QStringLiteral("pushing"), 0, tr("Comparing with the last update"));

    Task* task = api()->pushTask(instance, options);
    task->setParent(this);
    pack->m_task = task;
    QPointer<SharedPack> guard(pack);
    auto uploads = std::make_shared<int>(0);
    connect(task, &Task::status, this, [this, guard](const QString& status) {
        if (guard)
            setBusy(guard, guard->m_busy, guard->m_progress, status);
    });
    connect(task, &Task::progress, this, [this, guard, uploads](qint64 current, qint64 total) {
        if (!guard || total <= 0)
            return;
        // Getting ready is the first third; the uploads are the rest.
        double fraction = guard->m_progress;
        if (*uploads == 0 && current == 0)
            *uploads = static_cast<int>(total);
        else if (*uploads == 0)
            fraction = 0.33 * static_cast<double>(current) / static_cast<double>(total);
        else if (total == *uploads)
            fraction = 0.33 + 0.67 * static_cast<double>(current) / static_cast<double>(total);
        setBusy(guard, guard->m_busy, std::max(guard->m_progress, std::min(1.0, fraction)), guard->m_stage);
    });
    connect(task, &Task::succeeded, this, [this, guard, push = QPointer<Task>(task)] {
        if (!guard)
            return;
        const auto* sent = qobject_cast<ModrinthSharedPublishTask*>(push.data());
        const QStringList left = sent ? sent->leftOut() : QStringList();
        tellHeld(sent, guard->m_name);
        ShareNotes notes = ShareNotes::load(guard->m_root);
        const auto attachment = Attachment::load(guard->m_root);
        // What the last version was, and what this one is, for the friends who look after the pack too.
        PackNow before;
        before.files = notes.snapshot;
        const auto loaderOf = [](const QString& environment, PackNow* now) {
            const QStringList parts = environment.section(QLatin1Char('|'), 0, 0).split(QLatin1Char('/'));
            if (parts.size() == 3) {
                now->loader = parts.at(1);
                now->loaderVersion = parts.at(2);
            }
        };
        loaderOf(guard->m_attachment.lastPushEnvironment, &before);
        const bool beforeKnown = guard->m_attachment.appliedVersion >= 0 && notes.snapshotVersion == guard->m_attachment.appliedVersion;
        PackNow after;
        if (attachment)
            loaderOf(attachment->lastPushEnvironment, &after);
        // The list on the page can be from a moment before the last change. Then what went out is read again.
        // So it is when which mods to keep back was changed: the list was made with the old choice.
        const bool exact = attachment && guard->m_currentKnown && guard->m_scannedFingerprint == attachment->quickFingerprint &&
                           guard->m_attachment.leftOut == attachment->leftOut;
        if (exact)
            after.files = guard->m_current;
        if (attachment && attachment->appliedVersion != guard->m_attachment.appliedVersion) {
            notes.lastPushAt = nowMs();
            // What was just sent is what the next comparison starts from, when it is known.
            notes.snapshot = after.files;
            notes.snapshotVersion = exact ? attachment->appliedVersion : -1;
            notes.save(guard->m_root);
            toast(QStringLiteral("success"), tr("Version %1 of %2 is out").arg(attachment->appliedVersion).arg(guard->m_name),
                  left.isEmpty() ? tr("Friends get it the next time they play.")
                                 : tr("Friends get it the next time they play. Not included: %1.").arg(left.join(QStringLiteral(", "))));
        } else {
            notes.save(guard->m_root);
            toast(QStringLiteral("info"), tr("%1 was already up to date").arg(guard->m_name));
        }
        guard->m_scannedFingerprint.clear();
        if (exact)
            emit sentOut(guard->m_packId, attachment->appliedVersion, beforeKnown, before, after);
        else if (attachment)
            writeDown(guard, *attachment, beforeKnown, before, after);
        emit pushEnded(guard->m_packId, true);
        setBusy(guard, QString(), 0, QString());
        reload(false);
    });
    connect(task, &Task::failed, this, [this, guard](const QString& reason) {
        if (!guard)
            return;
        emit pushEnded(guard->m_packId, false);
        setBusy(guard, QString(), 0, QString());
        toast(QStringLiteral("error"), tr("The update for %1 wasn't sent").arg(guard->m_name), reason);
    });
    connect(task, &Task::aborted, this, [this, guard] {
        if (!guard)
            return;
        emit pushEnded(guard->m_packId, false);
        setBusy(guard, QString(), 0, QString());
    });
    connect(task, &Task::finished, task, &QObject::deleteLater);
    if (Activity* activity = Activity::current())
        activity->track(task, QStringLiteral("share"), tr("Sending the update of %1").arg(pack->m_name), pack->m_instanceId);
    task->start();
}

// What a version holds, read right after it went out. Only when nothing was touched since: a list that is not the one
// friends got would say wrong things about the next version.
void Sharing::writeDown(SharedPack* pack, const Attachment& attachment, bool beforeKnown, const PackNow& before, const PackNow& after)
{
    const bool configs = sharesConfigs(attachment);
    (void)QtConcurrent::run([root = pack->m_gameRoot, configs, sent = attachment.quickFingerprint] {
        const ScanResult scan = scanGameRoot(root);
        return std::make_pair(scan, ModrinthShared::quickContentFingerprint(root, configs) == sent);
    }).then(this, [this, guard = QPointer<SharedPack>(pack), version = attachment.appliedVersion, leftOut = attachment.leftOut, beforeKnown, before, after](const std::pair<ScanResult, bool>& read) {
        if (!guard || !read.second)
            return;
        classifyScan(api(), this, read.first, [this, guard, version, leftOut, beforeKnown, before, after, scan = read.first](bool ok, const Classification& known) {
            if (!ok || !guard || !m_packs.contains(guard))
                return;
            PackNow now = after;
            QList<ManifestRow> rows = buildManifestRows(scan, known);
            markLeftOut(rows, leftOut);
            now.files = snapshotOf(rows);
            ShareNotes notes = ShareNotes::load(guard->m_root);
            const auto still = Attachment::load(guard->m_root);
            if (!still || still->appliedVersion != version)
                return;
            if (notes.snapshotVersion != version) {
                notes.snapshot = now.files;
                notes.snapshotVersion = version;
                notes.save(guard->m_root);
                reload(false);
            }
            emit sentOut(guard->m_packId, version, beforeKnown, before, now);
        });
    });
}

void Sharing::update(QObject* object)
{
    SharedPack* pack = cast(object);
    BaseInstance* instance = pack ? APPLICATION->instances()->getInstanceById(pack->m_instanceId) : nullptr;
    if (!pack || !instance || !pack->m_attachment.isMember() || !pack->m_busy.isEmpty() || !pack->updateAvailable())
        return;
    if (instance->isRunning()) {
        toast(QStringLiteral("warning"), tr("%1 is running").arg(pack->m_name), tr("Close the game, then update."));
        return;
    }
    setBusy(pack, QStringLiteral("updating"), 0, tr("Getting the update"));

    // What is agreed to is what is on screen, not what has been heard of since.
    QPointer<SharedPack> guard(pack);
    const int version = pack->m_update.value(QStringLiteral("version"), -1).toInt();
    const QString live = pack->m_update.value(QStringLiteral("live")).toString();
    Task* task = api()->updateTask(instance, version, [this, guard](const ModrinthShared::PackQuestion& question, std::function<void(bool)> answer) {
        if (!guard)
            return answer(false);
        QVariantList rows;
        for (const auto& row : question.rows())
            rows.append(QVariantMap{ { QStringLiteral("name"), row.name }, { QStringLiteral("what"), row.what } });
        guard->m_question = { { QStringLiteral("title"), question.title() }, { QStringLiteral("detail"), question.detail() }, { QStringLiteral("yes"), question.yes() }, { QStringLiteral("rows"), rows } };
        guard->m_answer = std::move(answer);
        setBusy(guard, guard->m_busy, guard->m_progress, tr("Waiting for your answer"));
        emit guard->questionChanged();
        emit asked(guard);
    });
    if (auto* sync = qobject_cast<ModrinthSharedSyncTask*>(task))
        sync->setConfirmedLive(live);
    task->setParent(this);
    pack->m_task = task;
    pack->m_saidNo = false;
    connect(task, &Task::status, this, [this, guard](const QString& status) {
        if (guard && !status.isEmpty())
            setBusy(guard, guard->m_busy, guard->m_progress, status);
    });
    connect(task, &Task::progress, this, [this, guard](qint64 current, qint64 total) {
        // Nothing to count: 0 until there is again.
        if (guard)
            setBusy(guard, guard->m_busy, total > 0 ? std::min(1.0, static_cast<double>(current) / static_cast<double>(total)) : 0, guard->m_stage);
    });
    connect(task, &Task::succeeded, this, [this, guard] {
        if (!guard)
            return;
        guard->m_update.clear();
        guard->m_remoteAsked = -1;
        setBusy(guard, QString(), 0, QString());
        nudge(guard->m_instanceId);
        reload(true);
    });
    connect(task, &Task::failed, this, [this, guard, version, live](const QString& reason) {
        if (!guard)
            return;
        endQuestion(guard);
        setBusy(guard, QString(), 0, QString());
        if (guard->m_saidNo) {
            // Written down with the pack: Play leaves this version alone from now on.
            guard->m_attachment.declinedVersion = version;
            guard->m_attachment.declinedLive = live;
            emit guard->changed();
            return;
        }
        toast(QStringLiteral("error"), tr("Could not update %1").arg(guard->m_name), reason);
        // The owner may have pushed another version meanwhile; what is on screen is asked for again.
        askVersion(guard);
    });
    connect(task, &Task::aborted, this, [this, guard] {
        if (!guard)
            return;
        endQuestion(guard);
        setBusy(guard, QString(), 0, QString());
    });
    connect(task, &Task::finished, task, &QObject::deleteLater);
    if (Activity* activity = Activity::current())
        activity->track(task, QStringLiteral("share"), tr("Updating shared pack %1").arg(pack->m_name), pack->m_instanceId);
    task->start();
}

void Sharing::endQuestion(SharedPack* pack)
{
    pack->m_answer = nullptr;
    if (pack->m_question.isEmpty())
        return;
    pack->m_question.clear();
    emit pack->questionChanged();
}

void Sharing::answerUpdate(QObject* object, bool take)
{
    SharedPack* pack = cast(object);
    if (!pack || !pack->m_answer)
        return;
    const auto answer = std::exchange(pack->m_answer, nullptr);
    pack->m_saidNo = !take;
    if (take)
        setBusy(pack, pack->m_busy, 0, tr("Adding the changes"));
    endQuestion(pack);
    answer(take);
}

QObject* Sharing::waitingPack() const
{
    const auto one = std::find_if(m_packs.cbegin(), m_packs.cend(), [](const SharedPack* pack) { return pack && !pack->question().isEmpty(); });
    return one == m_packs.cend() ? nullptr : static_cast<QObject*>(*one);
}

void Sharing::declineUpdate(QObject* object)
{
    SharedPack* pack = cast(object);
    if (!pack || !pack->m_busy.isEmpty() || !pack->updateAvailable() || pack->m_attachment.appliedVersion < 0)
        return;
    auto attachment = Attachment::load(pack->m_root);
    // An update that runs right now writes this file itself.
    if (!attachment || ModrinthShared::PackTurn::get()->busy(pack->m_root))
        return;
    attachment->declinedVersion = pack->m_update.value(QStringLiteral("version"), -1).toInt();
    attachment->declinedLive = pack->m_update.value(QStringLiteral("live")).toString();
    if (attachment->save(pack->m_root)) {
        pack->m_attachment.declinedVersion = attachment->declinedVersion;
        pack->m_attachment.declinedLive = attachment->declinedLive;
        emit pack->changed();
    }
}

void Sharing::cancelUpdate(QObject* object)
{
    SharedPack* pack = cast(object);
    if (pack && pack->m_task && pack->m_busy == QLatin1String("updating"))
        pack->m_task->abort();
}

void Sharing::forget(const QString& instanceId)
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
    // Only what is damaged: anything that can be read is left or stopped in the usual way.
    if (!instance || !Attachment::unreadable(instance->instanceRoot()))
        return;
    const QString file = Attachment::filePath(instance->instanceRoot());
    QFile::remove(file + QStringLiteral(".damaged"));
    if (!QFile::rename(file, file + QStringLiteral(".damaged"))) {
        toast(QStringLiteral("warning"), tr("Another program is using that file"), tr("Try again in a moment."));
        return;
    }
    Attachment::remove(instance->instanceRoot());
    nudge(instanceId);
    reload(false);
}

void Sharing::setOptional(QObject* object, const QString& modId, bool enabled)
{
    SharedPack* pack = cast(object);
    if (!pack || !pack->m_attachment.isMember() || modId.isEmpty())
        return;
    // The same thing as switching the mod off on the instance's mods page: the file gets ".disabled"
    // at its end, and the launcher's update keeps it that way.
    bool moved = false;
    for (const auto& file : std::as_const(pack->m_attachment.managedFiles)) {
        if (file.optionalKey != modId)
            continue;
        const QString on = pack->m_gameRoot + QLatin1Char('/') + file.rel;
        const QString off = on + QStringLiteral(".disabled");
        if (enabled && QFile::exists(off) && !QFile::exists(on))
            moved = QFile::rename(off, on) || moved;
        else if (!enabled && QFile::exists(on) && !QFile::exists(off))
            moved = QFile::rename(on, off) || moved;
    }
    if (auto attachment = Attachment::load(pack->m_root)) {
        attachment->disabledOptional.removeAll(modId);
        if (!enabled)
            attachment->disabledOptional.append(modId);
        attachment->disabledOptional.sort();
        attachment->save(pack->m_root);
        pack->m_attachment = *attachment;
    }
    describeOptional(pack);
    emit pack->changed();
    if (moved)
        nudge(pack->m_instanceId);
}

// ---------------------------------------------------------------------------
// Ending it

QStringList Sharing::twins(const SharedPack* pack) const
{
    QStringList names;
    for (const SharedPack* other : m_packs) {
        if (other != pack && other->m_packId == pack->m_packId)
            names.append(other->m_name);
    }
    return names;
}

void Sharing::detach(SharedPack* pack)
{
    Attachment::remove(pack->m_root);
    ShareNotes::remove(pack->m_root);
    nudge(pack->m_instanceId);
    reload(false);
}

void Sharing::stop(QObject* object)
{
    SharedPack* pack = cast(object);
    if (!pack || !pack->m_attachment.isOwner() || !pack->m_busy.isEmpty())
        return;
    // A copy of a shared instance points at the same pack as its original. Taking the pack down
    // from the copy would take the original's with it, so the copy only lets go.
    if (!twins(pack).isEmpty()) {
        detach(pack);
        return;
    }
    setBusy(pack, QStringLiteral("stopping"), 0, tr("Removing the pack from Modrinth"));
    QPointer<SharedPack> guard(pack);
    api()->deletePack(this, pack->m_packId, [this, guard](const Response& res) {
        if (!guard || !m_packs.contains(guard))
            return;
        setBusy(guard, QString(), 0, QString());
        if (res.ok || res.status == 404 || res.status == 410) {
            detach(guard);
            return;
        }
        // Still there, and only this PC knows which pack it is: letting go of it now would leave it up for good.
        if (res.status == 401) {
            toast(QStringLiteral("error"), tr("%1 is still shared").arg(guard->m_name), tr("Your Modrinth sign-in has expired. Sign in again, then stop sharing."));
            return;
        }
        if (res.status == 403 && m_app) {
            m_app->toastAction(QStringLiteral("warning"), tr("%1 is still shared").arg(guard->m_name),
                               tr("Another Modrinth account shares it. Sign in with that account to stop sharing, or disconnect the pack on this PC only."), tr("Disconnect here"),
                               QStringLiteral("sharing.letGo:") + guard->m_instanceId);
            return;
        }
        toast(QStringLiteral("error"), tr("Could not stop sharing %1").arg(guard->m_name),
              tr("Modrinth could not remove the pack, so it's still shared. Check your connection and try again."));
    });
}

void Sharing::leave(QObject* object)
{
    SharedPack* pack = cast(object);
    if (!pack || !pack->m_attachment.isMember() || !pack->m_busy.isEmpty())
        return;
    // Told to the service so the owner's list does not keep showing you, unless another instance
    // here is still a member through the same pack.
    if (m_friends->packsSignedIn() && twins(pack).isEmpty())
        api()->removeMembers(this, pack->m_packId, { m_friends->packsId() }, [](const Response&) {});
    detach(pack);
}

// ---------------------------------------------------------------------------
// Scripted runs

#ifdef LAUNCHER_UI_DRIVER
void Sharing::lab(const QVariantMap& c)
{
    const QString what = c.value(QStringLiteral("what")).toString();
    auto* recorded = dynamic_cast<RecordedApi*>(api());
    if (what == QLatin1String("reload")) {
        refresh();
    } else if (what == QLatin1String("failAt")) {
        // The next upload fails once when it reaches this file. -1 is never.
        if (recorded)
            recorded->setFailUploadAt(c.value(QStringLiteral("value"), -1).toInt());
    } else if (what == QLatin1String("pace")) {
        if (recorded)
            recorded->setTaskStepMs(c.value(QStringLiteral("value"), 120).toInt());
    } else if (what == QLatin1String("join")) {
        // Someone uses the link of a pack: the recorded member list grows, and the next look finds them.
        if (recorded)
            recorded->addMember(c.value(QStringLiteral("pack")).toString(), c.value(QStringLiteral("user")).toString());
        refresh();
    } else if (what == QLatin1String("pushed")) {
        // The owner of a joined pack pushes a new version.
        if (recorded)
            recorded->bumpVersion(c.value(QStringLiteral("pack")).toString());
        refresh();
    }
}
#endif

}  // namespace Portal
