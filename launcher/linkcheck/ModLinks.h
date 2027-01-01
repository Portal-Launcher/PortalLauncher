// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>
#include <vector>

#include "ClassFile.h"

// Whether the mods of a pack fit each other. Every mod says which versions of others it can live with, and is often wrong:
// what it really needs is written in its code, call by call. This reads the calls and looks for the ones that lead nowhere.
// No game is started and nothing is asked of the network.
namespace LinkCheck {

struct Ask {
    Mark owner = 0;
    Mark member = 0;
    quint32 words = 0;  // where its names are in JarLinks::words
};

struct JarLinks {
    QString file;
    QHash<Mark, Shape> classes;  // with those of the jars inside it
    std::vector<Ask> asks;       // only what is not in the jar itself
    QByteArray words;            // for each ask: class, name and the class that asks, each ended by a zero
    bool whole = false;          // false when part of it could not be read
};
using Jar = std::shared_ptr<const JarLinks>;

Jar readJar(const QString& path);
// Side by side, on threads that step back for everything else. Those left when `stop` is set are missing from the answer.
QList<Jar> readJars(const QStringList& paths, const std::atomic_bool* stop = nullptr);

struct Gap {
    QString from;  // the mod that asks
    QString to;    // the mod that no longer has it
    struct Missing {
        QString owner;  // "com.simibubi.create.content.contraptions.Contraption"
        QString name;
        QString asker;
        QString key() const { return owner + QLatin1Char('.') + name; }
    };
    QList<Missing> missing;
};

// Everything that leads nowhere in this set, by file name. Only what is certain from the files: a class that is there,
// with everything it is made from, and without the thing asked for. What a loader or the game has is not looked at.
QList<Gap> gapsIn(const QList<Jar>& jars);

// Those of `after` that `before` did not have: what a change of mods would break. Files that only changed their name
// through an update are the same mod, so `renamed` says what was called what before.
QList<Gap> newGaps(const QList<Gap>& before, const QList<Gap>& after, const QHash<QString, QString>& renamed = {});

// The gaps the game itself has run into, by what its log says.
QList<Gap> seenIn(const QList<Gap>& gaps, const QString& log);

}  // namespace LinkCheck
