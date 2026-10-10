// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - Modrinth Shared Instances support
 *
 *  Update path for this custom build: official Prism updates would erase the
 *  Shared Instances features, so "Check for Updates" instead rebases the
 *  feature branch onto the newest Prism release, rebuilds, and relaunches —
 *  via the upgrade script that ships with the fork.
 */
#pragma once

#include <QString>

#include <functional>

class QWidget;

namespace ForkUpdater {

/** True when the upgrade script is present on this machine. */
bool available();

QString scriptPath();

/**
 * Check GitHub for a newer Prism release.
 * silent: only speak up when an update actually exists (startup check),
 * rate-limited to once per day.
 */
void check(QWidget* parent, bool silent);

/** What a check found, for a caller that shows it itself. */
struct Answer {
    bool ok = false;      // false: `error` says why the check did not work
    bool newer = false;   // a release newer than this build exists
    QString current;
    QString latest;
    QString error;
};

/** The same check without any window. `done` is called once, on `context`'s thread. */
void ask(QObject* context, std::function<void(const Answer&)> done);

/** Whether `latest` is a newer version than `current` ("1.0.8" against "1.0.8-something"). Empty or odd text is never newer. */
bool isNewer(const QString& latest, const QString& current);

/**
 * Starts the upgrade script and asks the launcher to quit. Returns a reason
 * when it could not (a game is running, the script would not start).
 */
QString startUpgrade();

}  // namespace ForkUpdater
