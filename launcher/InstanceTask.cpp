#include "InstanceTask.h"
#include <QApplication>
#include <QDir>

#include "Application.h"
#include "InstanceList.h"
#include "SafeNames.h"
#include "discover/DiscoverPrompts.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/MinecraftLoadAndCheck.h"
#include "settings/SettingsObject.h"
#include "tasks/SequentialTask.h"
#include "ui/dialogs/CustomMessageBox.h"

#include <QPushButton>

InstanceNameChange askForChangingInstanceName(QWidget* parent, const QString& oldName, const QString& newName)
{
    if (auto* prompts = Discovery::Prompts::active()) {
        return prompts->takeNewName(oldName, newName) ? InstanceNameChange::ShouldChange : InstanceNameChange::ShouldKeep;
    }
    auto* dialog =
        CustomMessageBox::selectable(parent, QObject::tr("Change instance name"),
                                     QObject::tr("The instance's name seems to include the old version. Would you like to update it?\n\n"
                                                 "Old name: %1\n"
                                                 "New name: %2")
                                         .arg(oldName, newName),
                                     QMessageBox::Question, QMessageBox::No | QMessageBox::Yes);
    auto result = dialog->exec();

    if (result == QMessageBox::Yes) {
        return InstanceNameChange::ShouldChange;
    }
    return InstanceNameChange::ShouldKeep;
}

ShouldUpdate askIfShouldUpdate(QWidget* parent, const QString& originalVersionName)
{
    if (auto* prompts = Discovery::Prompts::active()) {
        return prompts->updateExisting(originalVersionName) ? ShouldUpdate::Update : ShouldUpdate::SkipUpdating;
    }
    if (APPLICATION->settings()->get("SkipModpackUpdatePrompt").toBool()) {
        return ShouldUpdate::SkipUpdating;
    }

    auto* info = CustomMessageBox::selectable(
        parent, QObject::tr("Similar modpack was found!"),
        QObject::tr(
            "One or more of your instances are from this same modpack%1. Do you want to create a "
            "separate instance, or update the existing one?\n\nNOTE: Make sure you made a backup of your important instance data before "
            "updating, as worlds can be corrupted and some configuration may be lost (due to pack overrides).")
            .arg(originalVersionName),
        QMessageBox::Information, QMessageBox::Cancel);
    QAbstractButton* update = info->addButton(QObject::tr("Update existing instance"), QMessageBox::AcceptRole);
    QAbstractButton* skip = info->addButton(QObject::tr("Create new instance"), QMessageBox::ResetRole);

    info->exec();

    if (info->clickedButton() == update) {
        return ShouldUpdate::Update;
    }
    if (info->clickedButton() == skip) {
        return ShouldUpdate::SkipUpdating;
    }
    return ShouldUpdate::Cancel;
}

QString InstanceTask::name() const
{
    if (!m_modifiedName.isEmpty()) {
        return modifiedName();
    }
    if (!m_originalVersion.isEmpty()) {
        return QString("%1 %2").arg(m_originalName, m_originalVersion);
    }

    return m_originalName;
}

QString InstanceTask::originalName() const
{
    return m_originalName;
}

QString InstanceTask::modifiedName() const
{
    if (!m_modifiedName.isEmpty()) {
        return m_modifiedName;
    }
    return m_originalName;
}

QString InstanceTask::version() const
{
    return m_originalVersion;
}

void InstanceTask::setOriginalName(const QString& name, const QString& version)
{
    m_originalName = name;
    m_originalVersion = version;
}
void InstanceTask::setOverride(bool override, const QString& instanceIdToOverride)
{
    m_overrideExisting = override;
    if (!instanceIdToOverride.isEmpty()) {
        m_originalInstanceId = instanceIdToOverride;
    }
}

void InstanceTask::takeOverrideFrom(const InstanceTask& other)
{
    setOverride(other.m_overrideExisting, other.m_originalInstanceId);
    m_filesToRemove = other.m_filesToRemove;
    m_afterUpdate = other.m_afterUpdate;
    m_shouldDeleteSaves = other.m_shouldDeleteSaves;
}

BaseInstance* InstanceTask::instanceToOverride() const
{
    return APPLICATION->instances()->getInstanceById(m_originalInstanceId);
}

