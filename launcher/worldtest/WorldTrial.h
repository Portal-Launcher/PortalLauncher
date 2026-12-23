// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <atomic>
#include <memory>

#include "KeptFile.h"
#include "TrialFiles.h"
#include "TrialVerdict.h"
#include "tasks/Task.h"

class LaunchTask;
class MinecraftInstance;

namespace WorldTest {

class TrialMods;

struct Target {
    QString minecraft;
    // As the player reads it ("Fabric"), empty without one, and its build.
    QString loader;
    QString loaderUid;
    QString loaderVersion;

    // Or a newer version of the pack the instance is from; then Minecraft and the loader are the pack's.
    QString packUrl;
    QString packVersionId;
    QString packVersion;

    bool ofPack() const { return !packUrl.isEmpty(); }
    QString name;  // "Minecraft 1.21.8" or "All the Mods 10 3.1"
};

// Tries a world on another version before anything of the player's is touched: copies the world and what the instance is
// made of beside the instances, brings the copy to the new version, opens the world in it, looks at what became of it and
// takes the copy away. One at a time. The copy is in no list, and nobody hears that it is played.
class WorldTrial : public QObject {
    Q_OBJECT

   public:
    static WorldTrial* get();
    ~WorldTrial() override;

    // Copying, Preparing, Fetching, Starting, Opening, Looking (it is open), Closing, Judging; Idle when there is none.
    enum class Step { Idle, Copying, Preparing, Fetching, Starting, Opening, Looking, Closing, Judging };
    Step step() const { return m_step; }
    bool busy() const { return m_step != Step::Idle; }
    // 0..1 of this step, below 0 when nobody can tell.
    double progress() const { return m_progress; }
    // The game waits for an answer in its own window.
    bool asking() const { return m_asking; }
    QString instanceId() const { return m_instanceId; }
    QString folder() const { return m_folder; }
    const Target& target() const { return m_target; }

    // Empty when it is under way, else why it is not, in a sentence.
    QString begin(MinecraftInstance* instance, const QString& folder, const QString& worldName, const Target& target);
    void stop();

    // The last answer about a world: { target, minecraft, loader, loaderVersion, packVersionId, at, stale, over, bring, verdict }
    // or nothing. `stale` when it is no answer about the world as it is now, and `over` says why: the instance runs another
    // "version", the world was "played", the "mods" are others, or it is "old". `bring` is what became of the mods, see
    // TrialMods::Outcome.
    QJsonObject result(MinecraftInstance* instance, const QString& worldFolder);

   signals:
    void changed();
    // `problem` is empty when there is an answer. Both empty: it was stopped.
    void ended(const QString& instanceId, const QString& folder, const QString& worldName, const QString& problem, bool answered);

   private:
    explicit WorldTrial(QObject* parent);

    void go(Step step, double progress = -1);
    void copyFiles();
    void makeInstance();
    void changeVersion();
    void importPack();
    void mods();
    void readIds();
    void launch();
    void watch(LaunchTask* task);
    void tick();
    void closeGame();
    void gameEnded();
    void judgeIt();
    void finish(const QString& problem, bool answered);
    void prepareSettings();
    QString game() const;
    QString world() const;
    void load();
    void save();

    // What runs beside the window can outlive a trial that was stopped.
    template <typename T>
    void aside(std::function<T()> work, std::function<void(const T&)> done);

    Step m_step = Step::Idle;
    double m_progress = -1;
    bool m_asking = false;
    bool m_stopping = false;
    int m_turn = 0;  // which trial an answer from beside belongs to

    QString m_instanceId;
    QString m_folder;
    QString m_worldName;
    QString m_worldPath;
    QString m_realRoot;
    QString m_realGame;
    QString m_stamp;
    QString m_modsStamp;
    QString m_ran;
    QJsonObject m_bring;
    Target m_target;

    QString m_root;   // the copy
    QString m_below;  // the folder it is in
    QString m_hand;   // where files the player downloaded are kept for it
    std::unique_ptr<MinecraftInstance> m_instance;
    std::shared_ptr<std::atomic_bool> m_stop;
    Task::Ptr m_task;
    std::unique_ptr<TrialMods> m_mods;
    bool m_modsDone = false;
    bool m_idsDone = false;
    Facts m_facts;
    Heads m_heads;

    bool m_gameUp = false;
    bool m_closing = false;
    QString m_launchProblem;
    QTimer m_tick;
    QElapsedTimer m_since;    // of the game's start, its coming up or being in the world: whatever is waited for
    QElapsedTimer m_shut;

    KeptFile m_file;
    QJsonObject m_results;
    bool m_loaded = false;
};

}  // namespace WorldTest
