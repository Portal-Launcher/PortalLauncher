// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceServers.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>

#include <io/stream_reader.h>
#include <io/stream_writer.h>
#include <tag_list.h>
#include <tag_primitive.h>
#include <tag_string.h>
#include <sstream>

#include "Application.h"
#include "BaseInstance.h"
#include "ContentImageProvider.h"
#include "FileSystem.h"
#include "InstanceItem.h"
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

InstanceServers::InstanceServers(QObject* parent) : QObject(parent), m_watcher(this)
{
    // The game rewrites servers.dat when it closes; read it again a moment after.
    m_reload.setSingleShot(true);
    m_reload.setInterval(500);
    connect(&m_reload, &QTimer::timeout, this, [this] {
        // Not the echo of our own save.
        if (QDateTime::currentMSecsSinceEpoch() - m_savedAt < 1500)
            return;
        load();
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

void InstanceServers::load()
{
    // Rows the page holds stay while the list is read again.
    // The same server can be in the list twice, and each line keeps a row.
    QMultiHash<QString, ServerEntry*> old;
    const QList<ServerEntry*> before = entries();
    for (auto it = before.crbegin(); it != before.crend(); ++it)
        old.insert((*it)->address() + QLatin1Char('\n') + (*it)->name(), *it);

    QList<ServerEntry::Stored> stored;
    QFile file(path());
    if (m_item && file.open(QIODevice::ReadOnly)) {
        try {
            std::istringstream stream(std::string(file.readAll().toStdString()));
            auto pair = nbt::io::read_compound(stream);
            if (pair.second && pair.second->has_key("servers", nbt::tag_type::List)) {
                auto& list = pair.second->at("servers").as<nbt::tag_list>();
                for (auto it = list.begin(); it != list.end(); ++it) {
                    auto& tag = (*it).as<nbt::tag_compound>();
                    ServerEntry::Stored s;
                    if (tag.has_key("ip", nbt::tag_type::String))
                        s.address = QString::fromUtf8(tag.at("ip").as<nbt::tag_string>().get().c_str());
                    if (tag.has_key("name", nbt::tag_type::String))
                        s.name = QString::fromUtf8(tag.at("name").as<nbt::tag_string>().get().c_str());
                    if (tag.has_key("icon", nbt::tag_type::String))
                        s.icon = tag.at("icon").as<nbt::tag_string>().get();
                    if (tag.has_key("acceptTextures", nbt::tag_type::Byte))
                        s.acceptTextures = tag.at("acceptTextures").as<nbt::tag_byte>().get();
                    if (tag.has_key("hidden", nbt::tag_type::Byte))
                        s.hidden = tag.at("hidden").as<nbt::tag_byte>().get();
                    if (s.name.isEmpty())
                        s.name = s.address;
                    stored.append(s);
                }
            }
        } catch (...) {
            qWarning() << "servers.dat could not be read:" << path();
        }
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
    nbt::tag_compound out;
    nbt::tag_list list;
    for (ServerEntry* entry : entries()) {
        const ServerEntry::Stored& s = entry->stored();
        nbt::tag_compound tag;
        tag.insert("name", s.name.trimmed().toUtf8().toStdString());
        tag.insert("ip", s.address.trimmed().toUtf8().toStdString());
        if (!s.icon.empty())
            tag.insert("icon", s.icon);
        if (s.acceptTextures)
            tag.insert("acceptTextures", nbt::tag_byte(static_cast<int8_t>(*s.acceptTextures)));
        if (s.hidden)
            tag.insert("hidden", nbt::tag_byte(static_cast<int8_t>(*s.hidden)));
        list.push_back(std::move(tag));
    }
    out.insert("servers", nbt::value(std::move(list)));
    try {
        if (!FS::ensureFilePathExists(path()))
            return false;
        std::ostringstream stream;
        nbt::io::write_tag("", out, stream);
        const std::string bytes = stream.str();
        if (!FS::write(path(), QByteArray(bytes.data(), static_cast<qsizetype>(bytes.size())))) {
            say(QStringLiteral("error"), tr("Could not save the server list"));
            return false;
        }
    } catch (...) {
        say(QStringLiteral("error"), tr("Could not save the server list"));
        return false;
    }
    m_savedAt = QDateTime::currentMSecsSinceEpoch();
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

}  // namespace Portal
