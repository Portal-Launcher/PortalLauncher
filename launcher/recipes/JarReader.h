// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDataStream>
#include <QHash>
#include <QList>
#include <QString>

#include <atomic>

#include "RecipeBook.h"

// What one mod, data pack or the game itself has to say about recipes. This is what is kept on the disk for each of them.
namespace Recipes {

enum class State : quint8 { There, Nothing, Unreadable };

struct Found {
    QByteArray id;
    State state = State::There;
    Recipe recipe;
};

struct Tagged {
    QByteArray tag;  // "#c:ingots/iron", "~#c:milk"
    bool replace = false;
    QList<QByteArray> values;
};

struct JarRead {
    QHash<QByteArray, QString> mods;  // id to name
    QList<Found> recipes;
    QList<Tagged> tags;
    QHash<QByteArray, QString> names;  // "item.create.shaft", already in the language of the game where there is one
    QList<QByteArray> items;           // those with a picture of their own
    QList<Part> parts;
};

JarRead readSource(const QString& path, bool newLayout, const QString& language, const std::atomic_bool* stop);
// The names in a language file, those of items, blocks and fluids only.
void readNames(QByteArrayView json, QHash<QByteArray, QString>* to);

QDataStream& operator<<(QDataStream& out, const JarRead& jar);
QDataStream& operator>>(QDataStream& in, JarRead& jar);

}  // namespace Recipes
