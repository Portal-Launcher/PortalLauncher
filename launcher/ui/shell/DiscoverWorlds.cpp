// SPDX-License-Identifier: GPL-3.0-only
// The worlds of an instance, as the places its data packs go into. The game reads data packs out of a world's own folder
// and nowhere else; one folder for all of them only works with a mod that reads it, and is used when that is set up.
#include "discover/DiscoverContent.h"
#include "discover/DiscoverMatch.h"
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

QVariantList Discover::worldsOf(const QString& instanceId, const QString& projectId, const QString& versionId)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    if (!item)
        return {};
    ensureContent(instanceId);
    const Content& content = contentFor(instanceId);
    // The version it would get, as far as a list of them is here.
    QString id = versionId;
    QString number;
    const auto data = m_projects.constFind(projectId);
    if (data != m_projects.constEnd() && (!versionId.isEmpty() || data->covers(scopeFor(projectId, item).key()))) {
        QVariantList rows;
        for (const Discovery::ParsedVersion& version : data->versions)
            rows.append(version.row);
        int at = versionId.isEmpty() ? Discovery::pickVersion(rows, typeOf(projectId), targetOf(item)) : -1;
        for (int i = 0; i < rows.size() && !versionId.isEmpty(); i++) {
            if (rows.at(i).toMap().value(QStringLiteral("id")).toString() == versionId)
                at = i;
        }
        if (at >= 0) {
            id = rows.at(at).toMap().value(QStringLiteral("id")).toString();
            number = rows.at(at).toMap().value(QStringLiteral("number")).toString();
        }
    }
    // One in the folder for all worlds is in each of them, and is changed there.
    const bool everywhere = !projectId.isEmpty() && installedOf(content, projectId, QString(), true);
    const auto row = [&](const QString& folder, const QString& name) {
        const Discovery::Installed* have = projectId.isEmpty() ? nullptr : installedOf(content, projectId, folder, true);
        const bool same = have && (id.isEmpty() || have->versionId == id || (everywhere && !folder.isEmpty()));
        return QVariantMap{ { "folder", folder }, { "name", name }, { "has", have != nullptr }, { "installed", have ? have->versionNumber : QString() }, { "latest", number }, { "same", same } };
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
