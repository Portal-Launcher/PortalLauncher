// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  Which files we look at, which category each key belongs to, and which keys
 *  are never shared. The tables themselves live in SyncRules.cpp, in one
 *  place, so adding a key is a one-word change.
 */
#pragma once

#include <QList>
#include <QString>

#include "minecraft/sync/OptionsDocument.h"
#include "minecraft/sync/SyncTypes.h"

namespace Sync {

/** Paths relative to an instance's game dir. These double as the file ids in plans and in the store. */
namespace Files {
inline const QString Options = QStringLiteral("options.txt");
inline const QString OptiFine = QStringLiteral("optionsof.txt");
inline const QString OptiFineShaders = QStringLiteral("optionsshaders.txt");
inline const QString Iris = QStringLiteral("config/iris.properties");
inline const QString Sodium = QStringLiteral("config/sodium-options.json");
inline const QString Servers = QStringLiteral("servers.dat");
}  // namespace Files

/**
 * Whether a setting is about the player and not about the PC, so that it may follow them to their other PCs: keys, sound,
 * language and chat. Never graphics, and never anything that names a server.
 */
bool followsPlayer(const QString& file, const QString& key);
/** Whether a value from another PC can stand in a settings file at all: one line, and no longer than a setting ever is. */
bool canStandInFile(const QString& value);

/** A whole-file item has exactly one entry in the store, under this key. */
inline const QString WholeFileKey = QStringLiteral("*");

struct SyncFile {
    QString path;
    OptionsDocument::Syntax syntax = OptionsDocument::Syntax::ColonLines;
    bool wholeFile = false;  // never parsed, merged through a WholeFileMerger
};

/** Every file the engine reads, options.txt first. */
const QList<SyncFile>& syncFiles();
const SyncFile* findSyncFile(const QString& path);

enum class DenyReason {
    NotDenied,
    DataVersion,  // the file's own format marker
    Session,      // describes the last run, not a preference
    Telemetry,
    Onboarding,       // "has seen this hint" flags
    MachineSpecific,  // devices, monitor modes, driver switches
    AccountSpecific,
};

/** None for keys we do not know and for keys on the deny list: both are left alone. */
Category categoryFor(const QString& file, const QString& key);
DenyReason denyReason(const QString& file, const QString& key);

/** Every category some key of this file can belong to, so a file nobody wants is not even opened. */
Categories categoriesOfFile(const QString& file);

/** Categories in the order the settings page lists them. */
const QList<Category>& categoryOrder();

/** Stable ids used in the store file. */
QString categoryId(Category category);
Category categoryFromId(const QString& id);

/** What a settings page needs to draw one switch. The id never changes; the texts may. */
struct CategoryInfo {
    Category category = Category::None;
    QString id;           // "controls": safe to keep in settings and in the store
    QString name;         // "Controls"
    QString description;  // one line, for under the switch
};

/** Every category, in the order the settings page lists them. Built per call so the texts follow the UI language. */
QList<CategoryInfo> categoryInfos();
CategoryInfo categoryInfo(Category category);

/**
 * True before 1.13, when the game moved to LWJGL 3. Older versions write key
 * binds as numbers and resource packs as bare file names, so their values
 * cannot be traded with newer versions even where the keys match.
 */
bool isLegacyVersion(const QString& minecraftVersion);

/** The clouds were a plain switch before 1.8, which takes the word "fast" for off. False for an unknown version. */
bool readsFastClouds(const QString& minecraftVersion);

/**
 * True from 1.19 on: a number in options.txt that the game's own slider does not reach is thrown away when the file
 * is read, and the default is written in its place. Older versions take it. An unknown version is taken for a new one.
 */
bool resetsOutOfRange(const QString& minecraftVersion);

}  // namespace Sync
