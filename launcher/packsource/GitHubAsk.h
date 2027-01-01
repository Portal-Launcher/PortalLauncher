// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>

#include <functional>

#include "discover/DiscoverFetch.h"

// GitHub answers sixty questions an hour for everybody behind one address, so what it said is kept and asked for again
// only when it is old, and then only whether it changed. When it has had enough, nothing is sent until the time it named.
// Nobody is signed in and nothing is sent along but the address and the launcher's usual name.
namespace GitHubPacks {

enum class Ask {
    // Somebody is looking at it: what was said in the last ten minutes will do.
    Page,
    // A look for updates in the background: a few hours old will do.
    Seldom,
    // "Try again" and "check now": only the last minute's.
    Now,
};

using Done = std::function<void(const Discovery::Reply&)>;

// The repository and its README, as readProject() takes it, and its releases, as readReleases() does. On the window's
// thread, and `done` is never called once `owner` is gone.
// Nothing older than that is ever handed over: what was seen before is for whoever shows it to keep. "rateLimited" has the seconds to wait in `retryAfter`.
void askProject(QObject* owner, const QString& repo, Ask how, Done done);
void askReleases(QObject* owner, const QString& repo, Ask how, Done done);

// What went wrong, for a person to read: `problem` as in Discovery::Reply.
QString problemText(const QString& problem);
// In milliseconds; 0 when GitHub can be asked.
qint64 freeAgainAt();

}  // namespace GitHubPacks
