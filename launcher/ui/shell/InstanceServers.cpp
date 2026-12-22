// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceServers.h"

#include <QFile>
#include <QFileInfo>

#include "Application.h"
#include "BaseInstance.h"
#include "ContentImageProvider.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "PrivateServers.h"
#include "ServerCopies.h"
#include "ShellLibrary.h"
#include "ShellNotice.h"
#include "minecraft/launch/MinecraftTarget.h"

namespace Portal {

void ServerEntry::setStored(const Stored& stored)
{
    m_stored = stored;
    m_icon = stored.icon.empty() ? QUrl() : ContentImageProvider::serverUrl(m_id, QByteArray::fromBase64(QByteArray::fromStdString(stored.icon)));
    emit changed();
}

void ServerEntry::setPinging()
{
    m_status = QStringLiteral("pinging");
    emit changed();
}

void ServerEntry::setOnline(const QString& motd, const QString& version, int players, int maxPlayers, int ping)
{
    m_status = QStringLiteral("online");
    m_motd = motd;
    m_version = version;
    m_players = std::max(0, players);
    m_max = std::max(0, maxPlayers);
    m_ping = std::max(0, ping);
    emit changed();
}

void ServerEntry::setUnreachable()
{
    m_status = QStringLiteral("unreachable");
    emit changed();
}

bool ServerEntry::keptPrivate() const
{
    return PrivateServers::contains(m_stored.address);
}

InstanceServers::InstanceServers(QObject* parent) : QObject(parent), m_watcher(this)
{
    connect(&PrivateServers::Store::get(), &PrivateServers::Store::changed, this, &InstanceServers::checkPrivacy);
    // The game rewrites servers.dat when it closes; read it again a moment after.
    m_reload.setSingleShot(true);
    m_reload.setInterval(500);
    connect(&m_reload, &QTimer::timeout, this, [this] {
        load(true);
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] {
        // Editors replace the file, which drops it from the watch.
        if (!m_watcher.files().contains(path()) && QFile::exists(path()))
            m_watcher.addPath(path());
        m_reload.start();
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_reload.start(); });
    connect(&m_pinger, &ServerPinger::busyChanged, this, &InstanceServers::pingingChanged);
    connect(&m_pinger, &ServerPinger::online, this, [this](const QString& id, const ServerPingTask* said) {
        if (ServerEntry* server = rowOf(id))
            server->setOnline(said->m_outputMotd, said->m_outputVersion, said->m_outputOnlinePlayers, said->m_outputMaxPlayers, said->m_outputLatencyMs);
    });
    connect(&m_pinger, &ServerPinger::unreachable, this, [this](const QString& id) {
        if (ServerEntry* server = rowOf(id))
            server->setUnreachable();
    });
}

QObject* InstanceServers::instance() const
{
    return m_item;
}

QString InstanceServers::path() const
{
    return m_item && m_item->instance() ? FS::PathCombine(m_item->instance()->gameRoot(), "servers.dat") : QString();
}

QList<ServerEntry*> InstanceServers::entries() const
{
    QList<ServerEntry*> out;
    for (const QVariant& value : m_all)
        out.append(value.value<ServerEntry*>());
    return out;
}

void InstanceServers::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (!m_watcher.files().isEmpty())
        m_watcher.removePaths(m_watcher.files());
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    // Rows of the instance before are not this one's, even where the server is the same.
    m_pinger.clear();
    for (ServerEntry* gone : entries())
        gone->deleteLater();
    m_all.clear();
    m_item = item;
    emit instanceChanged();
    if (m_item) {
        const QString file = path();
        if (QFile::exists(file))
            m_watcher.addPath(file);
        m_watcher.addPath(QFileInfo(file).absolutePath());
    }
    load();
}

void InstanceServers::load(bool again)
{
    ServersDat::File file(path());
    if (m_item && file.read(1) == ServersDat::File::State::Unreadable) {
        // The game or a backup has it open. The rows stay as they are until it can be read, and nothing is saved meanwhile.
        m_file = file;
        m_reload.start();
        emit allChanged();
        return;
    }
    // Our own save comes back this way too.
    if (again && file.sameAs(m_file))
        return;
    m_file = file;
    showFile();
}

void InstanceServers::showFile()
{

    // Rows the page holds stay while the list is read again.
    // The same server can be in the list twice, and each line keeps a row.
    QMultiHash<QString, ServerEntry*> old;
    const QList<ServerEntry*> before = entries();
    for (auto it = before.crbegin(); it != before.crend(); ++it)
        old.insert((*it)->address() + QLatin1Char('\n') + (*it)->name(), *it);

    QList<ServerEntry::Stored> stored = m_file.servers;
    for (ServerEntry::Stored& s : stored) {
        if (s.name.isEmpty())
            s.name = s.address;
    }

    QVariantList next;
    for (const ServerEntry::Stored& s : std::as_const(stored)) {
        ServerEntry* entry = old.take(s.address + QLatin1Char('\n') + s.name);
        if (!entry)
            entry = new ServerEntry(QStringLiteral("s%1").arg(++m_serial), this);
        entry->setStored(s);
        next.append(QVariant::fromValue(entry));
    }
    for (ServerEntry* gone : std::as_const(old)) {
        m_pinger.forget(gone->serverId());
        gone->deleteLater();
    }
    m_all = next;
    emit allChanged();
    pingUnknown();
}

