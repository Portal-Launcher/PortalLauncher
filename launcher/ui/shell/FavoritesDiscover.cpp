// SPDX-License-Identifier: GPL-3.0-only
// The few things Favorites asks of Discover that read Discover's own records.
#include "DiscoverBackend.h"

#include <QDir>

#include "InstanceItem.h"
#include "ShellLibrary.h"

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
}

bool Discover::loadsShaders(const QString& instanceId)
{
    // By the jars' names: one dropped in by hand has no record, and it loads shaders all the same.
    const QString folder = folderFor(m_library->itemFor(instanceId), QStringLiteral("mod"));
    if (folder.isEmpty())
        return false;
    for (const QString& name : QDir(folder).entryList({ QStringLiteral("*.jar") }, QDir::Files)) {
        const QString lower = name.toLower();
        if (lower.contains(QLatin1String("iris")) || lower.contains(QLatin1String("oculus")) || lower.contains(QLatin1String("optifine")))
            return true;
    }
    return false;
}

bool Discover::contentReady(const QString& instanceId)
{
    ensureContent(instanceId);
    const auto content = m_content.constFind(instanceId);
    return content != m_content.constEnd() && content->ready;
}

}  // namespace Portal
