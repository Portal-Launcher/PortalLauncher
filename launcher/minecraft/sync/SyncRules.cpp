// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/SyncRules.h"

#include <QHash>
#include <QObject>
#include <QSet>

#include <algorithm>
#include <utility>

namespace Sync {

namespace {

struct CategoryRow {
    const QString* file;
    Category category;
    const char* keys;  // space separated: exact keys, "prefix*", or "*" for every key in the file
};

struct DenyRow {
    const QString* file;
    DenyReason reason;
    const char* keys;
};

// ---------------------------------------------------------------------------
// The category table. A key that matches no row belongs to no category and is
// never read or written, which is what we want for anything a mod invents.
// Exact keys win over prefixes; the deny list below wins over everything.
// ---------------------------------------------------------------------------
const CategoryRow kCategories[] = {
    { &Files::Options, Category::Controls,
      "key_* mouseSensitivity mouseWheelSensitivity invertYMouse invertXMouse rawMouseInput discrete_mouse_scroll "
      "touchscreen autoJump toggleCrouch toggleSprint toggleAttack toggleUse sprintWindow rotateWithMinecart "
      "operatorItemsTab allowCursorChanges pauseOnLostFocus" },

    { &Files::Options, Category::Video,
      "fov gamma renderDistance simulationDistance entityDistanceScaling guiScale maxFps enableVsync fullscreen "
      "exclusiveFullscreen graphicsMode graphicsPreset fancyGraphics ao prioritizeChunkUpdates biomeBlendRadius "
      "renderClouds cloudRange particles mipmapLevels entityShadows bobView attackIndicator improvedTransparency "
      "cutoutLeaves chunkSectionFadeInTime maxAnisotropyBit textureFiltering vignette weatherRadius "
      "inactivityFpsLimit showAutosaveIndicator advancedItemTooltips heldItemTooltips hideSplashTexts anaglyph3d "
      "fboEnable useVbo" },

    { &Files::Options, Category::Audio, "soundCategory_* directionalAudio musicFrequency musicToast" },

    { &Files::Options, Category::Accessibility,
      "lang narrator narratorHotkey showSubtitles highContrast highContrastBlockOutline forceUnicodeFont "
      "japaneseGlyphVariants textBackgroundOpacity backgroundForChatOnly fovEffectScale screenEffectScale "
      "darknessEffectScale damageTiltStrength glintSpeed glintStrength hideLightningFlashes "
      "darkMojangStudiosBackground panoramaScrollSpeed menuBackgroundBlurriness notificationDisplayTime" },

    { &Files::Options, Category::Chat,
      "chatVisibility chatColors chatLinks chatLinksPrompt chatOpacity chatLineSpacing chatScale chatWidth "
      "chatHeightFocused chatHeightUnfocused chatDelay chatPreview autoSuggestions saveChatDrafts reducedDebugInfo "
      "hideMatchedNames hideServerAddress allowServerListing onlyShowSecureChat realmsNotifications sharePresence "
      "inGameNotification" },

    { &Files::Options, Category::Skin, "modelPart_* mainHand showCape" },

    { &Files::Options, Category::ResourcePacks, "resourcePacks" },

    // Shader and performance mods. These are synced key by key, not as whole
    // files, for the same reason options.txt is: the key sets differ between
    // mod versions (the three sodium-options.json files in testdata share
    // barely half their keys), so copying a file would hand an older mod keys
    // it does not know and take away ones it needs. Key level also lets the
    // deny list keep Sodium's "has seen the donation prompt" flags local.
    { &Files::OptiFine, Category::ModSettings, "of*" },
    { &Files::OptiFine, Category::Controls, "key_*" },
    { &Files::OptiFineShaders, Category::ModSettings, "*" },
    { &Files::Iris, Category::ModSettings, "enableShaders shaderPack maxShadowRenderDistance colorSpace allowUnknownShaders" },
    { &Files::Sodium, Category::ModSettings, "quality.* performance.* advanced.*" },
};

// ---------------------------------------------------------------------------
// The deny list: keys that must stay with their instance no matter what.
// ---------------------------------------------------------------------------
const DenyRow kDenied[] = {
    { &Files::Options, DenyReason::DataVersion, "version" },
    // incompatibleResourcePacks is the game's note of which packs it warned about on this version
    { &Files::Options, DenyReason::Session, "lastServer startedCleanly incompatibleResourcePacks" },
    { &Files::Options, DenyReason::Telemetry, "telemetryOptInExtra snooperEnabled" },
    { &Files::Options, DenyReason::Onboarding,
      "onboardAccessibility tutorialStep skipMultiplayerWarning skipRealms32bitWarning joinedFirstServer "
      "hideBundleTutorial showInventoryAchievementHint" },
    { &Files::Options, DenyReason::MachineSpecific,
      "soundDevice fullscreenResolution overrideWidth overrideHeight glDebugVerbosity preferredGraphicsBackend "
      "useNativeTransport syncChunkWrites" },
    // the Twitch integration of 1.7 to 1.8 kept stream keys and server choices here
    { &Files::Options, DenyReason::AccountSpecific, "stream*" },

    { &Files::OptiFine, DenyReason::MachineSpecific, "ofFullscreenMode" },
    { &Files::Iris, DenyReason::Onboarding, "disableUpdateMessage" },
    { &Files::Sodium, DenyReason::Onboarding, "notifications.*" },
};

struct FileRules {
    QHash<QString, Category> exact;
    QList<std::pair<QString, Category>> prefixes;
    Category everything = Category::None;
    QHash<QString, DenyReason> deniedExact;
    QList<std::pair<QString, DenyReason>> deniedPrefixes;
};

QStringList words(const char* keys)
{
    return QString::fromLatin1(keys).split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

// The tables are written for people; lookups go through this index so that
// classifying a file with hundreds of key binds stays a hash probe per key.
const QHash<QString, FileRules>& rules()
{
    static const QHash<QString, FileRules> built = [] {
        QHash<QString, FileRules> out;
        for (const CategoryRow& row : kCategories) {
            FileRules& file = out[*row.file];
            for (const QString& word : words(row.keys)) {
                if (word == QLatin1String("*"))
                    file.everything = row.category;
                else if (word.endsWith(QLatin1Char('*')))
                    file.prefixes.append({ word.chopped(1), row.category });
                else
                    file.exact.insert(word, row.category);
            }
        }
        for (const DenyRow& row : kDenied) {
            FileRules& file = out[*row.file];
            for (const QString& word : words(row.keys)) {
                if (word.endsWith(QLatin1Char('*')))
                    file.deniedPrefixes.append({ word.chopped(1), row.reason });
                else
                    file.deniedExact.insert(word, row.reason);
            }
        }
        return out;
    }();
    return built;
}

DenyReason denied(const FileRules& file, const QString& key)
{
    const auto exact = file.deniedExact.constFind(key);
    if (exact != file.deniedExact.constEnd())
        return *exact;
    for (const auto& [prefix, reason] : file.deniedPrefixes) {
        if (key.startsWith(prefix))
            return reason;
    }
    return DenyReason::NotDenied;
}

struct CategoryId {
    Category category;
    const char* id;
};

const CategoryId kCategoryIds[] = {
    { Category::Controls, "controls" },
    { Category::Video, "video" },
    { Category::Audio, "audio" },
    { Category::Accessibility, "accessibility" },
    { Category::Chat, "chat" },
    { Category::Skin, "skin" },
    { Category::ResourcePacks, "resource-packs" },
    { Category::ModSettings, "mod-settings" },
    { Category::ServerList, "server-list" },
};

}  // namespace

const QList<SyncFile>& syncFiles()
{
    using Syntax = OptionsDocument::Syntax;
    static const QList<SyncFile> files = {
        { Files::Options, Syntax::ColonLines, false },
        { Files::OptiFine, Syntax::ColonLines, false },
        { Files::OptiFineShaders, Syntax::Properties, false },
        { Files::Iris, Syntax::Properties, false },
        { Files::Sodium, Syntax::Json, false },
        { Files::Servers, Syntax::ColonLines, true },
    };
    return files;
}

const SyncFile* findSyncFile(const QString& path)
{
    for (const SyncFile& file : syncFiles()) {
        if (file.path == path)
            return &file;
    }
    return nullptr;
}

DenyReason denyReason(const QString& file, const QString& key)
{
    const auto it = rules().constFind(file);
    return it == rules().constEnd() ? DenyReason::NotDenied : denied(*it, key);
}

Category categoryFor(const QString& file, const QString& key)
{
    if (file == Files::Servers)
        return key == WholeFileKey ? Category::ServerList : Category::None;

    const auto it = rules().constFind(file);
    if (it == rules().constEnd())
        return Category::None;
    if (denied(*it, key) != DenyReason::NotDenied)
        return Category::None;

    const auto exact = it->exact.constFind(key);
    if (exact != it->exact.constEnd())
        return *exact;
    for (const auto& [prefix, category] : it->prefixes) {
        if (key.startsWith(prefix))
            return category;
    }
    return it->everything;
}

bool followsPlayer(const QString& file, const QString& key)
{
    if (file != Files::Options && file != Files::OptiFine)
        return false;
    // A touchscreen, how the mouse is read, and the blur the graphics card has to draw belong to the PC.
    static const QSet<QString> ofThePc = { QStringLiteral("touchscreen"), QStringLiteral("rawMouseInput"), QStringLiteral("menuBackgroundBlurriness") };
    const Categories travels = Category::Controls | Category::Audio | Category::Accessibility | Category::Chat;
    const Category category = categoryFor(file, key);
    return category != Category::None && travels.testFlag(category) && !ofThePc.contains(key);
}

bool canStandInFile(const QString& value)
{
    return value.size() <= 2000 && std::none_of(value.cbegin(), value.cend(), [](QChar c) { return c.unicode() < 0x20 || c.unicode() == 0x7f; });
}

Categories categoriesOfFile(const QString& file)
{
    Categories out;
    for (const CategoryRow& row : kCategories) {
        if (*row.file == file)
            out |= row.category;
    }
    if (file == Files::Servers)
        out |= Category::ServerList;
    return out;
}

const QList<Category>& categoryOrder()
{
    static const QList<Category> order = [] {
        QList<Category> out;
        for (const CategoryId& entry : kCategoryIds)
            out.append(entry.category);
        return out;
    }();
    return order;
}

QString categoryId(Category category)
{
    for (const CategoryId& entry : kCategoryIds) {
        if (entry.category == category)
            return QString::fromLatin1(entry.id);
    }
    return QStringLiteral("none");
}

Category categoryFromId(const QString& id)
{
    for (const CategoryId& entry : kCategoryIds) {
        if (id == QLatin1String(entry.id))
            return entry.category;
    }
    return Category::None;
}

QList<CategoryInfo> categoryInfos()
{
    const auto info = [](Category category, const QString& name, const QString& description) {
        return CategoryInfo{ category, categoryId(category), name, description };
    };
    return {
        info(Category::Controls, QObject::tr("Controls"),
             QObject::tr("Key binds, mouse settings and the toggles for sneaking, sprinting and attacking.")),
        info(Category::Video, QObject::tr("Video"),
             QObject::tr("Field of view, brightness, render distance, graphics quality and frame rate.")),
        info(Category::Audio, QObject::tr("Audio"), QObject::tr("Master volume, the volume of each sound group and directional audio.")),
        info(Category::Accessibility, QObject::tr("Accessibility and language"),
             QObject::tr("Language, subtitles, narrator, text readability and screen effect strength.")),
        info(Category::Chat, QObject::tr("Chat and multiplayer"),
             QObject::tr("How chat looks and behaves, and what servers may see or list.")),
        info(Category::Skin, QObject::tr("Skin layers and main hand"),
             QObject::tr("Which parts of your skin show, and which hand is your main one.")),
        info(Category::ResourcePacks, QObject::tr("Resource pack order"),
             QObject::tr("Which resource packs are on and in what order, limited to packs each instance has.")),
        info(Category::ModSettings, QObject::tr("Shader and performance mods"),
             QObject::tr("OptiFine, Iris and Sodium settings, for the instances that have those mods.")),
        info(Category::ServerList, QObject::tr("Server list"),
             QObject::tr("The saved multiplayer servers. Missing servers are added to an instance, none are taken away.")),
    };
}

CategoryInfo categoryInfo(Category category)
{
    for (const CategoryInfo& info : categoryInfos()) {
        if (info.category == category)
            return info;
    }
    return {};
}

namespace {

// Whether a version is older than 1.`minorWanted`, whose first weekly snapshot was `yearWanted`w`weekWanted`.
// False for one nobody can tell.
bool isBefore(const QString& minecraftVersion, int minorWanted, int yearWanted, int weekWanted)
{
    const QString version = minecraftVersion.trimmed();
    if (version.isEmpty())
        return false;

    // classic, indev, infdev, alpha and beta ids: "c0.30", "inf-20100618", "a1.2.6", "b1.7.3", "rd-132211"
    if (version.at(0).isLetter())
        return true;

    // weekly snapshots
    if (version.size() >= 6 && version.at(2) == QLatin1Char('w')) {
        bool yearOk = false;
        bool weekOk = false;
        const int year = version.left(2).toInt(&yearOk);
        const int week = version.mid(3, 2).toInt(&weekOk);
        if (yearOk && weekOk)
            return year < yearWanted || (year == yearWanted && week < weekWanted);
    }

    // releases: "1.12.2", "1.21.11", "26.1", also "1.14.4-pre3"
    const QStringList parts = version.split(QLatin1Char('.'));
    if (parts.size() < 2)
        return false;
    bool majorOk = false;
    const int major = parts.at(0).toInt(&majorOk);
    if (!majorOk || major != 1)
        return false;
    QString minorText = parts.at(1);
    qsizetype digits = 0;
    while (digits < minorText.size() && minorText.at(digits).isDigit())
        ++digits;
    bool minorOk = false;
    const int minor = minorText.left(digits).toInt(&minorOk);
    return minorOk && minor < minorWanted;
}

}  // namespace

bool isLegacyVersion(const QString& minecraftVersion)
{
    // "17w43a" was the first one on the 1.13 code
    return isBefore(minecraftVersion, 13, 17, 43);
}

bool readsFastClouds(const QString& minecraftVersion)
{
    return !minecraftVersion.trimmed().isEmpty() && !isBefore(minecraftVersion, 8, 14, 2);
}

bool resetsOutOfRange(const QString& minecraftVersion)
{
    return !isBefore(minecraftVersion, 19, 22, 12);
}

}  // namespace Sync
