// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QPointer>
#include <QString>
#include <QTimer>

#include <atomic>
#include <memory>

#include "PackChange.h"
#include "tasks/Task.h"

class MinecraftInstance;

namespace Updates {

// Makes one change of a whole pack in an instance, or takes one back: gathers the files, waits until no game, no other
// change and no copy needs the ones that are there, and puts them in on a worker thread. From the moment they begin to
// move until the settings are saved nothing starts this instance (FolderSwap::claim). Lives on the GUI thread.
class PackChangeTask : public Task {
    Q_OBJECT

   public:
    // A new change.
    PackChangeTask(MinecraftInstance* instance, PackChange::Want want);
    // One that is there already: ready to go in, or in and to be undone.
    enum class Do { PutIn, Undo };
    PackChangeTask(MinecraftInstance* instance, Do what, const QString& id);

    // Whoever lets go of it no longer wants what is being gathered. Files that are going in go in all the same.
    ~PackChangeTask() override { m_stop->store(true); }

    // Gathers the change and leaves it ready, for later.
    void onlyPrepare() { m_onlyPrepare = true; }
    // Gives up instead of waiting when the instance is in use. The task is then aborted, and the change stays ready.
    void dontWait() { m_waits = false; }

    // The change, once it is gathered.
    QString changeId() const { return m_answer.id; }
    // How it went. `kept` names what the player had changed and where it is now.
    const PackChange::Answer& answer() const { return m_answer; }
    // Why it did not go in, as a sentence for the player. Empty when there is nothing to say.
    static QString sentence(const PackChange::Answer& answer);

    // Where the instance has its files, as PackChange asks for them.
    static PackChange::Grounds groundsOf(MinecraftInstance* instance);

    // Refused once the files are going in: that ends in a moment, and ends whole.
    bool canAbort() const override { return !m_placing; }
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    void goIn();
    void wait(const QString& status);
    void placed(const PackChange::Answer& answer);
    void end(const PackChange::Answer& answer);

    QPointer<MinecraftInstance> m_instance;
    PackChange::Grounds m_grounds;
    PackChange::Want m_want;
    PackChange::Answer m_answer;
    QString m_undo;
    bool m_ready = false;
    bool m_onlyPrepare = false;
    bool m_waits = true;
    bool m_gathering = false;
    bool m_placing = false;
    std::shared_ptr<std::atomic_bool> m_stop = std::make_shared<std::atomic_bool>(false);
    QTimer m_again;
};

}  // namespace Updates
