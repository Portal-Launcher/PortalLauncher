// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  What a mod's jar says about the loader and the game it runs on. Modrinth
 *  only lists loader names and game versions, so a build can look right and
 *  still stop at the loader's error screen because the instance's loader is
 *  a few releases too old. The jar itself says which one it needs.
 *
 *  Only a clear "no" counts. A range or a version that cannot be read is
 *  treated as fitting, because guessing wrong would hide a mod that works.
 */
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

#include "minecraft/runtime/RuntimeTypes.h"

namespace Runtime {

/** The needs a jar declares, kept per metadata file because one jar can serve several loaders. */
struct LoaderNeeds {
    struct Need {
        /** "fabricloader", "quilt_loader", "forge", "neoforge" or "minecraft" */
        QString id;
        /** Any one of these ranges is enough. */
        QStringList anyOf;

        bool operator==(const Need& other) const = default;
    };

    QMap<QString, QList<Need>> byFile;

    /** The metadata files worth reading out of a jar. */
    static QStringList fileNames();
    /** Reads one of them. Something unreadable adds nothing. */
    void add(const QString& fileName, const QByteArray& contents);

    QByteArray toJson() const;
    static std::optional<LoaderNeeds> fromJson(const QByteArray& json);
};

/** What the instance has. */
struct LoaderFacts {
    Loader loader = Loader::Vanilla;
    QString loaderVersion;
    /** On Quilt: the Fabric Loader version it stands in for, from its own jar. Empty when unknown. */
    QString standsInForFabric;
    QString minecraftVersion;
};

struct UnmetNeed {
    /** "Fabric Loader", "NeoForge", "Minecraft" ... */
    QString what;
    /** "0.16.10 or newer", or the range as the jar has it when it is not that simple */
    QString wanted;
    QString have;
    /** The same as `wanted`, as the jar has it. */
    QStringList ranges;
};

/** The first thing the jar asks for that the instance clearly does not have. */
std::optional<UnmetNeed> unmetNeed(const LoaderNeeds& needs, const LoaderFacts& facts);

/** Fabric's ranges: ">=0.16.10", ">=1.21- <1.21.2-", "~1.20.1", "1.20.x", "*". */
bool fabricRangeAllows(const QString& range, const QString& version);
/** Maven's ranges, which Forge and NeoForge use: "[21.1.218,)", "[1.21,1.21.1]", "(,2.0)". */
bool mavenRangeAllows(const QString& range, const QString& version);

/** Whether a plain version is inside the range beyond doubt. The two above say yes when they cannot tell; this one says no. */
bool clearlyInside(bool maven, const QString& range, const QString& version);

/** The lower end of a range that has nothing else: "0.16.10" for ">=0.16.10" and "[0.16.10,)". Empty for any other. */
QString leastOf(const QStringList& ranges);
/** The newer of two versions of plain numbers. */
QString newerOf(const QString& one, const QString& other);
/** "0.16.10 or newer" for a range that only has a lower end, else the ranges as they are. */
QString rangeInWords(const QStringList& ranges);
/** A dependency's ranges, any one of which is enough. Empty for a shape that is not read, and so not judged. */
QStringList rangesOf(const QJsonValue& value);
/** Fabric reads its file leniently, and some have raw line breaks inside text. */
QJsonObject lenientObject(QByteArray contents);

/** `length` bytes of a file from `from` on, or nothing when they could not be read. */
using RangeReader = std::function<std::optional<QByteArray>(qint64 from, qint64 length)>;

/** How many parts of a code folder are kept: "com/simibubi/create/content/kinetics" says whose it is, the rest only costs room. */
constexpr int CodeFolderDepth = 5;

/**
 * Takes single files out of a zip by reading its index and then only them, so looking into a jar on
 * a server costs some kilobytes instead of the whole jar. Files that are not in it, and
 * those of more than `most` bytes, are left out.
 * Nothing when a read failed; an empty map when the bytes are not a zip this can read. `whole` turns false when that
 * is so, or when one of the files is in it and could not be taken out: what is missing then may well be there.
 * `codeFolders` gets every folder with a class in it, cut to its first CodeFolderDepth parts: whose code a class is can be told by that.
 */
std::optional<QMap<QString, QByteArray>> readFromZip(const RangeReader& read, qint64 size, const QStringList& names, qint64 most = 1024 * 1024, bool* whole = nullptr,
                                                     QSet<QString>* codeFolders = nullptr);

}  // namespace Runtime
