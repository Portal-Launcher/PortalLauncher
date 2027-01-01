// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

#include "DiscoverParse.h"
#include "minecraft/runtime/ModCheck.h"

// The build of a mod that starts beside the mods that are there.
//
// The sites say which Minecraft and which loader a build is for. Whether it also gets along with the Sodium or the Fabric
// Loader somebody has is only in the jar. So before an install goes in, the jars it would bring are asked, out of their
// index and a few kilobytes, and where the newest one would stop the game an older one that does not is taken. What the
// player has is never changed for it, and where nothing fits or nothing can be told the newest stays.
namespace Discovery {

struct JarBuild {
    QString id;
    QString number;
    QString url;
    qint64 size = 0;
    QString hash;
};

struct JarPart {
    QString title;
    // The one that was picked, and after it the older ones that fit as far as the site knows.
    QList<JarBuild> builds;
    // What it takes the place of in the mods folder.
    QString replaces;
    // Only there because another one needs it: that one's version is the one that was asked for.
    bool dependency = false;
};

struct JarChoice {
    int at = 0;
    // Why it is not the newest, or what it will not start beside when no build fits, as a sentence. Empty otherwise.
    QString note;
    // The note is about a game that will not start.
    bool stops = false;
    // With that: the mod, the loader or the game it does not get along with, and which one of it would do, where that is known.
    QString other;
    QString wanted;
};

// Nothing when the jar cannot be had. Called for several at once.
using JarLook = std::function<std::optional<Runtime::JarSays>(const JarBuild& build)>;

// One choice for each part, in their order. Takes as long as the looks take: for a worker thread.
QList<JarChoice> fittingBuilds(const QList<JarPart>& parts, const QList<Runtime::ModFile>& have, const Runtime::LoaderFacts& facts, const QStringList& rewritten, const JarLook& look);

// A build as a site lists it.
JarBuild jarBuildOf(const ParsedVersion& version);

// Looks at a jar on a site without fetching all of a big one. Answers are remembered while Portal runs.
std::optional<Runtime::JarSays> lookAtJar(const JarBuild& build, const std::function<bool()>& stopped = {});

}  // namespace Discovery
