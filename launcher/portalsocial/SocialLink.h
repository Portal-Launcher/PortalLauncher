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
//   https://portallauncher.com/join/<id>  the same invite, as Portal hands it out
struct Link {
    enum class Kind { None, Pack, Friend, Instance, Modpack, Mod, Version };

    Kind kind = Kind::None;
    // The pack or invite id, the username, the instance id or the project slug.
    QString id;
    // Came from a web address (portallauncher.com/join or modrinth.com/share) instead of a portal:// link.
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
// The invite as Portal hands it out: portallauncher.com/join/<id>. It opens Portal for a friend who has it, offers the
// download to one who has not, and the Modrinth App still to one who uses that.
QString joinLink(const QString& id);
// Whether a host is Portal's website, where /join/<id> is an invite.
bool isPortalSite(const QString& host);
QString friendLink(const QString& username);
QString instanceLink(const QString& instanceId);

// "pack", "friend", "instance", "modpack", "mod", "version", or nothing for no link.
QString kindName(Link::Kind kind);

// Whether a Modrinth username is worth sending to the service at all.
bool validUsername(const QString& name);

}  // namespace PortalSocial
