// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  How the shared settings look in the player's Portal account, for their other
 *  PCs: one named field for each setting that is about the player (followsPlayer),
 *  and one for each server. What comes back was written somewhere else, maybe by a
 *  newer Portal, so everything in it is looked at before it gets near a game's file.
 */
#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>

#include "minecraft/ServersDat.h"
#include "minecraft/sync/SyncTypes.h"

namespace Sync::OnAccount {

/** `file` and `key` as one field name, and empty for what stays on this PC. */
QString fieldOf(const QString& file, const QString& key);

/** The values of `categories`, by field. */
QJsonObject fields(const QList<SharedValue>& values, Categories categories = allCategories());

/**
 * The settings `names` of an account document, those this build knows and a settings file can hold. `at` has when each was
 * changed; a time that lies ahead is taken for now, so that a wrong clock does not win for ever.
 */
QList<SharedValue> values(const QJsonObject& fields, const QJsonObject& at, const QStringList& names, const QString& sourceName, const QDateTime& now);

/**
 * What the account has and this PC does not, or has differently. `declined` holds what the player said no to, by field;
 * it counts for that value only.
 */
QStringList differing(const QJsonObject& here, const QJsonObject& there, const QJsonObject& declined);

// ---- the server list --------------------------------------------------------

inline constexpr int kMostServers = 200;

/** `seen`: addresses that were in this PC's list before. One of them that is gone now was taken off, and says so with a null. */
QJsonObject serverFields(const QList<ServersDat::Entry>& servers, const QSet<QString>& seen);
/** The servers among `changed` that can be added here. One that was taken off elsewhere stays here. */
QList<ServersDat::Entry> serversToAdd(const QJsonObject& changed);
QString serverField(const QString& address);

}  // namespace Sync::OnAccount