void InstanceTask::setAfterUpdate(const BaseInstance* instance, const BaseInstance* newVersion, const QString& newName)
{
    m_afterUpdate = { { "packType", newVersion->getManagedPackType() },
                      { "packId", newVersion->getManagedPackID() },
                      { "packName", newVersion->getManagedPackName() },
                      { "versionId", newVersion->getManagedPackVersionID() },
                      { "versionName", newVersion->getManagedPackVersionName() } };
    if (!newName.isEmpty() && newName != instance->name()) {
        m_afterUpdate.insert("nameWas", instance->name());
        m_afterUpdate.insert("name", newName);
    }
}

ShouldDeleteSaves askIfShouldDeleteSaves(QWidget* parent)
{
    // An update started from Discover never takes worlds away.
    if (Discovery::Prompts::active()) {
        return ShouldDeleteSaves::No;
    }
    auto* dialog = CustomMessageBox::selectable(parent, QObject::tr("Delete Existing Save Files"),
                                                QObject::tr("An earlier version of this mod pack installed save files.\n"
                                                            "Would you like to remove those existing saves as part of this update?"),
                                                QMessageBox::Question, QMessageBox::No | QMessageBox::Yes);
    auto result = dialog->exec();
    return result == QMessageBox::Yes ? ShouldDeleteSaves::Yes : ShouldDeleteSaves::No;
}

void InstanceTask::scheduleToDelete(QWidget* parent, const QDir& dir, const QString& path, bool checkDisabled)
{
    // The path is from notes in the instance, which can have come out of somebody's zip.
    if (!SafeNames::isPlainPath(QDir::cleanPath(path))) {
        if (!path.isEmpty())
            qWarning() << "Not removing" << path << "which is not a file in the instance";
        return;
    }
    if (path.startsWith("saves/")) {
        if (m_shouldDeleteSaves == ShouldDeleteSaves::NotAsked) {
            m_shouldDeleteSaves = askIfShouldDeleteSaves(parent);
        }
        if (m_shouldDeleteSaves == ShouldDeleteSaves::No) {
            return;
        }
    }
    qDebug() << "Scheduling" << path << "for removal";
    m_filesToRemove.append(dir.absoluteFilePath(path));
    if (checkDisabled) {
        if (path.endsWith(".disabled")) {  // remove it if it was enabled/disabled by user
            m_filesToRemove.append(dir.absoluteFilePath(path.chopped(9)));
        } else {
            m_filesToRemove.append(dir.absoluteFilePath(path + ".disabled"));
        }
    }
}

void InstanceTask::downloadFiles(MinecraftInstance* inst)
{
    if (!m_fetchGameFiles || !APPLICATION->settings()->get("DownloadGameFilesDuringInstanceCreation").toBool()) {
        inst->saveNow();
        emitSucceeded();
        return;
    }
    setAbortable(true);
    setAbortButtonText(tr("Skip"));
    qDebug() << "Downloading game files";

    auto updateTasks = inst->createUpdateTask();
    if (updateTasks.isEmpty()) {
        inst->saveNow();
        emitSucceeded();
        return;
    }
    auto task = makeShared<SequentialTask>();
    task->addTask(makeShared<MinecraftLoadAndCheck>(inst, Net::Mode::Online));
    for (const auto& t : updateTasks) {
        task->addTask(t);
    }
    connect(task.get(), &Task::finished, this, [this, task, inst] {
        if (!isRunning()) {
            return;
        }
        // The component list saves itself a few seconds after a change, and by then its folder has another name.
        inst->saveNow();
        if (!task->wasSuccessful()) {
            // The new window has no place for a box of the old one; the game's files are fetched again when it starts.
            if (APPLICATION->usingShell())
                logWarning(tr("Could not download game files: %1").arg(task->failReason()));
            else
                CustomMessageBox::selectable(QApplication::activeWindow(), tr("Error"),
                                             tr("Could not download game files: %1").arg(task->failReason()), QMessageBox::Warning)
                    ->show();
        }
        emitSucceeded();
    });
    propagateFromOther(task.get());
    setDetails(tr("Downloading game files"));

    m_gameFilesTask = task;
    m_gameFilesTask->start();
}

bool InstanceTask::abort()
{
    if (!canAbort()) {
        return false;
    }

    if (m_gameFilesTask) {
        return m_gameFilesTask->abort();
    }

    return Task::abort();
}
