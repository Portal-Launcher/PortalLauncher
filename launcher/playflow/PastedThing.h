// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QUrl>

// What somebody pasted, dropped or opened the launcher with, read once so the palette, the
// window-wide drop, Ctrl V and the create dialog all agree on what it is and what to do first.
namespace PlayFlow {

struct Pasted {
    enum class Kind {
        None,
        Invite,      // a shared pack invite: modrinth.com/share/<id>, portal://pack/<id>
        Friend,      // portal://friend/<username>
        Instance,    // portal://instance/<id>
        Modpack,     // modrinth://modpack/<slug>, modrinth.com/modpack/<slug>
        Project,     // modrinth://mod/<slug>, modrinth.com/mod|plugin|shader|resourcepack|datapack/<slug>
        Version,     // modrinth://version/<id>, modrinth.com/<type>/<slug>/version/<id>
        ShareCode,   // a CurseForge "Share Profile" code
        PackFile,    // a .zip or .mrpack on this PC
        PackUrl,     // an address to download a pack from
        CurseForge,  // a curseforge.com project page; Discover searches for it by name
        GitHub,      // github.com/<owner>/<name>, one of its releases, or a pack in one
        CurseForgeId,  // the CurseForge site's Install button: curseforge://install?addonId=<n>&fileId=<n>
    };

    Kind kind = Kind::None;
    // The invite id, username, instance id, slug, version id, code, file path, address or "owner/name".
    QString id;
    // A version link from the website also names its project.
    QString project;
    // The CurseForge file an Install link names, or the pack in a GitHub release.
    QString file;
    // The release a GitHub link names.
    QString tag;
    // "mod", "modpack", "resourcepack" and so on, when the link says.
    QString type;
    // A bare token that is a share code could just as well be an invite id; this is that reading.
    QString inviteToo;

    bool valid() const { return kind != Kind::None; }
    // "invite", "friend", "instance", "modpack", "project", "version", "shareCode", "packFile", "packUrl", "curseforge", "curseforgeId",
    // "github" or "".
    QString kindName() const;
    // Words for a CurseForge slug, for a search.
    QString searchWords() const;
};

// Reads one thing. A path is only taken as a pack file when it ends in .zip or .mrpack; whether
// it exists is up to the caller.
Pasted readPasted(const QString& text);
Pasted readUrl(const QUrl& url);

// The CurseForge app's share codes: 8 to 64 letters, digits, - and _, and nothing else.
bool looksLikeShareCode(const QString& text);

// The address a share code downloads from.
QString shareCodeDownload(const QString& code);

}  // namespace PlayFlow
