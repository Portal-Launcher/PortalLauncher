// SPDX-License-Identifier: GPL-3.0-only
#include "ImportMarks.h"

#include <QDir>
#include <QHash>

namespace Onboarding {

namespace {

// Folders are told the way this system writes them: "%APPDATA%\ModrinthApp" on Windows,
// "~/.local/share/PrismLauncher" elsewhere.
#ifdef Q_OS_WIN
constexpr QChar separator = QLatin1Char('\\');
#else
constexpr QChar separator = QLatin1Char('/');
#endif

// Windows and macOS (as it comes) do not care about case in a path; Linux does.
#ifdef Q_OS_LINUX
constexpr Qt::CaseSensitivity pathCase = Qt::CaseSensitive;
#else
constexpr Qt::CaseSensitivity pathCase = Qt::CaseInsensitive;
#endif

QString clean(const QString& path)
{
    QString out = QDir::toNativeSeparators(QDir::cleanPath(path));
    // A trailing separator goes, but not the one of a root ("C:\", "/").
#ifdef Q_OS_WIN
    const qsizetype root = 3;
#else
    const qsizetype root = 1;
#endif
    while (out.endsWith(separator) && out.size() > root)
        out.chop(1);
    return out;
}

// Whether `path` is `root` or inside it, and if so what is left of it under there.
bool under(const QString& path, const QString& root, QString* rest)
{
    if (root.isEmpty())
        return false;
    const QString base = clean(root);
    if (path.compare(base, pathCase) == 0) {
        rest->clear();
        return true;
    }
    if (!path.startsWith(base + separator, pathCase))
        return false;
    *rest = path.mid(base.size() + 1);
    return true;
}

}  // namespace

Places Places::ofThisPc()
{
    Places places;
    places.home = QDir::homePath();
#ifdef Q_OS_WIN
    places.appData = qEnvironmentVariable("APPDATA");
    places.localAppData = qEnvironmentVariable("LOCALAPPDATA");
#endif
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
#ifdef Q_OS_WIN
    const char* homeName = "%USERPROFILE%";
#else
    const char* homeName = "~";
#endif
    const struct {
        const char* name;
        QString root;
    } known[] = { { "%APPDATA%", places.appData }, { "%LOCALAPPDATA%", places.localAppData }, { homeName, places.home } };
    for (const auto& place : known) {
        if (under(path, place.root, &rest)) {
            lead = QString::fromLatin1(place.name);
            break;
        }
    }

    QStringList parts = rest.split(separator, Qt::SkipEmptyParts);
    if (lead.isEmpty() && !parts.isEmpty()) {
#ifdef Q_OS_WIN
        // "D:" alone is not a folder anyone reads; keep it with the next one.
        lead = parts.takeFirst();
        if (lead.endsWith(QLatin1Char(':')) && !parts.isEmpty())
            lead += separator + parts.takeFirst();
#else
        lead = separator + parts.takeFirst();
#endif
    }
    if (parts.size() > 3)
        parts = QStringList{ parts.first(), QStringLiteral("..."), parts.at(parts.size() - 2), parts.last() };
    if (parts.isEmpty())
        return lead.isEmpty() ? QString(separator) : lead;
    return lead + separator + parts.join(separator);
}

QStringList programCandidates(const QString& launcherId, const QString& folder, const Places& places, bool scripted)
{
    QStringList out;
#if defined(Q_OS_WIN)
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
#elif defined(Q_OS_MACOS)
    // A Mac program is an app bundle, and the bundle carries the icon. They live in
    // /Applications, or in the user's own Applications folder; none sits beside its data.
    Q_UNUSED(folder)
    static const QHash<QString, QStringList> installed = {
        { QStringLiteral("modrinth"), { QStringLiteral("Modrinth App.app") } },
        { QStringLiteral("curseforge"), { QStringLiteral("CurseForge.app") } },
        { QStringLiteral("prism"), { QStringLiteral("Prism Launcher.app"), QStringLiteral("PrismLauncher.app") } },
        { QStringLiteral("multimc"), { QStringLiteral("MultiMC.app") } },
        { QStringLiteral("polymc"), { QStringLiteral("PolyMC.app") } },
        { QStringLiteral("atlauncher"), { QStringLiteral("ATLauncher.app") } },
        { QStringLiteral("gdlauncher"), { QStringLiteral("GDLauncher.app"), QStringLiteral("GDLauncher Carbon.app") } },
        { QStringLiteral("xmcl"), { QStringLiteral("X Minecraft Launcher.app") } },
        { QStringLiteral("technic"), { QStringLiteral("TechnicLauncher.app") } },
        { QStringLiteral("mojang"), { QStringLiteral("Minecraft.app") } },
    };
    if (scripted)
        return out;
    QStringList roots{ QStringLiteral("/Applications") };
    if (!places.home.isEmpty())
        roots.append(QDir(places.home).filePath(QStringLiteral("Applications")));
    for (const QString& root : roots) {
        for (const QString& name : installed.value(launcherId))
            out.append(clean(QDir(root).filePath(name)));
    }
#else
    // A Linux program file carries no icon of its own (that lives in a desktop file and an icon
    // theme), so there is nothing to read here: the list shows the launcher's colour instead.
    Q_UNUSED(launcherId)
    Q_UNUSED(folder)
    Q_UNUSED(places)
    Q_UNUSED(scripted)
#endif
    return out;
}

}  // namespace Onboarding
