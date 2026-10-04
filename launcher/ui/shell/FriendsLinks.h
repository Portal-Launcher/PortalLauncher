// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QUrl>

namespace Portal {

// Links the launcher is started with, or that a second launcher process hands to the running
// one: portal://pack/<id>, portal://friend/<username>, portal://instance/<id>, a pasted
// modrinth.com/share link, and the Modrinth App's modrinth:// links.
namespace FriendsLinks {

// Takes the links the new window acts on itself out of `urls` and hands them to it. What is
// left (files, modpack links, everything the older import code knows) stays in the list for
// that code. Does nothing when the new window is not the one in use.
void deliver(QList<QUrl>& urls);

}  // namespace FriendsLinks

}  // namespace Portal
