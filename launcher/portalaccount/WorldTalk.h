// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>
#include <optional>

#include "SameMods.h"

namespace PortalAccount {

class PeerLink;

// What two launchers say to each other beside the game, on the link of a friend who was let in: the friend's asks
// what the world runs, the host's answers, and hears how far the friend's download is. One of these for one link.
// It decides nothing about who may come in.

// The host's side.
class HostTalk : public QObject {
    Q_OBJECT
   public:
    // At most this often for one link, however often it is asked.
    static constexpr int kAnswers = 2;
    // How long a friend may fetch mods with the door held open for them.
    static constexpr int kPatience = 30 * 60 * 1000;

    // `stillIn` is asked before every answer: whether the friend at the other end is still let into this world.
    HostTalk(PeerLink* link, std::function<bool()> stillIn, QObject* parent);

    // What the world runs, taken once when it was opened. Nothing: the player keeps it to themselves, or there is
    // none to tell. Until this was called a question waits, and the friend is told that the answer is coming.
    void setWorld(const std::optional<WorldMods>& world, const QString& sharedPackId);
    // 0 to 99 while the friend fetches mods, else -1.
    int getting() const { return m_getting; }
    // They were told what the world runs and did not say yet how they go on.
    bool looking() const { return m_looking; }
    // Their game got here, so nobody is waited for any more.
    void arrived();

   signals:
    // Either of the two above is another now.
    void gettingChanged(int percent);
    // Asked what the world runs or fetched it, and half an hour later their game was still not here.
    void tookTooLong();
    // It said what no launcher says; the link is worth nothing.
    void nonsense();

   private:
    void hear(const QByteArray& words);
    void answer();
    void say(const QList<QByteArray>& words);
    void setGetting(int percent);

    QPointer<PeerLink> m_link;
    std::function<bool()> m_stillIn;
    bool m_known = false;
    std::optional<WorldMods> m_world;
    QString m_sharedPack;
    bool m_asked = false;
    bool m_saidSoon = false;
    int m_answers = 0;
    int m_getting = -1;
    bool m_looking = false;
    bool m_arrived = false;
    QTimer m_patience;
};

// The friend's side. Asks as soon as it is made; make it when the link is ready.
class GuestTalk : public QObject {
    Q_OBJECT
   public:
    explicit GuestTalk(PeerLink* link, QObject* parent);

    // For the host to see beside the name. Only steps of five are sent.
    void getting(int percent);

   signals:
    // Once: what the world runs. Nothing when the host does not say, is an older Portal, or said something odd;
    // then the game goes in as it always did.
    void heard(const std::optional<PortalAccount::WorldMods>& world);

   private:
    void hear(const QByteArray& words);
    void finish(const std::optional<WorldMods>& world);

    QPointer<PeerLink> m_link;
    ModsHeard m_heard;
    QTimer m_patience;
    bool m_done = false;
    int m_told = -1;
};

}  // namespace PortalAccount
