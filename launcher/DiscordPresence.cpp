// SPDX-License-Identifier: GPL-3.0-only
#include "DiscordPresence.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QWindow>

#include <algorithm>
#include <array>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "BuildConfig.h"
#include "PrivateServers.h"
#include "discord/DiscordLink.h"
#include "minecraft/Component.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#ifdef LAUNCHER_UI_DRIVER
#include "ui/shell/UiDriver.h"
#endif

namespace {

constexpr int kSettleMs = 250;
// Another program in front for this long, and the person is not choosing what to play any more.
constexpr int kAwayMs = 5 * 60 * 1000;

const QString kHideSetting = QStringLiteral("HideFromDiscord");

// A scripted run must not change what anybody's friends see.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return Portal::UiDriver::requested();
#else
    return false;
#endif
}

QString loaderOf(PackProfile* profile)
{
    static const std::array<std::pair<const char*, const char*>, 5> loaders = { { { "net.neoforged", "NeoForge" },
                                                                                  { "net.minecraftforge", "Forge" },
                                                                                  { "net.fabricmc.fabric-loader", "Fabric" },
                                                                                  { "org.quiltmc.quilt-loader", "Quilt" },
                                                                                  { "com.mumfrey.liteloader", "LiteLoader" } } };
    for (const auto& [uid, name] : loaders) {
        const ComponentPtr component = profile->getComponent(QString::fromLatin1(uid));
        if (component && component->isEnabled())
            return QString::fromLatin1(name);
    }
    return {};
}

bool windowShown()
{
    const auto windows = QGuiApplication::topLevelWindows();
    return std::any_of(windows.begin(), windows.end(), [](const QWindow* window) { return window->isVisible(); });
}

}  // namespace

DiscordPresence* DiscordPresence::get()
{
    static DiscordPresence* s_instance = new DiscordPresence(APPLICATION);
    return s_instance;
}

DiscordPresence::DiscordPresence(QObject* parent) : QObject(parent)
{
    m_settle.setSingleShot(true);
    m_settle.setInterval(kSettleMs);
    connect(&m_settle, &QTimer::timeout, this, &DiscordPresence::refresh);
    m_awayTimer.setSingleShot(true);
    m_awayTimer.setInterval(kAwayMs);
    m_awayTimer.setTimerType(Qt::VeryCoarseTimer);
    connect(&m_awayTimer, &QTimer::timeout, this, [this] {
        m_away = true;
        schedule();
    });

    for (const QString& id : settingIds()) {
        const Setting* setting = APPLICATION->settings()->getSetting(id).get();
        if (!setting)
            continue;
        connect(setting, &Setting::SettingChanged, this, &DiscordPresence::schedule);
        connect(setting, &Setting::settingReset, this, &DiscordPresence::schedule);
    }
}

const QStringList& DiscordPresence::settingIds()
{
    static const QStringList ids = {
        QStringLiteral("DiscordPresenceEnabled"), QStringLiteral("DiscordClientId"),    QStringLiteral("DiscordDetail"),
        QStringLiteral("DiscordShowLauncher"),    QStringLiteral("DiscordShowName"),    QStringLiteral("DiscordShowVersion"),
        QStringLiteral("DiscordShowLoader"),      QStringLiteral("DiscordShowElapsed"), QStringLiteral("DiscordShowPlaytime"),
        QStringLiteral("DiscordShowIcon"),        QStringLiteral("DiscordShowButton"),  QStringLiteral("DiscordShowGetPortal"),
        QStringLiteral("DiscordLine1"),           QStringLiteral("DiscordLine2"),
    };
    return ids;
}

