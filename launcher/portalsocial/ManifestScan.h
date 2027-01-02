// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include <atomic>

#include "SocialJson.h"

namespace PortalSocial {

// One file in an instance's mods, resource packs, shader packs or data packs folder.
struct ScannedFile {
    // Relative to the game folder, with forward slashes.
    QString rel;
    QString fileName;
    // mod, resourcepack, shader or datapack
    QString type;
    qint64 size = 0;
    // Empty for a file that is switched off, which is not read.
    QString sha1;
    // Ends in .disabled: switched off in the instance, so it is left out of a share.
    bool disabled = false;
};

// What sharing an instance would look at, read from disk. The same folders and rules as the push
// itself, so what the review says is what the push does.
struct ScanResult {
    QList<ScannedFile> files;
    int configFiles = 0;
    qint64 configBytes = 0;
    // Servers in the instance's server list; they travel with the pack so friends land on the same ones.
    int servers = 0;
    // True when `abort` was set before the scan ended.
    bool aborted = false;
};

// Reads the folders and hashes every file that is on. Safe on a worker thread.
ScanResult scanGameRoot(const QString& gameRoot, const std::atomic_bool* abort = nullptr);

// One line of the review, in the shape the page lists.
struct ManifestRow {
    QString itemId;
    QString name;
    QString version;
    // mod, resourcepack or files
    QString kind;
    // modrinth: friends download it from Modrinth. upload: the file is sent. disabled: left out.
    QString source;
    QString fileName;
    // What the upload costs: nothing for a mod friends fetch from Modrinth.
    double size = 0;
    // The file as it is on disk, whatever it costs.
    double fileSize = 0;
    bool optional = false;
    // The owner keeps it to themselves: on here, and not part of the pack.
    bool leftOut = false;
    QString reason;
    // The pieces that decide what an optional mod is called in the pack.
    QString projectId;
    QString versionId;
    QString sha1;
    QString rel;
};

// What Modrinth recognised among the hashes, and what it says those versions are.
struct Classification {
    QHash<QString, QString> versionBySha1;
    QHash<QString, VersionFacts> facts;
    QHash<QString, QString> titles;
};

QList<ManifestRow> buildManifestRows(const ScanResult& scan, const Classification& known);

// The sha1 of every file in `scan` that is on, each once, for asking Modrinth about.
QStringList hashesOf(const ScanResult& scan);
// The version ids Modrinth recognised, for asking what they are.
QStringList versionIdsIn(const QHash<QString, QString>& versionBySha1);
QStringList projectIdsIn(const QHash<QString, VersionFacts>& facts);

// The key the share stores for an optional row: the Modrinth project, or the file's own name.
QString optionalKeyOf(const ManifestRow& row);

// Marks the mods that stay with the owner.
void markLeftOut(QList<ManifestRow>& rows, const QStringList& keys);

}  // namespace PortalSocial
