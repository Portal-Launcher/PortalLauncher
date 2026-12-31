// SPDX-License-Identifier: GPL-3.0-only
// The few things Favorites asks of Discover that read Discover's own records.
#include "DiscoverBackend.h"

#include <QDir>

#include "InstanceItem.h"
#include "ShellLibrary.h"
#include "favorites/FavoritePlan.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/ModFolderModel.h"

namespace Portal {

void Discover::know(const QVariantMap& hit)
{
    const QString key = hit.value(QStringLiteral("id")).toString();
    if (key.isEmpty())
        return;
    const auto found = m_hits.find(key);
    if (found == m_hits.end()) {
        remember(hit);
        return;
    }
    // A search row knows more than a saved favorite; only the pairing it may lack is added.
    const QString also = hit.value(QStringLiteral("alsoId")).toString();
    if (!also.isEmpty() && found->value(QStringLiteral("alsoId")).toString().isEmpty()) {
        found->insert(QStringLiteral("alsoId"), also);
        found->insert(QStringLiteral("alsoOn"), hit.value(QStringLiteral("alsoOn")));
    }
    // A favorite's saved versions fill in for a row that came without them.
    if (found->value(QStringLiteral("gameVersions")).toStringList().isEmpty() && !hit.value(QStringLiteral("gameVersions")).toStringList().isEmpty()) {
        found->insert(QStringLiteral("gameVersions"), hit.value(QStringLiteral("gameVersions")));
        found->insert(QStringLiteral("loaders"), hit.value(QStringLiteral("loaders")));
    }
    if (hit.value(QStringLiteral("land")).toBool())
        found->insert(QStringLiteral("land"), true);
}

bool Discover::changesLand(const QString& projectId) const
{
    return m_hits.value(projectId).value(QStringLiteral("land")).toBool();
}

void Discover::takeAs(const QVariantMap& hit)
{
    know(hit);
    const QString type = hit.value(QStringLiteral("type")).toString();
    const auto found = m_hits.find(hit.value(QStringLiteral("id")).toString());
    if (found == m_hits.end() || type.isEmpty() || found->value(QStringLiteral("type")).toString() == type)
        return;
    found->insert(QStringLiteral("type"), type);
    // A data pack's row names no loaders, a mod's does.
    found->insert(QStringLiteral("loaders"), hit.value(QStringLiteral("loaders")).toStringList());
    bump();
}

bool Discover::loadsShaders(const QString& instanceId)
{
    InstanceItem* item = m_library->itemFor(instanceId);
    // The mods as the launcher has read them: each says its own id once its file has been read.
    // A record is not needed; one dropped in by hand loads shaders all the same.
    if (auto* inst = item ? dynamic_cast<MinecraftInstance*>(item->instance()) : nullptr) {
        ModFolderModel* mods = inst->loaderModList();
        if (mods && mods->rowCount() > 0) {
            QList<Favorites::ModSeen> seen;
            for (int row = 0; row < mods->rowCount(); row++) {
                const Mod& mod = mods->at(row);
                seen.append({ mod.modId(), mod.fileinfo().fileName(), mod.enabled() });
            }
            return Favorites::loadsShaders(seen);
        }
    }
    // Not read yet: the files' names are all there is to go on.
    const QString folder = folderFor(item, QStringLiteral("mod"));
    if (folder.isEmpty())
        return false;
    QList<Favorites::ModSeen> seen;
    for (const QString& name : QDir(folder).entryList({ QStringLiteral("*.jar") }, QDir::Files))
        seen.append({ QString(), name, true });
    return Favorites::loadsShaders(seen);
}

bool Discover::contentReady(const QString& instanceId)
{
    ensureContent(instanceId);
    const auto content = m_content.constFind(instanceId);
    return content != m_content.constEnd() && content->ready;
}

QList<Discovery::Installed> Discover::contentOf(const QString& instanceId) const
{
    const auto content = m_content.constFind(instanceId);
    return content == m_content.constEnd() ? QList<Discovery::Installed>() : content->set.all();
}

}  // namespace Portal
