// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include <functional>

#include "SocialJson.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"

// Changes to a shared pack that everybody gets before its owner makes a version of them.
//
// Modrinth takes versions from the owner only. A friend the owner lets change the pack sends what changed to Portal's
// service, which checks the right every time, and each launcher that plays the pack lays it over the owner's newest
// version. From there on it is an update like any other: the same files task, the same copy of the worlds, the same
// list of what changed. Only files from Modrinth are ever laid over, found by the version's id and held against the
// project and the hash that were named.
namespace PortalSocial {

struct LaidOver {
    // The owner's version with the changes in it, in the shape Modrinth's service gives it.
    QJsonObject version;
    // All of them as the service named them; the ones that are in it have "laid": true.
    QJsonArray live;
};
// `known` says what the versions are, `listed` which projects Modrinth shows to everybody. What does not fit the
// owner's version is left out, with everything that was sent together with it: the owner changed the same thing, and
// theirs counts.
// `loaders` are the versions there are of the pack's loader: another one would leave everybody with a game that can't start.
LaidOver layOver(const QJsonObject& version, const QJsonArray& live, const QHash<QString, VersionFacts>& known, const QStringList& listed, const QStringList& loaders = {});

// Anybody can start a list about any pack, so that a list says it is about this one proves nothing. The owner's is the one
// they started themselves (`mine`, by Portal's word). Everybody else's is the one the pack names, which only its owner can write.
struct ListHere {
    QString id;
    QString share;
    bool mine = false;
};
QString listOf(const QList<ListHere>& lists, const QString& share, bool owner, const QString& named);

// Which of them are in it, as a word two launchers agree on. Empty for none.
QString liveMark(const QJsonArray& live);

// Whether taking in the owner's version `newest` without Portal's word would take out what friends put in here.
bool wouldLose(const ModrinthShared::Attachment& here, int newest);

// The version before `version` when that one is not all there yet and `applied` is no newer than it; 0 for none.
int versionBefore(const QJsonObject& version, int applied);

// Asks for them and lays them over `version`. An owner's push that broke off leaves a version nobody can take, for days
// when they are away. What friends change must not wait for that, so it goes over the newest one that is all there. While Portal can't be reached, those that are here already stay
// for as long as the owner's version is the same. Is that a newer one, it comes without any, and with "portal_unsure"
// when wouldLose(). `then` gets no version when Modrinth did not answer.
using Laid = std::function<void(const QJsonObject& version, const QString& problem)>;
// Where a numbered version comes from when it isn't Modrinth itself.
using Earlier = std::function<void(QObject* ctx, const QString& share, int number, ModrinthShared::Callback then)>;
void withLive(QObject* ctx, const ModrinthShared::Attachment& here, const QJsonObject& version, const Laid& then, const Earlier& earlier = {});

}  // namespace PortalSocial
