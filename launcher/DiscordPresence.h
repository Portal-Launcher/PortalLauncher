// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 */

#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>

#include "discord/PresenceCard.h"

class BaseInstance;

namespace PortalDiscord {
class Link;
}

/** What friends on Discord see: the game being played, or that the launcher is
 *  open. This class gathers what the launcher knows and when it changed;
 *  discord/PresenceCard turns that into a card and discord/DiscordLink talks to
 *  the Discord app on this PC. No SDK is involved.
 *
 *  Off until DiscordPresenceEnabled is switched on. While it is off there is no
 *  socket and no timer, only a note of which games are up, so that switching it
 *  on in the middle of one shows the right time. Nothing is polled: every
 *  update starts from a signal. Failures are silent and never reach a game.
 */
class DiscordPresence : public QObject {
    Q_OBJECT

   public:
    enum class Status {
        Off,
        /// on, but there is no application ID to appear under
        NoId,
        /// on, and there is nothing to show right now
        Quiet,
        /// Discord is not running, or has not answered yet
        Waiting,
        Live,
        /// Discord does not know the application ID
        Refused
    };

    /** What a modpack's own site says about it. */
    struct Pack {
        QString title;
        /// the square picture
        QString icon;
        QString page;
    };
    using PackLookup = std::function<Pack(const QString& type, const QString& project)>;

    static DiscordPresence* get();

    /** The launcher is up. Before this nothing is sent. */
    void start();
    /** An instance is about to launch: its game counts from when the process itself is up. */
    void watch(BaseInstance* instance);
    /** An instance stopped, however that came about. */
    void gameOver(const QString& instanceId);
    /** Takes the status down for good; the launcher is closing. */
    void shutdown();

    /** Where titles and pictures of modpacks come from. Owned by whoever sets it, who also takes it back with an empty one. */
    void setPackLookup(PackLookup lookup);
    /** The same, for the settings page's example. Empty when nothing is known. */
    Pack pack(const QString& type, const QString& project) const;
    /** Something the lookup answers has changed. */
    void packsChanged() { schedule(); }

    Status status() const { return m_status; }

    /** What the person chose, read from the settings. */
    static PortalDiscord::Choices choices();
    /** The application the status appears under: the person's own when one is filled in, else the one this build carries. */
    static QString applicationId();
    /** This build carries an application ID, so nobody has to fill one in. */
    static bool hasBuiltInId();
    /** Every setting that has a say in the card or in whether there is one. */
    static const QStringList& settingIds();

   signals:
    void statusChanged();

   private:
    explicit DiscordPresence(QObject* parent = nullptr);

    struct Running {
        QPointer<BaseInstance> instance;
        QString id;
        qint64 startedAt = 0;  // unix seconds
        qint64 playedSeconds = 0;
    };

    void gameChanged(bool up);
    void asideChanged(bool aside);
    void gameUp(BaseInstance* instance);
    void focusChanged(Qt::ApplicationState state);
    void schedule();
    void refresh();
    PortalDiscord::Situation situation() const;
    PortalDiscord::Game gameFor(const Running& running) const;
    void setStatus(Status status);

    QList<Running> m_running;  // oldest first
    PackLookup m_lookup;
    PortalDiscord::Link* m_link = nullptr;
    Status m_status = Status::Off;
    bool m_started = false;
    bool m_away = false;
    QTimer m_settle;     // several changes at once become one card
    QTimer m_awayTimer;  // runs only while another program is in front
};
