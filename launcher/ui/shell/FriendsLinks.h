// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QUrl>
#include <QVariantList>

namespace Portal {

// Links the launcher is started with, or that a second launcher process hands to the running
// one: portal://pack/<id>, portal://friend/<username>, portal://instance/<id>, a pasted
// modrinth.com/share link, and the Modrinth App's modrinth:// links.
namespace FriendsLinks {

// Takes the links the new window acts on itself out of `urls` and hands them to it. What is
// left (files, modpack links, everything the older import code knows) stays in the list for
// that code. Does nothing when the new window is not the one in use.
void deliver(QList<QUrl>& urls);

// The invite id in whatever a person pasted: a modrinth.com/share link with or without its
// https://, a portal://pack link, or the bare id. Empty when it is none of those.
QString inviteIdFromText(const QString& text);

// What came of looking up an invite: "found", "already" (the pack is in the library),
// "gone" (it ran out, was used up or never was) or "offline" (Modrinth did not answer).
QString inviteOutcome(bool ok, int status, const QString& packId, bool alreadyHave);

// What came of sending a friend request, from Modrinth's answer: "sent", "notFound",
// "limited" (too many requests for now) or "offline".
QString requestOutcome(bool ok, int status);

// Whether adding `name` has nothing left to do: they are on the friends list, and the service does not wait for a yes
// from this account to them ("confirmed" is false then).
bool alreadyFriends(const QVariantList& friends, const QString& name);

}  // namespace FriendsLinks

}  // namespace Portal
