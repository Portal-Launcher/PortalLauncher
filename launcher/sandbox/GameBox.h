// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>

#include "BoxPlan.h"
#include "BoxStart.h"

class MinecraftInstance;

// One instance's sandbox, for one start. Windows only: everywhere else supported() says no and nothing of it is offered.
namespace Sandbox {

bool supported();

enum class Trouble {
    None,
    // The drive keeps no rights, as USB sticks and cameras do: every box could read all of it.
    Drive,
    // A file or folder whose rights this user may not change.
    Folder,
    // Something the game has no business with could be opened from inside after all.
    Open,
    // Something the game needs cannot be opened from inside.
    Shut,
    // Portal's agent is not there or does not fit this Java, and the game would not get far without it.
    Agent,
    System,
    Stopped,
};

struct Outcome {
    Trouble trouble = Trouble::None;
    QString where;
    QString detail;
    qint64 files = 0;
    qint64 changed = 0;
    // Links out of the game folder that came after the first start, and lead somewhere the game may not go.
    QStringList links;

    bool ok() const { return trouble == Trouble::None; }
    // For the player.
    QString words() const;
};

class GameBox {
   public:
    struct Wish {
        QString java;
        QStringList arguments;
        QStringList classPath;
        // Where Minecraft's files are for every instance.
        QString libraries;
        QString assets;
        // The game's own folder.
        QString game;
        // Folders of this instance beside the game's that it only reads.
        QStringList reads;
        // Single files beside the game folder that it writes.
        QStringList writes;
        // What the player gave it.
        QStringList allowed;
        // Files of this PC that must stay shut, tried before each start.
        QStringList secrets;
    };

    GameBox(const QString& data, const QString& instance) : m_data(data), m_instance(instance) {}

    // Names the box and has Windows make it. Takes a moment.
    Outcome open();
    // Opens what the game needs. The first time it goes through every file, which takes seconds for a big pack; off the main thread.
    Outcome give(const Wish& wish, const std::atomic_bool& stop);

    QString name() const { return m_name; }
    // Outlives the start: what mods keep in the player's folder is here.
    QString home() const { return m_folder.isEmpty() ? QString() : m_folder + QStringLiteral("/Home"); }
    QString temp() const { return m_folder.isEmpty() ? QString() : m_folder + QStringLiteral("/Temp"); }
    QString talk() const { return m_folder.isEmpty() ? QString() : m_folder + QStringLiteral("/Portal"); }
    Ticket ticket(bool helpers) const { return { m_name, helpers }; }
    // Forge makes a few of its files itself at the first start, and puts them among the libraries. In the sandbox it gets a folder
    // of its own with all of them in it, linked and not copied.
    QString ownLibraries() const;

    // ---- without a start

    struct Standing {
        QString instance;
        bool on = false;
        bool running = false;
    };
    // Takes back what boxes have that are not wanted any more: instances that are gone or play without one. `all` is for the
    // uninstaller. How many boxes went.
    static int tidy(const QString& data, const QList<Standing>& instances, bool all, const std::atomic_bool& stop);
    static bool hasBoxes(const QString& data);

   private:
    Outcome linkLibraries(const QString& from, const std::atomic_bool& stop);

    QString m_data;
    QString m_instance;
    QString m_name;
    QString m_folder;
};

}  // namespace Sandbox
