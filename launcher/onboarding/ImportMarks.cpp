// SPDX-License-Identifier: GPL-3.0-only
#include "ImportMarks.h"

#include <QDir>
#include <QHash>

namespace Onboarding {

namespace {

QString clean(const QString& path)
{
    QString out = QDir::toNativeSeparators(QDir::cleanPath(path));
    while (out.endsWith(QLatin1Char('\\')) && out.size() > 3)
        out.chop(1);
    return out;
}

// Whether `path` is `root` or inside it, and if so what is left of it under there.
bool under(const QString& path, const QString& root, QString* rest)
{
    if (root.isEmpty())
        return false;
    const QString base = clean(root);
    if (path.compare(base, Qt::CaseInsensitive) == 0) {
        rest->clear();
        return true;
    }
    if (!path.startsWith(base + QLatin1Char('\\'), Qt::CaseInsensitive))
        return false;
    *rest = path.mid(base.size() + 1);
    return true;
}

}  // namespace

Places Places::ofThisPc()
{
    Places places;
    places.home = QDir::homePath();
    places.appData = qEnvironmentVariable("APPDATA");
    places.localAppData = qEnvironmentVariable("LOCALAPPDATA");
    return places;
}

QString shortPlace(const QString& folder, const Places& places)
{
    const QString path = clean(folder);
    if (path.isEmpty())
        return {};

    // The deepest of the known folders wins: %APPDATA% sits inside the home folder.
    QString lead;
    QString rest = path;
    const struct {
        const char* name;
        QString root;
    } known[] = { { "%APPDATA%", places.appData }, { "%LOCALAPPDATA%", places.localAppData }, { "%USERPROFILE%", places.home } };
    for (const auto& place : known) {
        if (under(path, place.root, &rest)) {
            lead = QString::fromLatin1(place.name);
            break;
        }
    }

    QStringList parts = rest.split(QLatin1Char('\\'), Qt::SkipEmptyParts);
    if (lead.isEmpty() && !parts.isEmpty()) {
        // "D:" alone is not a folder anyone reads; keep it with the next one.
        lead = parts.takeFirst();
        if (lead.endsWith(QLatin1Char(':')) && !parts.isEmpty())
            lead += QLatin1Char('\\') + parts.takeFirst();
    }
    if (parts.size() > 3)
        parts = QStringList{ parts.first(), QStringLiteral("..."), parts.at(parts.size() - 2), parts.last() };
    if (parts.isEmpty())
        return lead;
    return lead + QLatin1Char('\\') + parts.join(QLatin1Char('\\'));
}

QStringList programCandidates(const QString& launcherId, const QString& folder, const Places& places, bool scripted)
{
    // What the program file is called, beside its data or in its own install folder.
    static const QHash<QString, QStringList> beside = {
        { QStringLiteral("multimc"), { QStringLiteral("MultiMC.exe") } },
        { QStringLiteral("prism"), { QStringLiteral("prismlauncher.exe") } },
        { QStringLiteral("polymc"), { QStringLiteral("polymc.exe") } },
        { QStringLiteral("atlauncher"), { QStringLiteral("ATLauncher.exe") } },
        { QStringLiteral("technic"), { QStringLiteral("TechnicLauncher.exe") } },
    };
    static const QHash<QString, QStringList> installed = {
        { QStringLiteral("modrinth"), { QStringLiteral("Programs/Modrinth App/Modrinth App.exe") } },
        { QStringLiteral("curseforge"), { QStringLiteral("Programs/CurseForge Windows/CurseForge.exe") } },
        { QStringLiteral("prism"), { QStringLiteral("Programs/PrismLauncher/prismlauncher.exe") } },
        { QStringLiteral("polymc"), { QStringLiteral("Programs/PolyMC/polymc.exe") } },
        { QStringLiteral("atlauncher"), { QStringLiteral("Programs/ATLauncher/ATLauncher.exe") } },
        { QStringLiteral("gdlauncher"), { QStringLiteral("Programs/GDLauncher Carbon/GDLauncher Carbon.exe"), QStringLiteral("Programs/gdlauncher/GDLauncher.exe") } },
        { QStringLiteral("xmcl"), { QStringLiteral("Programs/xmcl/X Minecraft Launcher.exe") } },
    };

    QStringList out;
    const QDir data(folder);
    for (const QString& name : beside.value(launcherId)) {
        // The instances folder is usually one below the launcher itself.
        out.append(clean(data.filePath(name)));
        out.append(clean(data.filePath(QStringLiteral("../") + name)));
    }
    if (scripted)
        return out;
    if (!places.localAppData.isEmpty()) {
        for (const QString& path : installed.value(launcherId))
            out.append(clean(QDir(places.localAppData).filePath(path)));
    }
    if (launcherId == QLatin1String("mojang")) {
        out.append(QStringLiteral("C:\\XboxGames\\Minecraft Launcher\\Content\\Minecraft.exe"));
        out.append(QStringLiteral("C:\\Program Files (x86)\\Minecraft Launcher\\MinecraftLauncher.exe"));
    }
    return out;
}

}  // namespace Onboarding
