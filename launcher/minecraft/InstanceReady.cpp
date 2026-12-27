// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceReady.h"

#include <QDebug>

#include "BaseInstance.h"
#include "FolderSwap.h"
#include "crashfix/ModHold.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/sync/SyncService.h"
#include "modplatform/modrinth/shared/ModrinthSharedSyncTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#include "settings/SettingsObject.h"
#include "updates/PackChange.h"

namespace InstanceReady {

QString whole(BaseInstance* instance)
{
    const QString root = instance->instanceRoot();
    bool putBack = false;
    const QString why = FolderSwap::settle(root, &putBack);
    if (putBack) {
        if (auto* minecraft = dynamic_cast<MinecraftInstance*>(instance))
            minecraft->componentsChangedOnDisk();
    }
    if (!why.isEmpty())
        return why;
    if (takeUpdate(instance))
        FolderSwap::finish(root);
    // The same for a change of some of its files. One that is running right now is no such thing. It touches the files in
    // one go, on this thread and never while the game holds them, so a start comes before that or after it.
    if (auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
        minecraft && !ModrinthShared::PackTurn::get()->busy(root) && !ModrinthSharedSyncTask::settleEarlier(minecraft))
        return ModrinthSharedSyncTask::halfWayText();
    return {};
}

QString unsettled(BaseInstance* instance)
{
    if (const QString why = whole(instance); !why.isEmpty())
        return why;
    return ModHold::unsettled(instance);
}

bool takeUpdate(BaseInstance* instance)
{
    const auto after = FolderSwap::after(instance->instanceRoot());
    if (!after)
        return false;
    if (auto* sync = Sync::Service::instance()) {
        Sync::Facts facts;
        facts.id = instance->id();
        facts.name = instance->name();
        facts.gameDir = instance->gameRoot();
        sync->filesReplaced(facts);
    }
    SettingsObject* settings = instance->settings();
    if (!settings->isRead())
        return false;
    const auto text = [&after](const char* key) { return after->value(QLatin1String(key)).toString(); };
    {
        const SettingsObject::Lock lock(settings);
        // Only the name the question was about: it may have been changed since.
        if (const QString name = text("name"); !name.isEmpty() && instance->name() == text("nameWas"))
            instance->setName(name);
        if (after->contains(QLatin1String("packType")))
            instance->setManagedPack(text("packType"), text("packId"), text("packName"), text("versionId"), text("versionName"));
        if (after->value(QLatin1String("dataPacks")).toBool())
            settings->set("GlobalDataPacksEnabled", true);
    }
    // A change of the whole pack can be undone later: its old files move out of the swap's folder before that goes.
    if (settings->isSaved())
        return Updates::PackChange::taken(instance->instanceRoot(), *after);
    qWarning() << "The new version of" << instance->name() << "is in place, but that could not be saved yet.";
    return false;
}

}  // namespace InstanceReady
