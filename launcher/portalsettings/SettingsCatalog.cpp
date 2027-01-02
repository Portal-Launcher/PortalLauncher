// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsCatalog.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

namespace PortalSettings {

namespace {

constexpr Level B = Level::Basic;
constexpr Level A = Level::Advanced;

const char* const kUpdateTypes = "ModUpdateReleaseTypes";

}  // namespace

const QList<CatalogEntry>& launcherCatalog()
{
    static const QList<CatalogEntry> table = {
        // Opening and playing
        { "quitWhenGameEnds", "QuitAfterGameStop", Kind::Toggle, B },
        { "recordPlayTime", "RecordGameTime", Kind::Toggle, B },

        // Language and the window
        { "systemLocale", "UseSystemLocale", Kind::Toggle, B },
        { "systemTitleBar", "ShellCustomTitleBar", Kind::ToggleInverted, B },
        { "uiStyle", "ClassicInterface", Kind::Choice, B, 0, 0, "false=portal;true=prism" },

        // Mods and modpacks
        { "checkPackUpdates", "CheckPackUpdates", Kind::Toggle, B },
        { "modUpdateTypes", kUpdateTypes, Kind::Choice, B, 0, 0, "release;beta;all" },
        { "modUpdatesOnStart", "PortalUpdatesOnStart", Kind::Toggle, B },
        { "modUpdatesEvery", "PortalUpdatesEveryHours", Kind::Choice, B, 0, 0, "0=never;1=hourly;6=often;24=daily" },
        { "modMetadata", "ModMetadataDisabled", Kind::ToggleInverted, A },
        { "modDependencies", "ModDependenciesDisabled", Kind::ToggleInverted, A },
        { "blockedModsFallback", "FallbackMRBlockedMods", Kind::Toggle, A },
        { "fetchGameFilesOnCreate", "DownloadGameFilesDuringInstanceCreation", Kind::Toggle, A },

        // The card friends see on Discord
        { "discordLauncher", "DiscordShowLauncher", Kind::Toggle, B },
        { "discordName", "DiscordShowName", Kind::Toggle, B },
        { "discordVersion", "DiscordShowVersion", Kind::Toggle, B },
        { "discordLoader", "DiscordShowLoader", Kind::Toggle, B },
        { "discordElapsed", "DiscordShowElapsed", Kind::Toggle, B },
        { "discordPlayed", "DiscordShowPlaytime", Kind::Toggle, B },
        { "discordIcon", "DiscordShowIcon", Kind::Toggle, B },
        { "discordButton", "DiscordShowButton", Kind::Toggle, B },
        { "discordGetPortal", "DiscordShowGetPortal", Kind::Toggle, B },
        { "discordLine1", "DiscordLine1", Kind::Text, B },
        { "discordLine2", "DiscordLine2", Kind::Text, B },

        // Other folders
        { "modsDir", "CentralModsDir", Kind::Text, A },
        { "iconsDir", "IconsDir", Kind::Text, A },
        { "javaDir", "JavaDir", Kind::Text, A },
        { "skinsDir", "SkinsDir", Kind::Text, A },
        { "downloadsDir", "DownloadsDir", Kind::Text, A },
        { "downloadsRecursive", "DownloadsDirWatchRecursive", Kind::Toggle, A },
        { "moveBlockedMods", "MoveModsFromDownloadsDir", Kind::Toggle, A },

        // Downloads and the network
        { "concurrentDownloads", "NumberOfConcurrentDownloads", Kind::Number, B, 1, 32 },
        { "concurrentTasks", "NumberOfConcurrentTasks", Kind::Number, A, 1, 32 },
        { "downloadRetries", "NetworkRetryLimit", Kind::Number, A, 0, 10 },
        { "requestTimeout", "RequestTimeout", Kind::Number, A, 5, 600 },
        { "downloadLimit", "DownloadLimit", Kind::Number, B, 0, 1 << 20 },
        { "downloadLimitWhen", "DownloadLimitWhen", Kind::Choice, B, 0, 0, "always=always;playing=playing" },
        { "proxyType", "ProxyType", Kind::Choice, B, 0, 0, "Default=system;None=none;SOCKS5=socks5;HTTP=http" },
        { "proxyAddress", "ProxyAddr", Kind::Text, A },
        { "proxyPort", "ProxyPort", Kind::Number, A, 1, 65535 },
        { "proxyUser", "ProxyUser", Kind::Text, A },
        { "proxyPassword", "ProxyPass", Kind::Text, A },

        // External tools
        { "jsonEditor", "JsonEditor", Kind::Text, A },

        // Memory and Java
        { "minMemoryMb", "MinMemAlloc", Kind::Number, A, 128, 1 << 20 },
        { "lowMemoryWarning", "LowMemWarning", Kind::Toggle, A },
        { "javaDownload", "AutomaticJavaDownload", Kind::Toggle, A },
        { "javaUpdate", "AutomaticJavaUpdate", Kind::Toggle, A },
        { "skipJavaCheck", "IgnoreJavaCompatibility", Kind::Toggle, A },
        { "javaArguments", "JvmArgs", Kind::Text, A },
        { "gcTuning", "OptimizedGcArgs", Kind::Toggle, B },
        { "gcPreset", "OptimizedGcPreset", Kind::Choice, A, 0, 0, "g1=g1;shenandoah=shenandoah" },

        // The sandbox
        { "sandbox", "Sandbox", Kind::Toggle, B },
        { "sandboxHelpers", "SandboxHelpers", Kind::Toggle, A },

        // Game log
        { "consoleAutoClose", "AutoCloseConsole", Kind::Toggle, A },
        { "consoleFont", "ConsoleFont", Kind::Text, A },
        { "consoleFontSize", "ConsoleFontSize", Kind::Number, A, 5, 32 },
        { "consoleMaxLines", "ConsoleMaxLines", Kind::Number, A, 10000, 1000000 },
        { "consoleStopOnOverflow", "ConsoleOverflowStop", Kind::Toggle, A },

        // Commands around a launch
        { "preLoadCommand", "PreLoadCommand", Kind::Text, A },
        { "preLaunchCommand", "PreLaunchCommand", Kind::Text, A },
        { "wrapperCommand", "WrapperCommand", Kind::Text, A },
        { "postExitCommand", "PostExitCommand", Kind::Text, A },

        // Compatibility
        { "onlineFixes", "OnlineFixes", Kind::Toggle, A },
        { "nativeGlfw", "UseNativeGLFW", Kind::Toggle, A },
        { "glfwPath", "CustomGLFWPath", Kind::Text, A },
        { "nativeOpenAl", "UseNativeOpenAL", Kind::Toggle, A },
        { "openAlPath", "CustomOpenALPath", Kind::Text, A },
        { "nativeSdl", "UseNativeSDL", Kind::Toggle, A },
        { "sdlPath", "CustomSDLPath", Kind::Text, A },
        { "gameMode", "EnableFeralGamemode", Kind::Toggle, A, 0, 0, nullptr, Platform::Linux },
        { "mangoHud", "EnableMangoHud", Kind::Toggle, A, 0, 0, nullptr, Platform::Linux },
        { "discreteGpu", "UseDiscreteGpu", Kind::Toggle, A, 0, 0, nullptr, Platform::Linux },
        { "zink", "UseZink", Kind::Toggle, A, 0, 0, nullptr, Platform::Linux },

        // Services
        { "logUploadService", "PastebinType", Kind::Choice, A, 0, 0, "3=mclogs;0=nullpointer;1=hastebin;2=pastegg" },
        { "logUploadUrl", "PastebinCustomAPIBase", Kind::Link, A },
        { "metaUrl", "MetaURLOverride", Kind::Url, A },
        { "metaRefresh", "MetaRefreshOnLaunch", Kind::Toggle, A },
        { "resourceUrl", "ResourceURLOverride", Kind::Url, A },
        { "fmlLibsUrl", "LegacyFMLLibsURLOverride", Kind::Url, A },
        { "userAgent", "UserAgentOverride", Kind::Text, A },
        { "msaClientId", "MSAClientIDOverride", Kind::ClientId, A },
        { "curseforgeKey", "FlameKeyOverride", Kind::Text, A },
        { "modrinthToken", "ModrinthToken", Kind::Text, A },
    };
    return table;
}

const QList<CatalogEntry>& instanceCatalog()
{
    static const QList<CatalogEntry> table = {
        { "memoryMb", "MaxMemAlloc", Kind::Number, B, 512, 1 << 20, nullptr, Platform::Any, "OverrideMemory" },
        { "minMemoryMb", "MinMemAlloc", Kind::Number, A, 128, 1 << 20, nullptr, Platform::Any, "OverrideMemory" },
        { "lowMemoryWarning", "LowMemWarning", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideMemory" },

        { "javaPath", "JavaPath", Kind::Text, B, 0, 0, nullptr, Platform::Any, "OverrideJavaLocation" },
        { "skipJavaCheck", "IgnoreJavaCompatibility", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideJavaLocation" },

        { "javaArguments", "JvmArgs", Kind::Text, A, 0, 0, nullptr, Platform::Any, "OverrideJavaArgs" },
        { "gcTuning", "OptimizedGcArgs", Kind::Toggle, B, 0, 0, nullptr, Platform::Any, "OverrideJavaArgs" },
        { "gcPreset", "OptimizedGcPreset", Kind::Choice, A, 0, 0, "g1=g1;shenandoah=shenandoah", Platform::Any, "OverrideJavaArgs" },

        { "sandbox", "Sandbox", Kind::Toggle, B, 0, 0, nullptr, Platform::Any, "OverrideSandbox" },
        { "sandboxHelpers", "SandboxHelpers", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideSandbox" },

        { "maximized", "LaunchMaximized", Kind::Toggle, B, 0, 0, nullptr, Platform::Any, "OverrideWindow" },
        { "windowWidth", "MinecraftWinWidth", Kind::Number, B, 320, 7680, nullptr, Platform::Any, "OverrideWindow" },
        { "windowHeight", "MinecraftWinHeight", Kind::Number, B, 240, 4320, nullptr, Platform::Any, "OverrideWindow" },

        { "closeWhenGameStarts", "CloseAfterLaunch", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideMiscellaneous" },
        { "quitWhenGameEnds", "QuitAfterGameStop", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideMiscellaneous" },

        { "showConsole", "ShowConsole", Kind::Toggle, B, 0, 0, nullptr, Platform::Any, "OverrideConsole" },
        { "showConsoleOnError", "ShowConsoleOnError", Kind::Toggle, B, 0, 0, nullptr, Platform::Any, "OverrideConsole" },
        { "consoleAutoClose", "AutoCloseConsole", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideConsole" },

        { "preLoadCommand", "PreLoadCommand", Kind::Text, A, 0, 0, nullptr, Platform::Any, "OverrideCommands" },
        { "preLaunchCommand", "PreLaunchCommand", Kind::Text, A, 0, 0, nullptr, Platform::Any, "OverrideCommands" },
        { "wrapperCommand", "WrapperCommand", Kind::Text, A, 0, 0, nullptr, Platform::Any, "OverrideCommands" },
        { "postExitCommand", "PostExitCommand", Kind::Text, A, 0, 0, nullptr, Platform::Any, "OverrideCommands" },

        { "environment", "Env", Kind::Text, A, 0, 0, nullptr, Platform::Any, "OverrideEnv" },

        { "showPlayTime", "ShowGameTime", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideGameTime" },
        { "recordPlayTime", "RecordGameTime", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideGameTime" },
        { "countPlayTime", "CountGameTime", Kind::Toggle, A },
        { "discordHidden", "HideFromDiscord", Kind::Toggle, B },
        { "noPortalAgent", "NoPortalAgent", Kind::Toggle, A },

        { "onlineFixes", "OnlineFixes", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideLegacySettings" },

        { "nativeGlfw", "UseNativeGLFW", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideNativeWorkarounds" },
        { "glfwPath", "CustomGLFWPath", Kind::Text, A, 0, 0, nullptr, Platform::Any, "OverrideNativeWorkarounds" },
        { "nativeOpenAl", "UseNativeOpenAL", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideNativeWorkarounds" },
        { "openAlPath", "CustomOpenALPath", Kind::Text, A, 0, 0, nullptr, Platform::Any, "OverrideNativeWorkarounds" },
        { "nativeSdl", "UseNativeSDL", Kind::Toggle, A, 0, 0, nullptr, Platform::Any, "OverrideNativeWorkarounds" },
        { "sdlPath", "CustomSDLPath", Kind::Text, A, 0, 0, nullptr, Platform::Any, "OverrideNativeWorkarounds" },

        { "gameMode", "EnableFeralGamemode", Kind::Toggle, A, 0, 0, nullptr, Platform::Linux, "OverridePerformance" },
        { "mangoHud", "EnableMangoHud", Kind::Toggle, A, 0, 0, nullptr, Platform::Linux, "OverridePerformance" },
        { "discreteGpu", "UseDiscreteGpu", Kind::Toggle, A, 0, 0, nullptr, Platform::Linux, "OverridePerformance" },
        { "zink", "UseZink", Kind::Toggle, A, 0, 0, nullptr, Platform::Linux, "OverridePerformance" },

        // The instance's alone: nothing in the launcher's settings stands behind these.
        { "joinServer", "JoinServerOnLaunch", Kind::Toggle, B },
        { "joinServerAddress", "JoinServerOnLaunchAddress", Kind::Text, B },
        { "joinWorld", "JoinWorldOnLaunch", Kind::Text, B },
        { "ownAccount", "UseAccountForInstance", Kind::Toggle, B },
        { "accountId", "InstanceAccountId", Kind::Text, B },
        { "stayOnNewest", "UseLatestMinecraftVersion", Kind::Toggle, A },
        { "newestKind", "UseLatestMinecraftVersionType", Kind::Choice, A, 0, 0, "release=release;any=any" },
        { "dataPacksFolder", "GlobalDataPacksEnabled", Kind::Toggle, A },
        { "dataPacksPath", "GlobalDataPacksPath", Kind::Text, A },
    };
    return table;
}

const CatalogEntry* findEntry(const QList<CatalogEntry>& catalog, const QString& key)
{
    for (const CatalogEntry& entry : catalog) {
        if (key == QLatin1String(entry.key))
            return &entry;
    }
    return nullptr;
}

QStringList gateIds(const QList<CatalogEntry>& catalog, const QString& gate)
{
    QStringList ids;
    if (gate.isEmpty())
        return ids;
    for (const CatalogEntry& entry : catalog) {
        if (gate == QLatin1String(entry.gate))
            ids.append(QString::fromLatin1(entry.id));
    }
    return ids;
}

QVariantMap levels(const QList<CatalogEntry>& catalog, const QStringList& moreAdvanced)
{
    QVariantMap out;
    for (const CatalogEntry& entry : catalog)
        out.insert(QString::fromLatin1(entry.key), entry.level == Level::Advanced ? QStringLiteral("advanced") : QStringLiteral("basic"));
    for (const QString& key : moreAdvanced)
        out.insert(key, QStringLiteral("advanced"));
    return out;
}

QStringList advancedKeys(const QList<CatalogEntry>& catalog)
{
    QStringList out;
    for (const CatalogEntry& entry : catalog) {
        if (entry.level == Level::Advanced)
            out.append(QString::fromLatin1(entry.key));
    }
    return out;
}

QString tidyUrl(const QString& text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return {};
    QUrl url(trimmed);
    if (!url.isValid() || url.scheme().isEmpty() || url.host().isEmpty())
        return {};
    if (!url.path().endsWith(QLatin1Char('/')))
        url.setPath(url.path() + QLatin1Char('/'));
    const QString host = url.host();
    const bool here = host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1") || host == QLatin1String("::1");
    // Game files and sign-in details go over these; only this PC itself may be asked without encryption.
    if (url.scheme() == QLatin1String("http") && !here)
        url.setScheme(QStringLiteral("https"));
    return url.toString();
}

bool isLink(const QString& text)
{
    static const QRegularExpression link(QStringLiteral("^https?://\\S+$"), QRegularExpression::CaseInsensitiveOption);
    return link.match(text.trimmed()).hasMatch();
}

bool isClientId(const QString& text)
{
    static const QRegularExpression id(
        QRegularExpression::anchoredPattern(QStringLiteral("[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}")));
    return id.match(text.trimmed().toLower()).hasMatch();
}

QString updateTypesToPage(const QString& stored)
{
    QStringList kinds;
    for (const QJsonValue& value : QJsonDocument::fromJson(stored.toUtf8()).array())
        kinds.append(value.toString());
    // An empty list is the launcher's way of saying every kind.
    if (kinds.isEmpty() || kinds.contains(QStringLiteral("alpha")))
        return QStringLiteral("all");
    return kinds.contains(QStringLiteral("beta")) ? QStringLiteral("beta") : QStringLiteral("release");
}

QString updateTypesToStored(const QString& page)
{
    if (page == QLatin1String("release"))
        return QStringLiteral("[\"release\"]");
    if (page == QLatin1String("beta"))
        return QStringLiteral("[\"release\", \"beta\"]");
    if (page == QLatin1String("all"))
        return QStringLiteral("[]");
    return {};
}

namespace {

// "stored=page;stored=page" as pairs.
QList<QPair<QString, QString>> choicePairs(const char* choices)
{
    QList<QPair<QString, QString>> out;
    for (const QString& part : QString::fromLatin1(choices).split(QLatin1Char(';'), Qt::SkipEmptyParts))
        out.append({ part.section(QLatin1Char('='), 0, 0), part.section(QLatin1Char('='), 1) });
    return out;
}

}  // namespace

QVariant toPage(const CatalogEntry& entry, const QVariant& stored)
{
    switch (entry.kind) {
        case Kind::Toggle:
            return stored.toBool();
        case Kind::ToggleInverted:
            return !stored.toBool();
        case Kind::Number:
            return stored.toInt();
        case Kind::Text:
        case Kind::Url:
        case Kind::Link:
        case Kind::ClientId:
            return stored.toString();
        case Kind::Choice: {
            if (qstrcmp(entry.id, kUpdateTypes) == 0)
                return updateTypesToPage(stored.toString());
            const auto pairs = choicePairs(entry.choices);
            for (const auto& pair : pairs) {
                if (pair.first.compare(stored.toString(), Qt::CaseInsensitive) == 0)
                    return pair.second;
            }
            // Something this build does not know: shown as the first choice, never written back unasked.
            return pairs.isEmpty() ? QString() : pairs.first().second;
        }
    }
    return {};
}

QVariant toStored(const CatalogEntry& entry, const QVariant& page)
{
    switch (entry.kind) {
        case Kind::Toggle:
            return page.toBool();
        case Kind::ToggleInverted:
            return !page.toBool();
        case Kind::Number: {
            bool ok = false;
            const int number = page.toInt(&ok);
            if (!ok)
                return {};
            return entry.max > entry.min ? std::clamp(number, entry.min, entry.max) : number;
        }
        case Kind::Text:
            // One line: none of these can hold a line break, and a pasted one would split a command.
            return page.toString().replace(QLatin1Char('\n'), QLatin1Char(' ')).replace(QLatin1Char('\r'), QLatin1Char(' ')).trimmed();
        case Kind::Url: {
            const QString text = page.toString().trimmed();
            if (text.isEmpty())
                return QString();
            const QString tidy = tidyUrl(text);
            return tidy.isEmpty() ? QVariant() : QVariant(tidy);
        }
        case Kind::Link: {
            const QString text = page.toString().trimmed();
            if (text.isEmpty())
                return QString();
            return isLink(text) ? QVariant(text) : QVariant();
        }
        case Kind::ClientId: {
            const QString text = page.toString().trimmed().toLower();
            if (text.isEmpty())
                return QString();
            return isClientId(text) ? QVariant(text) : QVariant();
        }
        case Kind::Choice: {
            if (qstrcmp(entry.id, kUpdateTypes) == 0) {
                const QString list = updateTypesToStored(page.toString());
                return list.isEmpty() ? QVariant() : QVariant(list);
            }
            for (const auto& pair : choicePairs(entry.choices)) {
                if (pair.second == page.toString()) {
                    bool number = false;
                    const int asNumber = pair.first.toInt(&number);
                    return number ? QVariant(asNumber) : QVariant(pair.first);
                }
            }
            return {};
        }
    }
    return {};
}

}  // namespace PortalSettings
