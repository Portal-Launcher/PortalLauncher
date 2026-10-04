// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceDetail.h"

#include <QSet>

#include "InstanceContent.h"
#include "InstanceHealth.h"
#include "InstanceItem.h"
#include "InstanceLog.h"
#include "InstanceScreenshots.h"
#include "InstanceServers.h"
#include "InstanceSettings.h"
#include "InstanceSharing.h"
#include "InstanceWorlds.h"

namespace Portal {

InstanceDetail::InstanceDetail(QObject* parent)
    : QObject(parent)
    , m_content(new InstanceContent(this))
    , m_worlds(new InstanceWorlds(this))
    , m_servers(new InstanceServers(this))
    , m_screenshots(new InstanceScreenshots(this))
    , m_log(new InstanceLog(this))
    , m_health(new InstanceHealth(this))
    , m_sharing(new InstanceSharing(this))
    , m_performance(new InstancePerformance(this))
    , m_settings(new InstanceSettings(this))
{
    m_health->setContent(m_content);
}

QObject* InstanceDetail::instance() const
{
    return m_item;
}

void InstanceDetail::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    m_item = item;
    if (m_item)
        connect(m_item, &InstanceItem::detailsChanged, this, &InstanceDetail::loaderVersionChanged);
    // The settings and the library facts first: they are what the page draws at once.
    m_settings->setInstance(item);
    m_sharing->setInstance(item);
    m_content->setInstance(item);
    m_health->setInstance(item);
    m_worlds->setInstance(item);
    m_servers->setInstance(item);
    m_screenshots->setInstance(item);
    m_log->setInstance(item);
    emit instanceChanged();
    emit loaderVersionChanged();
}

QString InstanceDetail::loaderVersion() const
{
    return m_item ? m_item->loaderVersion() : QString();
}

QObject* InstanceDetail::content() const
{
    return m_content;
}
QObject* InstanceDetail::worlds() const
{
    return m_worlds;
}
QObject* InstanceDetail::servers() const
{
    return m_servers;
}
QObject* InstanceDetail::screenshots() const
{
    return m_screenshots;
}
QObject* InstanceDetail::log() const
{
    return m_log;
}
QObject* InstanceDetail::health() const
{
    return m_health;
}
QObject* InstanceDetail::sharing() const
{
    return m_sharing;
}
QObject* InstanceDetail::performance() const
{
    return m_performance;
}
QObject* InstanceDetail::settings() const
{
    return m_settings;
}

bool InstanceDetail::has(const QString& name) const
{
    // Real in this launcher. A name that is not here is not backed, and the page leaves it out.
    static const QSet<QString> real = {
        "health",         // duplicates, wrong game version or loader, the last crash
        "crash",          // the explanation of the last crash
        "updates",        // check for newer versions of mods from Modrinth and CurseForge
        "history",        // changes made here that can be taken back, and the launcher's update snapshots
        "loadouts",       // saved sets of enabled mods
        "groups",         // tags on mods
        "worlds",         // list, backups, copy, delete
        "servers",        // servers.dat and the pinger
        "screenshots",    // the screenshots folder
        "logs",           // the console and the last log
        "sharingRole",    // owner or member, and the version you have
        "gc",             // the launcher's optimized garbage collector arguments
        "javaChoice",     // pick a Java installation
        "maximized",      // start the game maximized (the launcher has no exclusive fullscreen)
        "sync",           // settings sync: leave this instance out of a kind of setting (SettingsSync)
    };
    return real.contains(name);
}

}  // namespace Portal
