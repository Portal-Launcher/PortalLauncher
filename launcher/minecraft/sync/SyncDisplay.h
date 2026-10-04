// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  Words for a settings page: a readable line for every change and skip, and
 *  the counts per category for one instance. Nothing here decides anything,
 *  and anything it has no friendly name for comes back as the raw key.
 */
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "minecraft/sync/SyncTypes.h"

namespace Sync {

/** "key-not-in-target": stable, for logs and for code that wants to branch on it. */
QString skipReasonCode(SkipReason reason);
/** "The instance does not have this setting.": a sentence for the UI. */
QString skipReasonText(SkipReason reason);

/** "Jump" for key_key.jump. Keys of mods, and anything else unknown, come back raw. */
QString friendlyKeyName(const QString& key);

/**
 * "Space", "Mouse 4", "Ctrl + K". Reads the named keys of 1.13 and newer
 * (key.keyboard.space, key.mouse.4, key.keyboard.k:CONTROL) and the numeric
 * codes of 1.12 and older (57, -97). Anything else comes back as written.
 */
QString friendlyKeyCode(const QString& value);

/** The value as the game's own settings screen shows it: "80" for a fov of 0.25, "On" for true. */
QString friendlyValue(const QString& key, const QString& value);

/**
 * The field of view in degrees. Every options.txt we know, from 1.8 to 26.2,
 * stores it as (degrees - 70) / 40: 0.0 is 70, 0.25 is 80, 1.0 is 110, -1.0 is
 * 30. Values that look like plain degrees (30 to 110) are taken as they are.
 * Returns -1 when the text is no number.
 */
double fovDegrees(const QString& value);

/** "FOV: 70 to 90", "Jump: Space to Mouse 4", "Server list: 2 servers added". */
QString describe(const Change& change);
/** "Jump: the instance does not have this setting." */
QString describe(const Skip& skip);

struct CategoryCount {
    Category category = Category::None;
    int changes = 0;
    int skipped = 0;
};

struct PlanSummary {
    Participant instance;
    Outcome outcome = Outcome::Ok;
    QList<CategoryCount> counts;  // only categories with something in them, in settings page order
    QStringList changeLines;      // one readable line per change, in plan order
    QStringList skipLines;        // the same for skipped items
    int totalChanges = 0;
    int totalSkipped = 0;
};

PlanSummary summarize(const Plan& plan);

}  // namespace Sync
