// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>

#include <functional>

#include "discover/WorldModsFind.h"
#include "minecraft/WorldModList.h"
#include "portalaccount/SameMods.h"

class BaseInstance;
class Task;

namespace Portal {

class App;
class DiscoverJob;
class Library;
class Window;

// On the way into a friend's world: what it runs is known, and the game has not been started yet. Compares it with
// what is here and lets the game go when that is good enough. When it is not, says what is missing, and with one
// press puts the same mods into an instance of its own for that friend, never into one the player made.
//
// Nothing is fetched before the player has seen what it is and said yes, and nothing that Modrinth or CurseForge
// do not list (WorldModsFind). It knows nothing of connections: whoever brings the list hears when the game can
// go, or that it will not, and says when the world has closed.
class JoinMods : public QObject {
    Q_OBJECT
    // "" (nothing on screen), "asking" (the sites are being asked), "offer", "getting", "byHand", "failed", and of the
    // pack itself: "version" (the friend plays another version of it), "update" (a shared pack's newest version was
    // left out here), "rules" (the same mods, but scripts or datapacks somebody changed by hand)
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(QString friendName READ friendName NOTIFY changed)
    Q_PROPERTY(QString friendUuid READ friendUuid NOTIFY changed)
    // A world friends keep going together, by its own name; empty for one a friend has open.
    Q_PROPERTY(QString worldName READ worldName NOTIFY changed)
    // What the world runs: "Fabric 1.21.1".
    Q_PROPERTY(QString game READ game NOTIFY changed)
    // [{ name, version, have, size, where: "modrinth"|"curseforge"|"page"|"notListed"|"unknown", looks, left, page }], what the player has to do something about first.
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    // How many of them can be fetched, how many bytes that is, and how many cannot.
    Q_PROPERTY(int fetchable READ fetchable NOTIFY changed)
    Q_PROPERTY(double bytes READ bytes NOTIFY changed)
    Q_PROPERTY(int byHand READ byHand NOTIFY changed)
    Q_PROPERTY(int notListed READ notListed NOTIFY changed)
    Q_PROPERTY(int unknown READ unknown NOTIFY changed)
    // Mods that only change what the friend sees. They come along unless they are switched off here.
    Q_PROPERTY(int looks READ looks NOTIFY changed)
    Q_PROPERTY(bool withLooks READ withLooks WRITE setWithLooks NOTIFY changed)
    // The instance is on another build of the loader than the world and gets the world's: "Fabric 0.16.9". Empty when not.
    Q_PROPERTY(QString loaderNow READ loaderNow NOTIFY changed)
    Q_PROPERTY(QString loaderThen READ loaderThen NOTIFY changed)
    // The instance they go into, and whether it is there already.
    Q_PROPERTY(QString target READ target NOTIFY changed)
    Q_PROPERTY(bool targetNew READ targetNew NOTIFY changed)
    // The one the player chose, for going in as it is. Empty when there is none that could.
    Q_PROPERTY(QString chosen READ chosen NOTIFY changed)
    // "version": the friend's published version of the pack, what its author calls it, and the one here.
    Q_PROPERTY(QString packWanted READ packWanted NOTIFY changed)
    Q_PROPERTY(QString theirVersion READ theirVersion NOTIFY changed)
    Q_PROPERTY(QString myVersion READ myVersion NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressed)
    Q_PROPERTY(QString stage READ stage NOTIFY progressed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // Files to fetch by hand: [{ id, title, name, url, state: "needed"|"found" }]
    Q_PROPERTY(QVariantList manual READ manual NOTIFY changed)

   public:
    static JoinMods* of(Window* window);

    struct Way {
        QString friendId;
        QString friendName;
        QString friendUuid;
        // For a world friends keep going together. It is opened here, so the mods have to be the very same ones, and
        // `friendId` is then a name for the world and no person's.
        QString worldName;
        // Going in as it is, for the one who may change the world by it. Without this, a named world can't be.
        std::function<void(const QString& instanceId)> anyway;
        // The instance the player chose; empty when they have none for this game.
        QString instanceId;
        // They said so themselves; otherwise it is the best guess, and stands only when it fits.
        bool sure = false;
        // The game can go, with this instance.
        std::function<void(const QString& instanceId)> go;
        // It will not: the player turned back.
        std::function<void()> back;
        // 0 to 100 while mods are fetched, in steps worth telling somebody about.
        std::function<void(int percent)> getting;
        // There is something to decide. The player may be looking elsewhere. `mods`: about mods they do not have.
        std::function<void(bool mods)> asks;
    };
    void look(const Way& way, const PortalAccount::WorldMods& world);
    // The visit is over, whatever ended it: what the player said yes to was for this world, so nothing more is fetched.
    void closed(const QString& friendId);

    QString phase() const { return m_phase; }
    QString friendName() const { return m_way.friendName; }
    QString friendUuid() const { return m_way.friendUuid; }
    QString worldName() const { return m_way.worldName; }
    QString game() const;
    QVariantList rows() const { return m_rows; }
    int fetchable() const { return m_fetchable; }
    double bytes() const { return static_cast<double>(m_bytes); }
    int byHand() const { return m_byHand; }
    int notListed() const { return m_notListed; }
    int unknown() const { return m_unknown; }
    int looks() const { return static_cast<int>(m_looks); }
    bool withLooks() const { return m_withLooks; }
    void setWithLooks(bool with);
    QString loaderNow() const;
    QString loaderThen() const;
    QString target() const { return m_targetName; }
    bool targetNew() const { return m_targetId.isEmpty(); }
    QString chosen() const;
    QString packWanted() const { return m_world.pack; }
    QString theirVersion() const { return m_world.packVersion; }
    QString myVersion() const { return m_chosen.packVersion; }
    double progress() const { return m_progress; }
    QString stage() const { return m_stage; }
    QString problem() const { return m_problem; }
    QVariantList manual() const;

    // Yes to what is on screen.
    Q_INVOKABLE void get();
    // With the instance as it is.
    Q_INVOKABLE void goAnyway();
    Q_INVOKABLE void turnBack();
    // After a failure, or when a site did not answer.
    Q_INVOKABLE void again();
    Q_INVOKABLE void openPage(const QString& address);
    // Shows it with a made-up list, for scripted runs.
    Q_INVOKABLE void lab(const QVariantMap& command);

   signals:
    void changed();
    void progressed();

   private:
    JoinMods(Window* window, Library* library, App* app);

    struct Here {
        QString id;
        WorldModList::Of of;
        // Made by Portal for this friend.
        bool ours = false;
        // Files in it that Portal put there for this friend and that the world runs no longer.
        int leftOver = 0;
        // The same shared pack.
        bool shared = false;
        // The same shared pack, whose newest version the player left out.
        bool leftOut = false;
        // The published pack it is, and its version by name.
        QString pack = {};
        QString packVersion = {};
        QString rules = {};
        PortalAccount::ModsApart apart;
    };
    static WorldModList::Of ofInstance(BaseInstance* instance);
    bool sameGame(const WorldModList::Of& here) const;
    QString placeName() const;
    bool rulesApart(const Here& here) const;
    void ask(const QString& phase);
    void updateShared();
    void compared(QList<Here> all);
    void askSites();
    void offer();
    void count();
    void prepare();
    void make();
    void fill(const QString& instanceId);
    void watchJob();
    void fail(const QString& why);
    void setPhase(const QString& phase);
    void setProgress(const QString& stage, double progress);
    void go(const QString& instanceId);
    void clear();
    // The instance made for this friend has another build of the loader than the world.
    bool loaderMoves() const;

    Library* m_library;
    App* m_app;
    Way m_way;
    PortalAccount::WorldMods m_world;
    // Counts the ways: an answer to an earlier one says nothing any more.
    int m_turn = 0;
    QString m_phase;
    Here m_chosen;
    // Where they go: an instance made for this friend before, or none yet.
    Here m_into;
    QString m_targetId;
    QString m_targetName;
    QList<Discovery::WorldMatch> m_matches;
    QHash<QString, QString> m_haveInstead;
    QStringList m_looksOnly;
    QVariantList m_rows;
    int m_fetchable = 0;
    qint64 m_bytes = 0;
    int m_byHand = 0;
    int m_notListed = 0;
    int m_unknown = 0;
    qsizetype m_looks = 0;
    bool m_withLooks = true;
    double m_progress = 0;
    int m_toldPercent = -1;
    QString m_stage;
    QString m_problem;
    QPointer<Discovery::WorldModsFind> m_find;
    QPointer<DiscoverJob> m_job;
    // Different scripts the player said to go in with: whose, theirs and the ones here. Not asked again while Portal runs.
    QStringList m_rulesFine;
    // What the last job fetches and where to. It goes on when the world closes, and is picked up when they come back.
    QPointer<DiscoverJob> m_lastJob;
    QStringList m_lastFiles;
    QPointer<Task> m_making;
    // A scripted run shows the files to fetch by hand without a download behind them.
    QVariantList m_labManual;
};

}  // namespace Portal
