// SPDX-License-Identifier: GPL-3.0-only
// The worlds of an instance, as the places its data packs go into. The game reads data packs out of a world's own folder
// and nowhere else; one folder for all of them only works with a mod that reads it, and is used when that is set up.
#include "discover/DiscoverContent.h"
#include "minecraft/MinecraftInstance.h"
#include "settings/SettingsObject.h"
#include "ui/shell/DiscoverBackend.h"
#include "ui/shell/InstanceItem.h"
#include "ui/shell/ShellLibrary.h"

namespace Portal {

QString Discover::sharedPacksOf(const InstanceItem* item)
{
    auto* instance = item ? dynamic_cast<MinecraftInstance*>(item->instance()) : nullptr;
    return instance && instance->settings()->get(QStringLiteral("GlobalDataPacksEnabled")).toBool() ? instance->dataPacksDir() : QString();
}

QString Discover::packFolderOf(const InstanceItem* item, const QString& world)
{
    if (world.isEmpty())
        return sharedPacksOf(item);
    auto* instance = item ? dynamic_cast<MinecraftInstance*>(item->instance()) : nullptr;
    return instance ? Discovery::worldPacksDir(instance->worldDir(), world) : QString();
}

QVariantList Discover::worldsOf(const QString& instanceId, const QString& projectId)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    if (!item)
        return {};
    ensureContent(instanceId);
    const Content& content = contentFor(instanceId);
    const auto row = [this, &content, &projectId](const QString& folder, const QString& name) {
        const Discovery::Installed* have = projectId.isEmpty() ? nullptr : installedOf(content, projectId, folder, true);
        return QVariantMap{ { "folder", folder }, { "name", name }, { "has", have != nullptr } };
    };
    QVariantList out;
    if (!sharedPacksOf(item).isEmpty())
        out.append(row(QString(), tr("All worlds")));
    for (const Discovery::WorldPacks& world : content.worlds)
        out.append(row(world.folder, world.name));
    return out;
}

QString Discover::worldFor(const InstanceItem* item, const QString& world)
{
    if (!world.isEmpty() || !item || !sharedPacksOf(item).isEmpty())
        return world;
    const QList<Discovery::WorldPacks>& worlds = contentFor(item->instanceId()).worlds;
    return worlds.isEmpty() ? QString() : worlds.constFirst().folder;
}

QString Discover::worldName(const QString& instanceId, const QString& world)
{
    for (const Discovery::WorldPacks& one : contentFor(instanceId).worlds) {
        if (one.folder == world)
            return one.name;
    }
    return world;
}

}  // namespace Portal
