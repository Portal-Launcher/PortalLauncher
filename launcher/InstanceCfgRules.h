// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <optional>

// What of an instance.cfg travels in a zip, said in one place for both directions.
//
// An instance.cfg can make the launcher run a command, load a library, start another Java, fetch a pack or
// send the game to a server, and it holds things of the PC and the person it was written on. So only the
// keys that describe the game travel: an export writes those and no others, and an import keeps those and
// no others. A key nobody listed here does not travel, whatever it is.
namespace InstanceCfgRules {

// The setting an imported instance keeps its note in: a JSON array of strings, each one a name from told(),
// in that order. Missing when nothing a person would want to hear about was taken out. Names only, never
// what they were set to.
inline const QString ImportRemoved = QStringLiteral("ImportRemoved");

// The keys that travel.
const QStringList& carried();
// The keys a person hears about when an import took them out, because they may have been set on purpose:
// commands, environment variables, a Java path and arguments, libraries and folders outside the instance,
// a profiler, where pack updates come from and whether they install by themselves, joining on launch,
// an account of the instance's own.
const QStringList& told();

// The instance.cfg a zip carries, made from the bytes of the one on disk. Nothing when those cannot be
// read or the result cannot be written: an export then has to stop, not fall back on the whole file.
std::optional<QByteArray> forExport(const QByteArray& instanceCfg);

struct Cleared {
    // False when the file could not be read or written again. Nothing of it may be used then.
    bool ok = false;
    // The names of told() that held something, as they were written into ImportRemoved.
    QStringList removed;
};
// Rewrites an unpacked instance.cfg so that it holds the keys that travel and nothing else.
Cleared clearImported(const QString& cfgPath);

// What ImportRemoved holds, as a list. Anything that is not a name from told() is left out.
QStringList removedNames(const QString& stored);
// The same in English words for one line of text: "a pre-launch command, environment variables".
QString inWords(const QStringList& names);

}  // namespace InstanceCfgRules