PortalDiscord::Choices DiscordPresence::choices()
{
    SettingsObject* s = APPLICATION->settings();
    PortalDiscord::Choices out;
    out.justMinecraft = s->get("DiscordDetail").toString() == QLatin1String("minecraft");
    out.launcher = s->get("DiscordShowLauncher").toBool();
    out.name = s->get("DiscordShowName").toBool();
    out.version = s->get("DiscordShowVersion").toBool();
    out.loader = s->get("DiscordShowLoader").toBool();
    out.elapsed = s->get("DiscordShowElapsed").toBool();
    out.playtime = s->get("DiscordShowPlaytime").toBool();
    out.icon = s->get("DiscordShowIcon").toBool();
    out.button = s->get("DiscordShowButton").toBool();
    out.getPortal = s->get("DiscordShowGetPortal").toBool();
    out.line1 = s->get("DiscordLine1").toString();
    out.line2 = s->get("DiscordLine2").toString();
    // Pictures belong to an application. Somebody's own does not have Portal's, and Discord draws a hole for one it cannot find.
    out.portalArt = hasBuiltInId() && applicationId() == BuildConfig.DISCORD_APPLICATION_ID;
    return out;
}

QString DiscordPresence::applicationId()
{
    const QString own = APPLICATION->settings()->get("DiscordClientId").toString().trimmed();
    return PortalDiscord::isApplicationId(own) || !hasBuiltInId() ? own : BuildConfig.DISCORD_APPLICATION_ID;
}

bool DiscordPresence::hasBuiltInId()
{
    return PortalDiscord::isApplicationId(BuildConfig.DISCORD_APPLICATION_ID);
}

void DiscordPresence::start()
{
    if (m_started || scripted())
        return;
    m_started = true;
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, &DiscordPresence::focusChanged);
    schedule();
}

void DiscordPresence::shutdown()
{
    m_started = false;
    m_settle.stop();
    m_awayTimer.stop();
    if (m_link)
        m_link->clear(true);
}

void DiscordPresence::watch(BaseInstance* instance)
{
    connect(instance, &BaseInstance::minecraftRunningChanged, this, &DiscordPresence::gameChanged, Qt::UniqueConnection);
    connect(instance, &BaseInstance::asideChanged, this, &DiscordPresence::asideChanged, Qt::UniqueConnection);
}

void DiscordPresence::gameChanged(bool up)
{
    auto* instance = qobject_cast<BaseInstance*>(sender());
    if (!instance)
        return;
    if (!up) {
        gameOver(instance->id());
        return;
    }
    gameUp(instance);
}

// Set aside, nobody plays it.
void DiscordPresence::asideChanged(bool aside)
{
    auto* instance = qobject_cast<BaseInstance*>(sender());
    if (instance && aside)
        gameOver(instance->id());
    else if (instance && instance->isRunning())
        gameUp(instance);
}

void DiscordPresence::gameUp(BaseInstance* instance)
{
    const QString id = instance->id();
    m_running.removeIf([&id](const Running& running) { return running.id == id; });
    Running running;
    running.instance = instance;
    running.id = id;
    running.startedAt = QDateTime::currentSecsSinceEpoch();
    running.playedSeconds = instance->settings()->get("totalTimePlayed").toLongLong();
    m_running.append(running);

    // Renamed, or hidden from Discord, while its game runs.
    connect(instance, &BaseInstance::propertiesChanged, this, &DiscordPresence::schedule, Qt::UniqueConnection);
    if (const Setting* hide = instance->settings()->getSetting(kHideSetting).get()) {
        connect(hide, &Setting::SettingChanged, this, &DiscordPresence::schedule, Qt::UniqueConnection);
        connect(hide, &Setting::settingReset, this, &DiscordPresence::schedule, Qt::UniqueConnection);
    }
    schedule();
    if (m_link)
        m_link->nudge();
}

void DiscordPresence::gameOver(const QString& instanceId)
{
    if (m_running.removeIf([&instanceId](const Running& running) { return running.id == instanceId; }) == 0)
        return;
    // Whoever just left a game is here, whatever was in front while it ran.
    m_away = false;
    if (m_awayTimer.isActive() || (m_started && QGuiApplication::applicationState() != Qt::ApplicationActive))
        m_awayTimer.start();
    schedule();
}

void DiscordPresence::focusChanged(Qt::ApplicationState state)
{
    if (!APPLICATION->settings()->get("DiscordPresenceEnabled").toBool())
        return;
    if (state != Qt::ApplicationActive) {
        if (!m_away && !m_awayTimer.isActive())
            m_awayTimer.start();
    } else {
        m_awayTimer.stop();
        m_away = false;
        if (m_link)
            m_link->nudge();
    }
    // Also when nothing about being away changed: the last window may just have closed, or the first one opened.
    schedule();
}

