// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceDetail.h"

#include <QSet>

#include "InstanceContent.h"
#include "InstanceGame.h"
#include "InstanceHealth.h"
#include "InstanceItem.h"
#include "InstanceLog.h"
#include "InstanceModSettings.h"
#include "InstanceOptions.h"
#include "InstancePerformance.h"
#include "InstanceScreenshots.h"
#include "InstanceServers.h"
#include "InstanceSettings.h"
#include "InstanceSharing.h"
#include "InstanceWorlds.h"

namespace Portal {

namespace {

// Between two parts of the open tab: long enough for a frame to be drawn in between.
const int kUrgentGapMs = 8;
// Before the first part nobody is looking at, and between those.
const int kQuietDelayMs = 350;
const int kQuietGapMs = 60;

}  // namespace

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
    , m_options(new InstanceOptions(this))
    , m_modSettings(new InstanceModSettings(this))
    , m_game(new InstanceGame(this))
{
    m_content->setSettings(m_settings);
    m_health->setContent(m_content);
    m_health->setSettings(m_settings);
    m_health->setSharing(m_sharing);
    connect(m_worlds, &InstanceWorlds::worldRenamed, m_screenshots, &InstanceScreenshots::worldRenamed);
    connect(m_servers, &InstanceServers::namesChanged, m_screenshots, [this] {
        QHash<QString, QString> names;
        const auto known = m_servers->names();
        for (auto it = known.cbegin(); it != known.cend(); ++it)
            names.insert(InstanceScreenshots::serverKey(it.key()), it.value());
        m_screenshots->setServerNames(names);
    });
    m_step.setSingleShot(true);
    connect(&m_step, &QTimer::timeout, this, &InstanceDetail::bindNext);
}

QObject* InstanceDetail::instance() const
{
    return m_item;
}

QStringList InstanceDetail::parts()
{
    return { QStringLiteral("content"), QStringLiteral("health"), QStringLiteral("worlds"),
             QStringLiteral("screenshots"), QStringLiteral("servers"), QStringLiteral("log") };
}

QStringList InstanceDetail::partsFor(const QString& view)
{
    // The health checks look at the files, so the content always comes before them.
    if (view == QLatin1String("overview"))
        return { QStringLiteral("content"), QStringLiteral("health"), QStringLiteral("worlds"), QStringLiteral("screenshots") };
    if (view == QLatin1String("content"))
        return { QStringLiteral("content") };
    if (view == QLatin1String("worlds"))
        return { QStringLiteral("worlds") };
    if (view == QLatin1String("servers"))
        return { QStringLiteral("servers") };
    if (view == QLatin1String("screenshots"))
        return { QStringLiteral("screenshots") };
    // The console first; the crash banner above it names mods, which needs the files.
    if (view == QLatin1String("logs"))
        return { QStringLiteral("log"), QStringLiteral("content"), QStringLiteral("health") };
    // Home's crash row: only what the ladder of ways out needs.
    if (view == QLatin1String("crashRow"))
        return { QStringLiteral("content"), QStringLiteral("health") };
    // Home's picture from the game.
    if (view == QLatin1String("newestShot"))
        return { QStringLiteral("screenshots") };
    // Settings come from the instance itself.
    return {};
}

QStringList InstanceDetail::bindOrder(const QString& view)
{
    QStringList order = partsFor(view);
    // What stands on another page reads nothing it does not show.
    if (view == QLatin1String("crashRow") || view == QLatin1String("newestShot"))
        return order;
    for (const QString& part : parts()) {
        if (!order.contains(part))
            order.append(part);
    }
    return order;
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
    // What the banner and the settings show comes from the instance itself and costs nothing.
    m_settings->setInstance(item);
    m_options->setInstance(item);
    m_modSettings->setInstance(item);
    m_sharing->setInstance(item);
    m_game->setInstance(item);
    // One small file, read off the GUI thread.
    m_performance->setInstance(item);

    m_step.stop();
    m_bound.clear();
    m_waiting = bindOrder(m_view);
    m_urgent = static_cast<int>(partsFor(m_view).size());
    emit instanceChanged();
    emit loaderVersionChanged();
    emit readyChanged();
    if (!m_item) {
        // Nothing to read for no instance: everything lets go at once.
        while (!m_waiting.isEmpty())
            bind(m_waiting.first());
        return;
    }
    m_step.start(m_urgent > 0 ? 0 : kQuietDelayMs);
}

void InstanceDetail::setView(const QString& view)
{
    if (view == m_view)
        return;
    m_view = view;
    emit viewChanged();
    // A tab that is opened gets its parts now; nobody is asked to wait for a list they are looking at.
    for (const QString& part : partsFor(view)) {
        if (m_waiting.contains(part))
            bind(part);
    }
    if (view == QLatin1String("crashRow") || view == QLatin1String("newestShot"))
        m_waiting.clear();
    m_urgent = 0;
    if (!m_waiting.isEmpty() && !m_step.isActive())
        m_step.start(kQuietDelayMs);
}

void InstanceDetail::bindNext()
{
    if (m_waiting.isEmpty())
        return;
    const bool urgent = m_urgent > 0;
    if (urgent)
        m_urgent--;
    bind(m_waiting.first());
    if (m_waiting.isEmpty())
        return;
    m_step.start(m_urgent > 0 ? kUrgentGapMs : urgent ? kQuietDelayMs : kQuietGapMs);
}

void InstanceDetail::bind(QString part)
{
    if (!m_waiting.removeOne(part))
        return;
    InstanceItem* item = m_item;
    if (part == QLatin1String("content"))
        m_content->setInstance(item);
    else if (part == QLatin1String("health"))
        m_health->setInstance(item);
    else if (part == QLatin1String("worlds"))
        m_worlds->setInstance(item);
    else if (part == QLatin1String("servers"))
        m_servers->setInstance(item);
    else if (part == QLatin1String("screenshots"))
        m_screenshots->setInstance(item);
    else if (part == QLatin1String("log"))
        m_log->setInstance(item);
    m_bound.append(part);
    emit readyChanged();
}

QVariantMap InstanceDetail::ready() const
{
    QVariantMap out;
    for (const QString& part : parts())
        out.insert(part, !m_waiting.contains(part));
    return out;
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
QObject* InstanceDetail::options() const
{
    return m_options;
}

QObject* InstanceDetail::modSettings() const
{
    return m_modSettings;
}

QObject* InstanceDetail::settings() const
{
    return m_settings;
}
QObject* InstanceDetail::game() const
{
    return m_game;
}
bool InstanceDetail::has(const QString& name) const
{
    // Real in this launcher. A name that is not here is not backed, and the page leaves it out.
    // Not here on purpose: "benchmark" (Portal Runtime has the model of a benchmark run, nothing that
    // runs one, and an ordinary launch measures no frame rate), "boostStartup" and "boostMemory" (the
    // runtime has no such switches), "playtimeDaily" (one total is kept, not a day by day record),
    // "tellOwner" (nothing carries a crash report to a pack's owner; a member gets a note to copy instead).
    static const QSet<QString> real = {
        "health",          // duplicates, wrong game version or loader, the last crash
        "crash",           // the explanation of the last crash
        "updates",         // check for newer versions of mods from Modrinth and CurseForge
        "history",         // changes made here that can be taken back, and the launcher's update snapshots
        "loadouts",        // saved sets of enabled mods
        "groups",          // tags on mods
        "worlds",          // list, backups, copy, delete, import
        "servers",         // servers.dat and the pinger
        "screenshots",     // the screenshots folder
        "logs",            // the console and the last log
        "sharingRole",     // owner or member, and the version you have
        "sharingMembers",  // who has the pack, from the Friends backend once Modrinth has answered
        "gc",              // the launcher's optimized garbage collector arguments
        "javaChoice",      // pick a Java installation
        "maximized",       // start the game maximized (the launcher has no exclusive fullscreen)
        "sync",            // settings sync: leave this instance out of a kind of setting (SettingsSync)
        "versions",        // every version a site has of a mod, and holding a mod at one of them (pins)
        "lastGood",        // the mods as they were at each clean exit, and going back to them
        "gameVersion",     // change the Minecraft version, the loader and its build
        "advanced",        // Java arguments, starting memory, environment variables
        "boost",           // Portal Runtime's master switch, for this instance
        "performance",     // the boost, the memory, and how long the launches Portal Runtime timed took
        "hunt",            // finding the mod that breaks the game by switching halves off (InstanceHunt)
        "logUpload",       // the log to the paste service chosen in Settings, scrubbed, after one question
    };
    return real.contains(name);
}

}  // namespace Portal
