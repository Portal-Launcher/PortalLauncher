// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

#include <functional>

#include "PcParts.h"
#include "home/HomeSessions.h"
#include "PlaySession.h"

namespace PortalAccount {

class Account;
class AccountStore;
class Later;

// An instance as it was when it was played, for its description in the statistics.
struct InstanceFacts {
    QString key;     // instanceKey()
    QString root;    // where the game runs
    QString folder;  // the instance's own folder
    QString pack;
    QJsonObject source;
    QString minecraft;
    QString loader;
    QString loaderVersion;
    // The mods that were loaded.
    QList<ModRef> mods;
};

// The instance as the `instances` section describes it: {instance, created, pack, source, minecraft, loader,
// loaderVersion, mods, resourcepacks, shaderpacks, shader}. Reads the instance's folders: never on the thread the
// window draws on.
QJsonObject describeInstance(const InstanceFacts& facts);

// The PC as the `setup` section describes it, the part that takes a moment to find out: {osBuild, ramGb, cores,
// gpu}. On a worker. The displays and their scaling are added on the window's own thread when it is sent.
QJsonObject setupOfThisPc();

// What the statistics keep beside the sessions, for the player's year and for the admin: the instances that were
// played (only when they changed), how often the launcher's features were used each day, the PC (once after the
// sign-in, whether anything was played or not, and when it changes), and each start of the game with what it ran on.
// All of it waits on this PC in the account's notes and goes with the next round of what can wait (Later), only
// the instances while the account keeps its year, feature use and the PC only while its owner helps make Portal
// better, and the names of its processor and graphics cards only after a yes to words that say so. Nothing here reads a file on the window's thread.
class PlayLedger : public QObject {
    Q_OBJECT
   public:
    PlayLedger(Account* account, Later* later, std::function<bool(const QString& account)> wanted, std::function<bool(const QString& account)> helps,
               std::function<bool(const QString& account)> names, QObject* parent = nullptr);
    ~PlayLedger() override;

    // Counts a use of one of the launcher's features for today, for the account signed in. Does nothing before the
    // launcher has statistics running, for a name not on the list, or while the player does not help make Portal better.
    static void count(const QString& name, int times = 1);
    // Something that did not work, for how often that happens and why: `what` is install, update, import, signin or join,
    // `problem` the launcher's own word for the reason (offline, diskFull, ...). One it has no word for is "other". What
    // was being installed, and what an error said, is never part of it.
    static void failed(const QString& what, const QString& problem = {});
    // The reason the service counts a problem as.
    static QString reasonOf(const QString& problem);
    // A search in one part of the launcher ("discover", "library", "settings", "palette") going from `before` to `now`: counted once
    // for each new search, with where it was. Never what was typed.
    static void searched(const QString& where, const QString& before, const QString& now);
    // Whether a search box going from `before` to `now` is a new search, not the same one typed further.
    static bool newSearch(const QString& before, const QString& now);
    // The use an accent colour counts as: accent.<name> for one of the launcher's own, accent.custom otherwise.
    static QString accentUse(const QString& color);
    // The names the service knows. Anything else is never counted.
    static bool knownUse(const QString& name);

    void used(const QString& name, int times = 1);
    // The instance as it was played. Waits to be sent only when it differs from what the service last took.
    void describe(const QString& account, const QJsonObject& instance);
    // The player's year was turned off: no instance that waited is sent.
    void clearInstances(const QString& account);
    // They do not help make Portal better, or not any more: no feature use, no start and no word on the PC that waited
    // is sent.
    void clearHelp(const QString& account);
    // No, or not any more, to the names of the processor and the graphics cards.
    void clearNames(const QString& account);
    // The starts that wait forget which pack it was: that goes only with the play statistics.
    void clearSources(const QString& account);

    // How far somebody got who has not played yet: "play" when Play is pressed, "up" when a game came up. The first
    // time of each is kept. What stopped a start counts until one comes up.
    void step(const QString& account, const QString& name, qint64 at = 0);
    // When the first of these sessions that got into the game began; 0 when none did.
    static qint64 firstUp(const QList<Portal::Home::Session>& sessions, qint64 now);
    void stoppedAt(const QString& account, const QString& why);
    // A start of the game: {id, at, minecraft, loader, memoryMb, java, ended, launchMs, gpu, server}. What the PC is
    // goes along. More about it can come until it is sent.
    void start(const QString& account, const QJsonObject& one);
    // The same start with what the PC is, as far as this account lets it be said. What it says already stays.
    QJsonObject withPc(const QString& account, QJsonObject one) const;
    void amendStart(const QString& account, const QString& id, const QJsonObject& more);
    // The graphics card a game ran on.
    void usedCard(const QString& account, const QString& name);
    // The parts of this PC as they are named, once they were asked for; nothing before.
    const PcParts& parts() const { return m_parts; }
    // Whether what "Help make Portal better" sends has been on the screen here, for this account: in setup, in Settings or
    // in the message in the window. A yes from before more was sent, or given somewhere else, sends nothing until then.
    static bool told(AccountStore& box, const QString& account);
    // The statistics were deleted: what the service had is gone too, so every instance is described again.
    void forget(const QString& account);

    // For tests: the day feature use is counted on, and what the PC is.
    void setToday(std::function<QString()> today) { m_today = std::move(today); }
    void setSetup(const QJsonObject& setup) { m_setup = setup; }
    void setParts(const PcParts& parts);
    void setFirstPlayed(std::function<qint64()> first) { m_firstPlayed = std::move(first); }

   private:
    void addSections();
    // The PC as it goes to the service now, with its mark: a hash of all of it. Empty while something is not known yet.
    QJsonObject setupNow(const QString& account);
    void findParts();
    // The account was read: what it says of the PC it has of this sign-in.
    void hearHeld();

    Account* m_service;
    Later* m_later;
    std::function<bool(const QString&)> m_wanted;
    std::function<bool(const QString&)> m_helps;
    std::function<bool(const QString&)> m_names;
    std::function<QString()> m_today;
    std::function<qint64()> m_firstPlayed;
    QJsonObject m_setup;
    PcParts m_parts;
    bool m_partsKnown = false;
    bool m_partsAsked = false;
    // The mark of the PC the service has, the one it refused, and until when it is not offered again at once.
    QString m_held;
    QString m_refused;
    // What the account last said of it, and whether the names went along then.
    QString m_heardOf;
    QString m_heard;
    bool m_named = false;
    qint64 m_askAgainAt = 0;
};

}  // namespace PortalAccount
