// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QMutex>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

#include "care/GameLedger.h"

// The part of housekeeping that touches the disk. Every call says which folder it stays in, follows no link out of it,
// and removes one file at a time, so it can stop, or lose power, between any two.
namespace Care {

// Between housekeeping and everything else: once close() has returned, nothing more is removed.
class Gate {
   public:
    void close();
    bool closed() const;
    // The same, for work that asks between two files and wants no lock for it.
    const std::atomic_bool& flag() const { return m_flag; }
    // Runs it unless the gate is closed. False when it is.
    bool through(const std::function<void()>& what);

   private:
    mutable QMutex m_lock;
    bool m_closed = false;
    std::atomic_bool m_flag{ false };
};

struct Freed {
    int files = 0;
    qint64 bytes = 0;
    void operator+=(const Freed& other)
    {
        files += other.files;
        bytes += other.bytes;
    }
};

// What an instance is made of, as one short text: its list of components, its own changes to them and the descriptions
// they come from. Empty when it cannot be read.
QString stampOf(const QString& instanceRoot, const QString& metaFolder);

// Files nobody has written for `days` days, and then the oldest until the folder is no bigger than `most` (0: no limit).
// Files and folders right in it whose names start with one of `keep` stay however old they are.
Freed trim(const QString& folder, int days, qint64 most, Gate& gate, const QStringList& keep = {});

enum class Outcome {
    Removed,
    NotThere,
    NotOurs,  // it is not what Portal fetched: changed, a link, or somewhere else
    Stuck,    // something has it open
    Stopped,
};

// A game or a library, when it still is byte for byte what Portal fetched.
Outcome removeFile(const QString& dataRoot, const GameLedger::Thing& thing, Gate& gate, Freed& freed);
// The sounds and languages only this list names, and then the list.
Outcome removeAssets(const QString& dataRoot, const GameLedger::Thing& thing, Gate& gate, Freed& freed);

// Notes in a Java folder that Portal put it there and what was in it, for later.
void markJava(const QString& folder);
// The marked ones under `javaRoot` that nobody changed since. `below` is what comes before their name in their path.
QList<GameLedger::Thing> markedJava(const QString& javaRoot, const QString& below);
Outcome removeJava(const QString& dataRoot, const GameLedger::Thing& thing, Gate& gate, Freed& freed);
// What a removal that was cut short left behind.
void clearGoneJava(const QString& javaRoot);

}  // namespace Care
