// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

struct BlockedMod;

namespace Discovery {

// The questions a modpack install can stop to ask. The tasks that build an
// instance ask them in windows of their own; while Discover runs one of those
// tasks it answers here instead, so nothing opens outside the page.
class Prompts {
   public:
    virtual ~Prompts() = default;

    // An instance made from the same pack is already there: change that one (true) or make another.
    virtual bool updateExisting(const QString& versionText) = 0;
    // An updated pack carries a new name for an instance that kept the pack's old one.
    virtual bool takeNewName(const QString& oldName, const QString& newName) = 0;
    // Files the pack marks as optional. Returns false to stop the install; `chosen` is what to switch on.
    virtual bool chooseOptional(const QStringList& files, QStringList* chosen) = 0;
    // Files that have to be downloaded by hand. Fills in `matched` and `localPath`
    // for the ones that were found; returns false to stop the install.
    virtual bool blockedFiles(QList<BlockedMod>& files, const QString& hashType) = 0;
    // Something that only needs an OK to go on (an update without the old version's file list).
    virtual bool carryOn(const QString& title, const QString& text) = 0;
    // Files the pack brings that neither Modrinth nor CurseForge checked (Prism's "untrusted"
    // files). True to put them in; false stops the install. Always asked, never answered for the person.
    virtual bool trustFiles(const QStringList& files) = 0;
    // The same for a pack from GitHub, which can also download from websites no pack is meant to. Each of `places` is one
    // of those, in words.
    virtual bool trustPlaces(const QStringList& places, const QStringList& files) { return trustFiles(places + files); }

    // Null unless a Discover install is running right now.
    static Prompts* active();
    static void setActive(Prompts* prompts);
};

}  // namespace Discovery
