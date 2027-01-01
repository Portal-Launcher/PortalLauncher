// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <functional>
#include <memory>

#include "moveversion/MoveNote.h"
#include "moveversion/MovePlan.h"
#include "moveversion/MoveWork.h"
#include "tasks/Task.h"
#include "updates/UpdateFacts.h"
#include "updates/UpdateScan.h"
#include "worldspace/WorldIds.h"

namespace MoveVersion {
class MoveCounts;
class MoveLook;
}

namespace Portal {

class Catalog;
class InstanceItem;
class Library;

// The moves that are under way. They go on when the page that started them is closed.
class MoveJobs : public QObject {
    Q_OBJECT

   public:
    struct Job {
        QString state;  // working, done, failed or stopped; empty for none
        QString way;    // copy, here, back or again
        QString goal;
        QString stage;
        double progress = -1;
        QString problem;
        QString madeId;
        MoveVersion::Note note;
        int found = 0;  // for again: how many were put in
        QPointer<Task> task;
    };

    static MoveJobs* get();

    const Job& of(const QString& instanceId) const;
    bool busy(const QString& instanceId) const { return of(instanceId).state == QLatin1String("working"); }
    // Empty when it is under way, else why it is not.
    QString copy(InstanceItem* item, const MoveVersion::Want& want, const QString& name);
    QString here(InstanceItem* item, const MoveVersion::Want& want);
    QString back(InstanceItem* item);
    // Puts these into the instance and switches them on.
    QString bring(InstanceItem* item, const MoveVersion::Plan& plan);
    void cancel(const QString& instanceId);
    // Somebody has seen how it ended.
    void forget(const QString& instanceId);

   signals:
    void changed(const QString& instanceId);

   private:
    explicit MoveJobs(QObject* parent) : QObject(parent) {}
    static QString notNow(const InstanceItem* item);
    void run(InstanceItem* item, const QString& way, const QString& goal, Task* task, const QString& title, std::function<void(Job&)> done);
    void handOver(QPointer<Library> library, const QString& fromId, const QString& madeId, int tries);

    QHash<QString, Job> m_jobs;
};

// Moving one instance to another Minecraft version or loader, for the window about it and the row on its page.
class InstanceMove : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(QObject* catalog READ catalog WRITE setCatalog NOTIFY instanceChanged)

    // What the instance has is being read, and files nobody wrote down are being looked up.
    Q_PROPERTY(bool reading READ reading NOTIFY changed)
    // offline, rateLimited, server or failed
    Q_PROPERTY(QString siteProblem READ siteProblem NOTIFY changed)
    // The mods that are on and that a site knows, and the ones nobody knows.
    Q_PROPERTY(int mods READ mods NOTIFY changed)
    Q_PROPERTY(int strangers READ strangers NOTIFY changed)
    // Worth a plan: there are mods, packs or worlds that a change does something to.
    Q_PROPERTY(bool worthPlan READ worthPlan NOTIFY changed)
    Q_PROPERTY(bool managed READ managed NOTIFY changed)
    // Somebody else's shared pack: what is changed in it is theirs to say.
    Q_PROPERTY(bool follower READ follower NOTIFY changed)

    // The versions worth offering with the chosen loader, newest first: [{ id, newer, ready, total }], `ready` -1 while unknown.
    Q_PROPERTY(QVariantList versions READ versions NOTIFY countsChanged)
    Q_PROPERTY(bool counting READ counting NOTIFY countsChanged)

    // "", "asking", "checking" (there is a plan, and the builds are being held against each other), "ready" or "failed"
    Q_PROPERTY(QString planState READ planState NOTIFY planChanged)
    // { minecraft, loader, loaderVersion, older, known, running, bytes, groups: [{ key, rows: [{ title, from, to, fromFull, toFull,
    // detail, page, off, type }] }], handLeft }
    Q_PROPERTY(QVariantMap plan READ plan NOTIFY planChanged)
    // [{ folder, name, version, stays, unsure, lines: [{ title, detail }] }]
    Q_PROPERTY(QVariantList worlds READ worlds NOTIFY worldsChanged)
    // "", "reading" or "done": what the worlds would lose
    Q_PROPERTY(QString lossState READ lossState NOTIFY worldsChanged)
    Q_PROPERTY(double lossProgress READ lossProgress NOTIFY worldsChanged)
    // Some world was last played in a newer version than the one that is looked at.
    Q_PROPERTY(bool worldsTooNew READ worldsTooNew NOTIFY worldsChanged)
    Q_PROPERTY(QString copyName READ copyName NOTIFY planChanged)

