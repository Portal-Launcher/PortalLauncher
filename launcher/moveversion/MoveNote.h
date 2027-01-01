// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace MoveVersion {

// What the instance remembers of a move, in a file beside its settings: where it came from, and which mods are off because
// there was nothing for them yet.
struct Note {
    struct Side {
        QString minecraft;
        QString loader;  // as the player reads it, empty without one
        QString loaderVersion;
    };
    struct Waiting {
        QString file;  // without .disabled
        QString title;
        QString key;
        QString why;   // as in Item::why
        QString text;  // what there is to say about it
        QString page;
    };

    Side from;
    Side to;
    qint64 at = 0;
    // The instance it is a copy of, as it was called then. Empty when the instance itself was changed.
    QString copyOf;
    // And then: the change that can be taken back, and the settings that go back with it.
    QString change;
    QJsonObject settings;
    QList<Waiting> waiting;
    // What was found for some of them since. Going back takes it out again, and it is no part of the change that is undone.
    struct Brought {
        QString file;
        QString index;  // the note about it, in mods/.index
        QString was;    // what that note said before, empty for a new one
    };
    QList<Brought> brought;
    // Worlds that stayed behind.
    QStringList left;
    // The player has seen it. What waits is still there to be looked for.
    bool seen = false;

    bool valid() const { return !to.minecraft.isEmpty(); }

    static QString fileIn(const QString& instanceRoot);
    static Note read(const QString& instanceRoot);
    bool write(const QString& instanceRoot) const;
    // The notes of a mods folder: name -> text. Taken before something is brought, for `noteBrought` after it.
    static QHash<QString, QString> indexOf(const QString& mods);
    void noteBrought(const QString& mods, const QHash<QString, QString>& before);
    // False when a file could not be removed.
    bool takeOut(const QString& mods) const;
    static void remove(const QString& instanceRoot);
};

}  // namespace MoveVersion