void InstanceServers::setActive(bool on)
{
    if (on == m_active)
        return;
    m_active = on;
    emit activeChanged();
    pingUnknown();
}

bool InstanceServers::save()
{
    m_file.servers.clear();
    for (const ServerEntry* entry : entries())
        m_file.servers.append(entry->stored());
    bool joined = false;
    if (const QString why = m_file.write(&joined); !why.isEmpty()) {
        say(QStringLiteral("error"), tr("Could not save the server list"), why);
        return false;
    }
    // The game changed the list as well, and this is what both came to.
    if (joined)
        QMetaObject::invokeMethod(this, [this] { showFile(); }, Qt::QueuedConnection);
    if (!m_watcher.files().contains(path()) && QFile::exists(path()))
        m_watcher.addPath(path());
    return true;
}

void InstanceServers::ping(ServerEntry* server)
{
    server->setPinging();
    m_pinger.setAtOnce(APPLICATION->settings()->get("NumberOfConcurrentTasks").toInt());
    m_pinger.ask(server->serverId(), server->address());
}

// Every row the page shows has an answer or a question on its way, whenever and however the row came.
void InstanceServers::pingUnknown()
{
    if (!m_active)
        return;
    for (ServerEntry* server : entries()) {
        if (!server->known() && !m_pinger.asking(server->serverId()))
            ping(server);
    }
}

ServerEntry* InstanceServers::rowOf(const QString& id) const
{
    for (ServerEntry* server : entries()) {
        if (server->serverId() == id)
            return server;
    }
    return nullptr;
}

void InstanceServers::refresh()
{
    for (ServerEntry* server : entries())
        ping(server);
}

QObject* InstanceServers::add(const QString& name, const QString& address)
{
    if (!m_item || address.trimmed().isEmpty())
        return nullptr;
    auto* entry = new ServerEntry(QStringLiteral("s%1").arg(++m_serial), this);
    ServerEntry::Stored s;
    s.address = address.trimmed();
    s.name = name.trimmed().isEmpty() ? s.address : name.trimmed();
    entry->setStored(s);
    m_all.append(QVariant::fromValue(entry));
    save();
    emit allChanged();
    ping(entry);
    return entry;
}

void InstanceServers::edit(QObject* object, const QString& name, const QString& address)
{
    auto* entry = qobject_cast<ServerEntry*>(object);
    if (!entry || address.trimmed().isEmpty())
        return;
    ServerEntry::Stored s = entry->stored();
    const bool moved = s.address != address.trimmed();
    s.address = address.trimmed();
    s.name = name.trimmed().isEmpty() ? s.address : name.trimmed();
    entry->setStored(s);
    save();
    if (moved)
        ping(entry);
}

void InstanceServers::remove(QObject* object)
{
    auto* entry = qobject_cast<ServerEntry*>(object);
    if (!entry)
        return;
    QVariantList next;
    for (const QVariant& value : std::as_const(m_all)) {
        if (value.value<ServerEntry*>() != entry)
            next.append(value);
    }
    m_all = next;
    save();
    emit allChanged();
    m_pinger.forget(entry->serverId());
    entry->deleteLater();
}

void InstanceServers::move(QObject* object, int toIndex)
{
    auto* entry = qobject_cast<ServerEntry*>(object);
    if (!entry)
        return;
    QVariantList list = m_all;
    const QVariant value = QVariant::fromValue(entry);
    list.removeAll(value);
    list.insert(std::max(0, std::min(static_cast<int>(list.size()), toIndex)), value);
    m_all = list;
    save();
    emit allChanged();
}

void InstanceServers::join(QObject* object)
{
    if (auto* entry = qobject_cast<ServerEntry*>(object))
        joinAddress(entry->address());
}

void InstanceServers::joinAddress(const QString& address)
{
    if (m_item && m_item->library() && !address.trimmed().isEmpty())
        m_item->library()->launch(m_item, QVariantMap{ { "server", address.trimmed() } });
}

QString InstanceServers::privacyTrouble() const
{
    return PrivateServers::Store::get().trouble();
}

bool InstanceServers::isKeptPrivate(const QString& address) const
{
    return PrivateServers::contains(address);
}

bool InstanceServers::keepPrivate(const QString& address, bool on)
{
    if (PrivateServers::contains(address) == on && privacyTrouble().isEmpty())
        return true;
    QString why;
    if (!PrivateServers::Store::get().set(address, on, &why)) {
        say(QStringLiteral("error"), on ? tr("The server could not be kept private") : tr("The server is still kept private"), why);
        // A switch that moved goes back.
        checkPrivacy();
        return false;
    }
    if (on && m_item && m_item->library())
        ServerCopies::of(m_item->library())->find(address, m_item->instanceId(), this, [this, address, item = m_item](const QVariantList& instances) {
            // Not over the page of another instance.
            if (!instances.isEmpty() && item == m_item)
                emit copiesFound(address, instances);
        });
    return true;
}

void InstanceServers::takeOutCopies(const QString& address, const QStringList& instanceIds)
{
    if (m_item && m_item->library())
        ServerCopies::of(m_item->library())->takeOut(address, instanceIds);
}

void InstanceServers::checkPrivacy()
{
    emit privacyChanged();
    for (ServerEntry* entry : entries())
        emit entry->changed();
}

}  // namespace Portal
