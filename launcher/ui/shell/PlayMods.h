// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "minecraft/runtime/LoaderNeeds.h"
#include "minecraft/runtime/ModCheck.h"
#include "playflow/PlayRun.h"

#include <QList>
#include <QString>

class Task;

namespace Portal {

class InstanceItem;
class Library;

// The mods, looked at between pressing Play and the start: what would stop the game before it opens, said in a
// sentence, with the one press that puts it right. Reads the jars on another thread, gives up after a few seconds
// rather than hold the start, and says nothing about mods that have started like this before.
PlayFlow::PlayRun::Mods lookAtMods(Library* library, InstanceItem* item);

// The same judgement for the instance page, which shows it before anybody presses Play. Only from the jars: what puts one
// right is looked for when it is asked for.
struct ModTrouble {
    QString key;
    QString title;
    QString detail;
    QString fixLabel;
    ::Runtime::ModStop stop;
};
struct ModTroubles {
    // Of the set this was read from. The same mark means the same answer.
    QString mark;
    QList<ModTrouble> list;
};
// Reads files: on a worker. `known` is what it said last time and is given back when nothing has changed since.
ModTroubles modTroubles(const QString& instanceId, const QString& modsFolder, const QString& gameFolder, const ::Runtime::LoaderFacts& facts, const ModTroubles& known);
// Puts one of them right. Not started yet; deletes itself when it is over. Null when there is no such instance.
Task* mendMod(Library* library, InstanceItem* item, const QString& key);
// The same for all of them, one after the other and with one progress.
Task* mendAll(Library* library, InstanceItem* item);

// The game and loader of an instance, also of one whose parts have not been loaded since Portal started.
::Runtime::LoaderFacts gameFactsOf(const InstanceItem* item);

}  // namespace Portal