void DiscordPresence::setPackLookup(PackLookup lookup)
{
    m_lookup = std::move(lookup);
    if (m_lookup)
        schedule();
}

DiscordPresence::Pack DiscordPresence::pack(const QString& type, const QString& project) const
{
    return m_lookup && !type.isEmpty() && !project.isEmpty() ? m_lookup(type, project) : Pack();
}

void DiscordPresence::schedule()
{
    // Off, and nothing to take down: not even a timer.
    if (!m_started || (m_status == Status::Off && !APPLICATION->settings()->get("DiscordPresenceEnabled").toBool()))
        return;
    if (!m_settle.isActive())
        m_settle.start();
}

void DiscordPresence::refresh()
{
    const bool on = m_started && APPLICATION->settings()->get("DiscordPresenceEnabled").toBool();
    const QString id = on ? applicationId() : QString();
    if (!on || !PortalDiscord::isApplicationId(id)) {
        if (!on) {
            m_awayTimer.stop();
            m_away = false;
        }
        if (m_link)
            m_link->clear();
        setStatus(on ? Status::NoId : Status::Off);
        return;
    }

    const PortalDiscord::Card card = PortalDiscord::cardFor(choices(), situation());
    if (!m_link) {
        if (card.isEmpty()) {
            setStatus(Status::Quiet);
            return;
        }
        m_link = new PortalDiscord::Link(this);
        connect(m_link, &PortalDiscord::Link::statusChanged, this, [this] {
            using LinkStatus = PortalDiscord::Link::Status;
            switch (m_link->status()) {
                case LinkStatus::Idle:
                    // refresh() knows why there is nothing to show.
                    break;
                case LinkStatus::Waiting:
                    setStatus(Status::Waiting);
                    break;
                case LinkStatus::Live:
                    setStatus(Status::Live);
                    break;
                case LinkStatus::Refused:
                    setStatus(Status::Refused);
                    break;
            }
        });
    }
    if (card.isEmpty()) {
        m_link->clear();
        setStatus(Status::Quiet);
        return;
    }
    m_link->show(id, PortalDiscord::activityJson(card), PortalDiscord::activityJson(card, PortalDiscord::Dress::Plain));
}

PortalDiscord::Situation DiscordPresence::situation() const
{
    PortalDiscord::Situation now;
    for (const Running& running : m_running) {
        if (running.instance)
            now.games.append(gameFor(running));
    }
    if (windowShown())
        now.launcher = m_away ? PortalDiscord::Launcher::Away : PortalDiscord::Launcher::Open;
    return now;
}

PortalDiscord::Game DiscordPresence::gameFor(const Running& running) const
{
    BaseInstance* instance = running.instance;
    PortalDiscord::Game game;
    game.startedAt = running.startedAt;
    game.hidden = instance->settings()->get(kHideSetting).toBool();
    // What is hidden is not even looked at.
    if (game.hidden)
        return game;
    game.name = PrivateServers::nameWithout(instance->name());
    if (game.name.isEmpty())
        game.name = QStringLiteral("Minecraft");
    game.playedSeconds = running.playedSeconds;
    if (auto* minecraft = qobject_cast<MinecraftInstance*>(instance)) {
        PackProfile* profile = minecraft->getPackProfile();
        if (profile && profile->isLoaded()) {
            game.version = profile->getComponentVersion(QStringLiteral("net.minecraft"));
            game.loader = loaderOf(profile);
        }
    }
    if (instance->isManagedPack()) {
        const Pack known = pack(instance->getManagedPackType(), instance->getManagedPackID());
        game.packTitle = known.title.isEmpty() ? PrivateServers::nameWithout(instance->getManagedPackName()) : known.title;
        game.packIcon = known.icon;
        game.packPage = known.page;
    }
    return game;
}

void DiscordPresence::setStatus(Status status)
{
    if (status == m_status)
        return;
    m_status = status;
    emit statusChanged();
}