    // { state, way, goal, stage, progress, problem, madeId, found, canCancel, waiting: [{ title, text, page }], left: [name] }
    Q_PROPERTY(QVariantMap job READ job NOTIFY jobChanged)
    // What the instance remembers of its last move: { from, to, copyOf, waiting, left, seen, canBack }, or nothing.
    Q_PROPERTY(QVariantMap note READ note NOTIFY noteChanged)
    Q_PROPERTY(bool lookingAgain READ lookingAgain NOTIFY jobChanged)

   public:
    explicit InstanceMove(QObject* parent = nullptr);
    ~InstanceMove() override;

    static void registerTypes(const char* uri);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QObject* catalog() const;
    void setCatalog(QObject* catalog);

    bool reading() const { return m_reading; }
    QString siteProblem() const { return m_siteProblem; }
    int mods() const;
    int strangers() const;
    bool worthPlan() const;
    bool managed() const;
    bool follower() const;
    QVariantList versions() const;
    bool counting() const;
    QString planState() const { return m_planState; }
    QVariantMap plan() const;
    QVariantList worlds() const;
    QString lossState() const { return m_lossState; }
    double lossProgress() const { return m_lossProgress; }
    bool worldsTooNew() const;
    QString copyName() const;
    QVariantMap job() const;
    QVariantMap note() const;
    bool lookingAgain() const { return m_again != nullptr; }

    // Reads the instance, and counts for the loader it has.
    Q_INVOKABLE void open();
    // The window is closed: nothing more is asked of anybody.
    Q_INVOKABLE void close();
    Q_INVOKABLE void countFor(const QString& loader);
    // How one version stands that is not among `versions`: asks for it as well.
    Q_INVOKABLE void countAlso(const QString& minecraft);
    Q_INVOKABLE void look(const QString& minecraft, const QString& loader, const QString& loaderVersion);
    Q_INVOKABLE void dropPlan();
    Q_INVOKABLE void lookInDownloads();
    // `way` is "copy" or "here".
    Q_INVOKABLE void start(const QString& way, const QString& name, bool withWorlds);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void forget();
    Q_INVOKABLE void openPage(const QString& url) const;

    // For the row on the instance's page.
    Q_INVOKABLE void lookAgain();
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void markSeen();

   signals:
    void instanceChanged();
    void changed();
    void countsChanged();
    void planChanged();
    void worldsChanged();
    void jobChanged();
    void noteChanged();

   private:
    struct WorldRow {
        QString folder;
        QString name;
        QString savedBy;
        QString path;
        QVariantList lines;
        bool unsure = false;  // part of it could not be read
    };
    void read();
    void readWorlds();
    void readNote();
    void readLosses();
    void stopLosses();
    void count();
    QList<Updates::Place> places() const;
    QList<MoveVersion::Version> listed() const;
    bool tooNew(const WorldRow& world) const;
    MoveVersion::Note::Side now() const;
    void refuse(const QString& why);

    QPointer<InstanceItem> m_item;
    QPointer<Catalog> m_catalog;
    bool m_open = false;
    bool m_reading = false;
    bool m_wasRead = false;
    int m_turn = 0;
    QString m_siteProblem;
    QList<Updates::Have> m_haves;

    QString m_loader;  // the one that is counted for, as the player reads it
    QStringList m_also;
    MoveVersion::MoveCounts* m_counts = nullptr;
    QHash<QString, QPair<int, int>> m_known;  // loader and version -> ready, total

    QString m_planState;
    MoveVersion::Note::Side m_target;
    MoveVersion::MoveLook* m_look = nullptr;

    QList<WorldRow> m_worlds;
    QHash<QString, WorldSpace::WorldIds> m_ids;  // by world folder: read once while the window is open
    QHash<QByteArray, QString> m_spaces;         // whose a namespace is: the jar
    QString m_lossState;
    double m_lossProgress = 0;
    int m_lossTurn = 0;
    QString m_lossFor;
    std::shared_ptr<std::atomic_bool> m_lossStop;

    MoveVersion::Note m_note;
    bool m_canBack = false;
    MoveVersion::MoveLook* m_again = nullptr;
};

}  // namespace Portal
