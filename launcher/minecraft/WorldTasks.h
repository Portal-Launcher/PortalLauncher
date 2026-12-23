#pragma once

#include <memory>

#include <QFileInfo>
#include <QList>
#include <QPointer>
#include <QString>
#include <QStringList>

#include "World.h"
#include "tasks/Task.h"

class WorldList;

class InstallWorldTask : public Task {
    Q_OBJECT
   public:
    struct Args {
        QPointer<WorldList> worlds;
        QFileInfo sourceFile;
        QString targetDir;
    };

    explicit InstallWorldTask(Args args);

   protected:
    void executeTask() override;

   private:
    void installNext();

    Args m_args;
    // A .zip can hold several worlds. They go in one after another, and one that fails does not keep the others out.
    QList<World> m_left;
    bool m_several = false;
    QStringList m_problems;
    Task::Ptr m_extractTask;
};

class CopyWorldTask : public Task {
    Q_OBJECT
   public:
    struct Args {
        QPointer<WorldList> worlds;
        QFileInfo sourceFile;
        QString targetDir;
        QString targetName;
    };

    explicit CopyWorldTask(Args args);

   protected:
    void executeTask() override;

   private:
    Args m_args;
};

class DeleteWorldTask : public Task {
    Q_OBJECT
   public:
    struct Args {
        QPointer<WorldList> worlds;
        QFileInfo sourceFile;
        QString displayName;
    };

    explicit DeleteWorldTask(Args args);

   protected:
    void executeTask() override;

   private:
    Args m_args;
};