// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>

#include <optional>
#include <utility>
#include <vector>

#include "worldspace/Nbt.h"

// Minecraft's data as a tree that can be changed and written again. What nobody touched comes out byte for byte as it
// went in. Looking for something in a whole world is for WorldSpace::Nbt, which builds nothing.
namespace ModKeep {

using Type = WorldSpace::Nbt::Type;

struct Tag {
    Type type = Type::End;
    // A number or an array as it is stored, the text of a string.
    QByteArray raw;
    std::vector<std::pair<QByteArray, Tag>> fields;  // of a compound, in order
    Type of = Type::End;                             // what a list is of
    std::vector<Tag> items;

    static Tag compound();
    static Tag list(Type of);
    static Tag text(const QByteArray& value);
    static Tag integer(qint32 value);
    static Tag byte(qint8 value);

    Tag* find(QByteArrayView name);
    const Tag* find(QByteArrayView name) const;
    // The one there, or a new empty one.
    Tag& at(const QByteArray& name, Type type);
    void set(const QByteArray& name, Tag value);
    void remove(QByteArrayView name);

    bool isText() const { return type == Type::String; }
    bool isNumber() const { return type >= Type::Byte && type <= Type::Long; }
    qint64 number() const;
    qint64 numberAt(QByteArrayView name, qint64 otherwise = 0) const;
    QByteArray textAt(QByteArrayView name) const;
    bool operator==(const Tag&) const = default;
};

// `name` is that of the outermost compound, mostly empty.
std::optional<Tag> readTree(QByteArrayView bytes, QByteArray* name = nullptr);
QByteArray writeTree(const Tag& root, const QByteArray& name = {});

}  // namespace ModKeep
