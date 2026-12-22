// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// The parts of reviews that need neither a network nor a window: what a project is called where they are kept,
// and what its rating says.
namespace Discovery {

// "AANobbMI" → "modrinth:AANobbMI", "cf:238222" → "curseforge:238222". Empty for what is no ID: Discover may only
// know a project by the word in its address.
QString reviewKey(const QString& key);
QString keyFromReview(const QString& project);

// { about, of10, lately? } out of the daily document's ratings, for a project that may be on both sites. The two are
// put together by how many answered. Empty while neither has enough.
QVariantMap ratingOf(const QJsonObject& ratings, const QStringList& projects);

}  // namespace Discovery
