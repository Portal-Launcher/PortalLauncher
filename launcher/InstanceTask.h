#pragma once

#include <QDir>
#include <QJsonObject>
#include <cstdint>
#include "settings/SettingsObject.h"
#include "tasks/Task.h"

class BaseInstance;
class MinecraftInstance;

/* Helpers */
enum class InstanceNameChange : std::uint8_t { ShouldChange, ShouldKeep };
[[nodiscard]] InstanceNameChange askForChangingInstanceName(QWidget* parent, const QString& oldName, const QString& newName);
enum class ShouldUpdate : std::uint8_t { Update, SkipUpdating, Cancel };
[[nodiscard]] ShouldUpdate askIfShouldUpdate(QWidget* parent, const QString& originalVersionName);
enum class ShouldDeleteSaves : std::uint8_t { NotAsked, Yes, No };
[[nodiscard]] ShouldDeleteSaves askIfShouldDeleteSaves(QWidget* parent);

class InstanceTask : public Task {
    Q_OBJECT
   public:
    InstanceTask() = default;
    ~InstanceTask() override = default;

    void setParentSettings(SettingsObject* settings) { m_globalSettings = settings; }

    void setStagingPath(const QString& stagingPath) { m_stagingPath = stagingPath; }

    void setIcon(const QString& icon) { m_instIcon = icon; }
    void setCopyTemplateDir(const bool copyTemplateDir) { m_copyTemplateDir = copyTemplateDir; };
    void setGroup(const QString& group) { m_instGroup = group; }
    QString group() const { return m_instGroup; }

    void setTargetDir(const QString& dir) { m_targetDir = dir; }
    QString targetDir() const { return m_targetDir; }

    bool shouldConfirmUpdate() const { return m_confirmUpdate; }
    void setConfirmUpdate(bool confirm) { m_confirmUpdate = confirm; }

    bool shouldOverride() const { return m_overrideExisting; }
    bool shouldCopyTemplateDir() const { return m_copyTemplateDir; }

    QString originalInstanceID() const { return m_originalInstanceId; };

    // For an update: the files of the old version that go, by their full path, and what the settings take from the new one.
    QStringList filesToRemove() const { return m_filesToRemove; }
    QJsonObject afterUpdate() const { return m_afterUpdate; }
    // The player agreed that the old version's worlds go, so the new version's may take their place.
    bool replacesWorlds() const { return m_shouldDeleteSaves == ShouldDeleteSaves::Yes; }

    QString modifiedName() const;
    QString originalName() const;
    QString name() const;
    QString version() const;

    void setName(const QString& name) { m_modifiedName = name; }
    void setOriginalName(const QString& name, const QString& version);
    // Off: the instance is finished without its game files, which whoever made it fetches afterwards.
    void setFetchGameFiles(bool on) { m_fetchGameFiles = on; }

   protected:
    void setOverride(bool override, const QString& instanceIdToOverride = {});
    // The import task hands its work to the task of the pack's own format, and answers for it.
    void takeOverrideFrom(const InstanceTask& other);
    // The instance this updates, or nothing: it can be deleted at any time while the update downloads.
    BaseInstance* instanceToOverride() const;
    // What the instance's settings take from the new version once it is in place. `newName` is empty to keep the name.
    void setAfterUpdate(const BaseInstance* instance, const BaseInstance* newVersion, const QString& newName);

    void scheduleToDelete(QWidget* parent, const QDir& dir, const QString& path, bool checkDisabled = false);
    void downloadFiles(MinecraftInstance* inst);

   public slots:
    bool abort() override;

   protected: /* data */
    SettingsObject* m_globalSettings{};
    QString m_instIcon;
    QString m_instGroup;
    QString m_targetDir;
    QString m_stagingPath;

    bool m_overrideExisting = false;
    bool m_confirmUpdate = true;
    bool m_copyTemplateDir = false;
    bool m_fetchGameFiles = true;

    QString m_originalInstanceId;

    QString m_originalName;
    QString m_originalVersion;

    QString m_modifiedName;

    QStringList m_filesToRemove;
    QJsonObject m_afterUpdate;
    ShouldDeleteSaves m_shouldDeleteSaves{};

    Task::Ptr m_gameFilesTask;
};
