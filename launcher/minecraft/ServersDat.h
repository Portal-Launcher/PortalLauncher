// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - servers.dat
 *
 *  Minecraft's server list. Everything that reads or changes one goes through here: what the game wrote and Portal does
 *  not know stays in it, and a list that could not be read is never written over.
 */
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <functional>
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
    // In the file but not in the game's menu: the last address typed into Direct Connection (since 1.19).
    bool hidden = false;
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

    // Both read the very same thing, so there is nothing new to show.
    bool sameAs(const File& other) const { return m_state == other.m_state && m_path == other.m_path && m_bytes == other.m_bytes; }

    QList<Entry> servers;

    // Puts `servers` in the file. A damaged file is kept aside first; one that was not read is left alone. What the game
    // wrote since it was read stays: `servers` is then what both came to, and `joined` says so.
    // Empty when it worked, else why not.
    QString write(bool* joined = nullptr);

   private:
    void joinWith(const File& theirs);

    QString m_path;
    // What the file said when it was last read or written, and which servers those were.
    QByteArray m_bytes;
    QList<Entry> m_before;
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

/** The bytes of a servers.dat without the entries `drop` says yes to; everything else in it (icons, order, what
 *  mods keep there) stays. Nothing when it is no server list that can be read. The same bytes when nothing goes. */
std::optional<QByteArray> without(const QByteArray& serversDat, const std::function<bool(const Entry&)>& drop, int* dropped = nullptr);

}  // namespace ServersDat
