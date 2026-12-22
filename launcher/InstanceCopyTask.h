#pragma once

#include <QUrl>
#include "BaseInstance.h"
#include "BaseVersion.h"
#include "Filter.h"
#include "InstanceCopyPrefs.h"
#include "InstanceTask.h"
#include "minecraft/FolderSwap.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"
#include "tasks/Task.h"
#include "tasks/WorkerTask.h"

class InstanceCopyTask : public InstanceTask {
    Q_OBJECT
   public:
    explicit InstanceCopyTask(BaseInstance* origInstance, const InstanceCopyPrefs& prefs);
    //! Makes the copy a test version of a shared pack. It is never there without this note, or it could be shared by mistake.
    void setTestNote(const QByteArray& note) { m_testNote = note; }

   protected:
    //! Entry point for tasks.
    virtual void executeTask() override;
    bool abort() override;
    void copyFinished();

   private:
    /* data */
    BaseInstance* m_origInstance;
    // For afterwards, when the original may be gone.
    QString m_origId, m_origGameRoot;
    shared_qobject_ptr<WorkerTask> m_copy;
    // An update of the original waits until this is done.
    std::unique_ptr<FolderSwap::Reading> m_reading;
    Filter m_matcher;
    bool m_keepPlaytime;
    bool m_useLinks = false;
    bool m_useHardLinks = false;
    bool m_copySaves = false;
    bool m_linkRecursively = false;
    bool m_useClone = false;
    QByteArray m_testNote;
};
