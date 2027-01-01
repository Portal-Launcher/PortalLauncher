// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>

#include "InstanceCopyTask.h"
#include "MoveNote.h"
#include "MovePlan.h"
#include "tasks/Task.h"
#include "updates/PackChange.h"

class MinecraftInstance;

namespace MoveVersion {

// What was agreed on.
struct Want {
    Note::Side from;
    Note::Side to;
    QString loaderUid;
    Plan plan;
    // Worlds that stay behind, by their folder and by their name.
    QStringList worldsLeft;
    QStringList worldNamesLeft;
    bool worlds = true;
};

// Brings a folder that is laid out like an instance, and is nobody's yet, to the new version: its component list, its files,
// and which of them are on. Whoever asked for it puts the folder where it belongs, or throws it away.
class Remake : public Task {
    Q_OBJECT

   public:
    Remake(QString root, Want want);
    ~Remake() override;

    // What waits for a build, once it is done: as planned, and what turned out to be for a person to fetch.
    const QList<Note::Waiting>& waiting() const { return m_waiting; }
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    void files();
    void switchOff();

    QString m_root;
    Want m_want;
    QList<Discovery::InstallStep> m_steps;
    QList<Note::Waiting> m_waiting;
    std::unique_ptr<MinecraftInstance> m_instance;
    Task::Ptr m_part;
    bool m_stopping = false;
};

// The safe way: the move is made in a copy, and the instance stays as it is. Runs as any new instance does, so nothing of it
// is in the library before all of it is there, and whatever stops it leaves nothing behind.
class MoveCopy : public InstanceCopyTask {
    Q_OBJECT

   public:
    MoveCopy(MinecraftInstance* from, Want want);

   protected:
    void executeTask() override;
    void afterCopy() override;
    bool abort() override;

   private:
    void remake();

    Want m_want;
    QString m_from;
    QString m_fromName;
    QString m_game;  // its name in the instance
    Task::Ptr m_step;
    bool m_copying = false;
};

// The other way: the instance itself changes. Its worlds are backed up first, the new files are gathered and checked beside it,
// and then all of it goes in as one change that can be taken back.
class MoveHere : public Task {
    Q_OBJECT

   public:
    MoveHere(MinecraftInstance* instance, Want want);
    ~MoveHere() override;

    bool canAbort() const override;
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    void layOut();
    void remake();
    void putIn(const Updates::PackChange::Want& change);
    void done();
    void stop(const QString& problem);

    QPointer<MinecraftInstance> m_instance;
    Want m_want;
    QString m_side;  // the folder it is worked out in
    QList<Note::Waiting> m_waiting;
    Task::Ptr m_part;
    bool m_stopping = false;
};

// Takes a move of the instance itself back, and the settings that were changed for it.
class MoveBack : public Task {
    Q_OBJECT

   public:
    explicit MoveBack(MinecraftInstance* instance);
    // Whether there is one, and nothing was changed on top of it.
    static bool can(const QString& instanceRoot, const Note& note);

    bool canAbort() const override;
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    QPointer<MinecraftInstance> m_instance;
    Task::Ptr m_part;
};

}  // namespace MoveVersion
