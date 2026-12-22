// SPDX-License-Identifier: GPL-3.0-only
#include "HelpPages.h"

#include <QHash>

namespace PortalSettings {

const QStringList& helpArticles()
{
    // Kept in step with src/help in portal-web. Articles only shown with Portal accounts on are left out.
    static const QStringList slugs = {
        QStringLiteral("install"),          QStringLiteral("make-an-instance"),
        QStringLiteral("move-in"),          QStringLiteral("find-your-way"),
        QStringLiteral("not-on-windows"),   QStringLiteral("add-mods"),
        QStringLiteral("update-mods"),      QStringLiteral("shaders-and-resource-packs"),
        QStringLiteral("download-by-hand"), QStringLiteral("export-and-import"),
        QStringLiteral("disk-space"),       QStringLiteral("manage-instances"),
        QStringLiteral("worlds-and-backups"), QStringLiteral("servers"),
        QStringLiteral("memory-and-java"),  QStringLiteral("runtime-boost"),
        QStringLiteral("minecraft-accounts"), QStringLiteral("friends"),
        QStringLiteral("share-a-pack"),     QStringLiteral("join-a-pack"),
        QStringLiteral("appearance-and-language"), QStringLiteral("wardrobe"),
        QStringLiteral("sync-options"),     QStringLiteral("folders"),
        QStringLiteral("beta-channel"),     QStringLiteral("fix-a-crash"),
        QStringLiteral("wont-open"),        QStringLiteral("get-help"),
        QStringLiteral("what-is-sent"),     QStringLiteral("check-your-download"),
        QStringLiteral("update-or-remove"), QStringLiteral("sign-in-trouble"),
    };
    return slugs;
}

QString helpArticle(const QString& pageId)
{
    // Prism Launcher's page names, as the older windows ask for them, and the article that answers each.
    // A name missing here, or mapped to nothing, opens the help home.
    static const QHash<QString, QString> fromPrism = {
        { QStringLiteral("getting-started/adding-an-account"), QStringLiteral("minecraft-accounts") },
        { QStringLiteral("Launcher-settings"), QString() },
        { QStringLiteral("Language-settings"), QStringLiteral("appearance-and-language") },
        { QStringLiteral("Java-settings"), QStringLiteral("memory-and-java") },
        { QStringLiteral("java-wizard"), QStringLiteral("memory-and-java") },
        { QStringLiteral("Minecraft-settings"), QStringLiteral("memory-and-java") },
        { QStringLiteral("Proxy-settings"), QString() },
        { QStringLiteral("APIs"), QString() },
        { QStringLiteral("Tools"), QString() },
        { QStringLiteral("Launcher-Logs"), QStringLiteral("get-help") },
        { QStringLiteral("Minecraft-Logs"), QStringLiteral("fix-a-crash") },
        { QStringLiteral("Other-Logs"), QStringLiteral("fix-a-crash") },
        { QStringLiteral("Instance-settings"), QStringLiteral("memory-and-java") },
        { QStringLiteral("Instance-Version"), QStringLiteral("manage-instances") },
        { QStringLiteral("instance-copy"), QStringLiteral("manage-instances") },
        { QStringLiteral("Notes"), QStringLiteral("manage-instances") },
        { QStringLiteral("Screenshots-management"), QStringLiteral("manage-instances") },
        { QStringLiteral("Game-Options-management"), QStringLiteral("sync-options") },
        { QStringLiteral("Servers-management"), QStringLiteral("servers") },
        { QStringLiteral("Worlds"), QStringLiteral("worlds-and-backups") },
        { QStringLiteral("Loader-mods"), QStringLiteral("add-mods") },
        { QStringLiteral("Core-mods"), QStringLiteral("add-mods") },
        { QStringLiteral("Nilmods"), QStringLiteral("add-mods") },
        { QStringLiteral("Mod-platform"), QStringLiteral("add-mods") },
        { QStringLiteral("Data-packs"), QStringLiteral("add-mods") },
        { QStringLiteral("Resource-packs"), QStringLiteral("shaders-and-resource-packs") },
        { QStringLiteral("Texture-packs"), QStringLiteral("shaders-and-resource-packs") },
        { QStringLiteral("shader-packs"), QStringLiteral("shaders-and-resource-packs") },
        { QStringLiteral("modrinth-managed-pack"), QStringLiteral("update-mods") },
        { QStringLiteral("curseforge-managed-pack"), QStringLiteral("update-mods") },
        { QStringLiteral("Vanilla-platform"), QStringLiteral("make-an-instance") },
        { QStringLiteral("Modrinth-platform"), QStringLiteral("make-an-instance") },
        { QStringLiteral("Flame-platform"), QStringLiteral("make-an-instance") },
        { QStringLiteral("FTB-platform"), QStringLiteral("make-an-instance") },
        { QStringLiteral("FTB-legacy"), QStringLiteral("make-an-instance") },
        { QStringLiteral("ATL-platform"), QStringLiteral("make-an-instance") },
        { QStringLiteral("Technic-platform"), QStringLiteral("make-an-instance") },
        { QStringLiteral("Zip-import"), QStringLiteral("export-and-import") },
        { QStringLiteral("Launcher-import"), QStringLiteral("move-in") },
        { QStringLiteral("FTB-import"), QStringLiteral("move-in") },
    };
    const QString id = pageId.trimmed();
    if (helpArticles().contains(id))
        return id;
    return fromPrism.value(id);
}

QString helpUrl(const QString& home, const QString& page, const QString& pageId)
{
    const QString article = helpArticle(pageId);
    if (article.isEmpty() || !page.contains(QLatin1String("%1")))
        return home;
    return page.arg(article);
}

}  // namespace PortalSettings
