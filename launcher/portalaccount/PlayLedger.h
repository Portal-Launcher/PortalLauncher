// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

#include <functional>

#include "PlaySession.h"

namespace PortalAccount {

class Account;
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
// played (only when they changed), how often the launcher's features were used each day, and the PC once a day.
// All of it waits on this PC in the account's notes and goes with the next round of what can wait (Later), only
// the instances while the account keeps its year, feature use and the PC only while its owner helps make Portal
// better. Nothing here reads a file on the window's thread.
class PlayLedger : public QObject {
    Q_OBJECT
   public:
    PlayLedger(Account* account, Later* later, std::function<bool(const QString& account)> wanted, std::function<bool(const QString& account)> helps,
               QObject* parent = nullptr);
    ~PlayLedger() override;

    // Counts a use of one of the launcher's features for today, for the account signed in. Does nothing before the
    // launcher has statistics running, for a name not on the list, or while the player does not help make Portal better.
    static void count(const QString& name, int times = 1);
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
    // They do not help make Portal better, or not any more: no feature use that waited is sent.
    void clearUses(const QString& account);
    // The statistics were deleted: what the service had is gone too, so every instance is described again.
    void forget(const QString& account);

    // For tests: the day feature use is counted on, and what the PC is.
    void setToday(std::function<QString()> today) { m_today = std::move(today); }
    void setSetup(const QJsonObject& setup) { m_setup = setup; }

   private:
    void addSections();

    Account* m_service;
    Later* m_later;
    std::function<bool(const QString&)> m_wanted;
    std::function<bool(const QString&)> m_helps;
    std::function<QString()> m_today;
    QJsonObject m_setup;
};

}  // namespace PortalAccount
