// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QUrl>

namespace PortalSocial {

// What a link on the command line, or one a second launcher process hands to the
// running one, asks for. Only the shape is checked here; whether the pack, the
// person or the instance exists is up to whoever acts on it.
//
//   portal://pack/<id>          a shared pack: an invite id (the part after modrinth.com/share/),
//                               or the id of a pack that is already in the library
//   portal://friend/<username>  a Modrinth user, to be offered as a friend request
//   portal://instance/<id>      one of the library's instances
//   modrinth://modpack/<slug>   the Modrinth App's links: a modpack to install,
//   modrinth://mod/<slug>       a project to add to an instance,
//   modrinth://version/<id>     or one version of a project
//   https://modrinth.com/share/<id>  a pasted invite link
struct Link {
    enum class Kind { None, Pack, Friend, Instance, Modpack, Mod, Version };

    Kind kind = Kind::None;
    // The pack or invite id, the username, the instance id or the project slug.
    QString id;
    // Came from a modrinth.com/share web address instead of a portal:// link.
    bool fromWeb = false;

    bool valid() const { return kind != Kind::None; }
    // Links Portal gives meaning to itself, as opposed to the Modrinth App's.
    bool isPortal() const { return kind == Kind::Pack || kind == Kind::Friend || kind == Kind::Instance; }
};

Link parseLink(const QString& text);
Link parseLink(const QUrl& url);

// "portal://pack/<id>", for putting on the clipboard next to the web link.
QString packLink(const QString& id);
// The https address that means the same thing for people on the Modrinth App.
QString inviteWebLink(const QString& id);
QString friendLink(const QString& username);
QString instanceLink(const QString& instanceId);

// "pack", "friend", "instance", "modpack", "mod", "version", or nothing for no link.
QString kindName(Link::Kind kind);

// Whether a Modrinth username is worth sending to the service at all.
bool validUsername(const QString& name);

}  // namespace PortalSocial
