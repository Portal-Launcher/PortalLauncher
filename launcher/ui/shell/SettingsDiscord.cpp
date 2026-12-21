// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsDiscord.h"

#include <QDateTime>

#include "Application.h"
#include "DiscordPresence.h"
#include "InstanceItem.h"
#include "InstancePackArt.h"
#include "ShellLibrary.h"
#include "discover/DiscoverParse.h"
#include "minecraft/MinecraftInstance.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

// How long the game in the example has been going.
constexpr qint64 kExampleSeconds = 42 * 60 + 17;

// The name of one of Portal's pictures as it is, an address as a source the page can draw.
QString pictureSource(const QString& image)
{
    return image.startsWith(QLatin1String("https://")) ? Discovery::imageUrl(image) : image;
}

}  // namespace

SettingsDiscord::SettingsDiscord(Library* library, QObject* parent) : QObject(parent), m_library(library)
{
    for (const QString& id : DiscordPresence::settingIds()) {
        const Setting* setting = APPLICATION->settings()->getSetting(id).get();
        if (!setting)
            continue;
        connect(setting, &Setting::SettingChanged, this, &SettingsDiscord::changed);
        connect(setting, &Setting::settingReset, this, &SettingsDiscord::changed);
    }
    // Another game may be the last one played now, and a pack's picture may have arrived.
    connect(m_library, &Library::changed, this, &SettingsDiscord::changed);
    connect(m_library->packArt(), &PackArt::answered, this, &SettingsDiscord::changed);
    connect(DiscordPresence::get(), &DiscordPresence::statusChanged, this, &SettingsDiscord::statusChanged);
}

void SettingsDiscord::setScene(const QString& scene)
{
    if (scene == m_scene)
        return;
    m_scene = scene;
    emit changed();
}

PortalDiscord::Game SettingsDiscord::example() const
{
    PortalDiscord::Game game;
    game.startedAt = QDateTime::currentSecsSinceEpoch() - kExampleSeconds;

    const InstanceItem* last = nullptr;
    for (const InstanceItem* item : m_library->instances()) {
        // One that is hidden from Discord is no example of what is shown there.
        if (!item->instance() || !item->versionKnown() || item->instance()->settings()->get("HideFromDiscord").toBool())
            continue;
        if (!last || item->lastPlayed() > last->lastPlayed())
            last = item;
    }
    if (!last) {
        game.name = tr("My modpack");
        game.version = QStringLiteral("1.21.4");
        game.loader = QStringLiteral("Fabric");
        game.playedSeconds = 42 * 3600;
        return game;
    }
    game.name = last->name();
    game.version = last->mcVersion();
    if (last->loader() != QLatin1String("Vanilla"))
        game.loader = last->loader();
    game.playedSeconds = last->playtime();
    const QVariantMap pack = last->pack();
    game.packTitle = pack.value(QStringLiteral("title")).toString();
    const DiscordPresence::Pack known = DiscordPresence::get()->pack(last->packType(), last->packProject());
    game.packIcon = known.icon;
    game.packPage = known.page;
    return game;
}

QVariantMap SettingsDiscord::card() const
{
    PortalDiscord::Situation now;
    if (m_scene == QLatin1String("game"))
        now.games.append(example());
    else
        now.launcher = m_scene == QLatin1String("away") ? PortalDiscord::Launcher::Away : PortalDiscord::Launcher::Open;
    const PortalDiscord::Card card = PortalDiscord::cardFor(DiscordPresence::choices(), now);
    const bool byDetails = card.headline == PortalDiscord::Card::Headline::Details && !card.details.isEmpty();
    return { { QStringLiteral("empty"), card.isEmpty() },
             { QStringLiteral("details"), card.details },
             { QStringLiteral("state"), card.state },
             { QStringLiteral("elapsed"), card.startedAt > 0 ? QStringLiteral("%1:%2").arg(kExampleSeconds / 60).arg(kExampleSeconds % 60, 2, 10, QLatin1Char('0')) : QString() },
             { QStringLiteral("picture"), pictureSource(card.largeImage) },
             { QStringLiteral("pictureText"), card.largeText },
             { QStringLiteral("badge"), pictureSource(card.smallImage) },
             { QStringLiteral("badgeText"), card.smallText },
             { QStringLiteral("button"), card.buttonLabel },
             { QStringLiteral("button2"), card.getLabel },
             { QStringLiteral("listed"), byDetails ? card.details : QString() } };
}

QString SettingsDiscord::plainLine1() const
{
    PortalDiscord::Choices choices = DiscordPresence::choices();
    choices.line1.clear();
    return PortalDiscord::cardFor(choices, { { example() }, PortalDiscord::Launcher::Closed }).details;
}

QString SettingsDiscord::plainLine2() const
{
    PortalDiscord::Choices choices = DiscordPresence::choices();
    choices.line2.clear();
    return PortalDiscord::cardFor(choices, { { example() }, PortalDiscord::Launcher::Closed }).state;
}

QString SettingsDiscord::status() const
{
    switch (DiscordPresence::get()->status()) {
        case DiscordPresence::Status::Off:
            return QStringLiteral("off");
        case DiscordPresence::Status::NoId:
            return QStringLiteral("noId");
        case DiscordPresence::Status::Quiet:
            return QStringLiteral("quiet");
        case DiscordPresence::Status::Waiting:
            return QStringLiteral("waiting");
        case DiscordPresence::Status::Live:
            return QStringLiteral("live");
        case DiscordPresence::Status::Refused:
            return QStringLiteral("refused");
    }
    return {};
}

bool SettingsDiscord::builtInId() const
{
    return DiscordPresence::hasBuiltInId();
}

bool SettingsDiscord::portalApplication() const
{
    return DiscordPresence::choices().portalArt;
}

}  // namespace Portal
