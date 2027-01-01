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
    void setTestNote(const QByteArray& note);
    //! Files and folders that don't come along, seen from the instance's folder, besides what the choices leave out.
    void leaveOut(const QStringList& paths);

    // The folders of a game that are links to a folder elsewhere ("saves", or one world in it). A copy links to the same
    // ones, so it is not on its own there, and whoever made it is told.
    static QStringList linkedFolders(const QString& gameRoot);

   protected:
    //! Entry point for tasks.
    virtual void executeTask() override;
    bool abort() override;
    void copyFinished();
    //! The copy is whole and has its own name. For a kind of copy that is not done with that.
    virtual void afterCopy() { emitSucceeded(); }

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
