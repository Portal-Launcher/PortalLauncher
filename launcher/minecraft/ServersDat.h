// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - servers.dat
 *
 *  Minecraft's server list. Everything that reads or changes one goes through here: what the game wrote and Portal does
 *  not know stays in it, and a list that could not be read is never written over.
 */
#pragma once

#include <QList>
#include <QString>
#include <memory>
#include <optional>
#include <string>

#include "KeptFile.h"

namespace nbt {
class tag_compound;
}

namespace ServersDat {

struct Entry {
    QString name;
    QString address;
    // base64, as the game writes it.
    std::string icon = {};
    // Nothing: the game asks.
    std::optional<bool> acceptTextures = {};
    // The whole of what the game wrote about this server.
    std::shared_ptr<const nbt::tag_compound> written = {};
};

class File {
   public:
    enum class State {
        NotRead,
        Missing,
        Read,
        Damaged,     // there, but it is not a server list
        Unreadable,  // there, but another program has it
    };

    File() = default;
    explicit File(const QString& path);

    // `tries` as in KeptFile::bytesOf: 1 does not wait for whoever has it.
    State read(int tries = 5);
    State state() const { return m_state; }

    QList<Entry> servers;

    // Puts `servers` in the file. A damaged file is kept aside first; one that was not read is left alone.
    // Empty when it worked, else why not.
    QString write();

   private:
    QString m_path;
    KeptFile m_file;
    State m_state = State::NotRead;
    // The rest of the file.
    std::shared_ptr<const nbt::tag_compound> m_written;
};

/** The server list of a servers.dat file; empty on missing or unreadable. */
QList<Entry> read(const QString& serversDatPath);

/** Append entries whose address is not in the file yet (case-insensitive);
 *  creates the file when missing, never reorders or removes anything the
 *  user already has. Returns how many entries were added, or -1 when the
 *  file could not be read or written. */
int mergeAppend(const QString& serversDatPath, const QList<Entry>& entries);

}  // namespace ServersDat
