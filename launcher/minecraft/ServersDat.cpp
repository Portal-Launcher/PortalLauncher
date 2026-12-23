// SPDX-License-Identifier: GPL-3.0-only
#include "ServersDat.h"

#include <QCoreApplication>
#include <QDebug>
#include <QSet>

#include <algorithm>
#include <sstream>

#include <io/stream_reader.h>
#include <io/stream_writer.h>
#include <tag_compound.h>
#include <tag_list.h>
#include <tag_primitive.h>
#include <tag_string.h>

#include "NbtText.h"

namespace ServersDat {

namespace {

const std::string& stringIn(const nbt::tag_compound& tag, const char* key)
{
    static const std::string none;
    return tag.has_key(key, nbt::tag_type::String) ? tag.at(key).as<nbt::tag_string>().get() : none;
}

Entry entryOf(const nbt::tag_compound& tag)
{
    Entry entry;
    entry.name = NbtText::read(stringIn(tag, "name"));
    entry.address = NbtText::read(stringIn(tag, "ip"));
    entry.icon = stringIn(tag, "icon");
    if (tag.has_key("acceptTextures", nbt::tag_type::Byte))
        entry.acceptTextures = tag.at("acceptTextures").as<nbt::tag_byte>().get() != 0;
    entry.hidden = tag.has_key("hidden", nbt::tag_type::Byte) && tag.at("hidden").as<nbt::tag_byte>().get() != 0;
    entry.written = std::make_shared<nbt::tag_compound>(tag);
    return entry;
}

nbt::tag_compound tagOf(const Entry& entry)
{
    nbt::tag_compound tag = entry.written ? *entry.written : nbt::tag_compound();
    tag.put("name", NbtText::write(entry.name.trimmed()));
    tag.put("ip", NbtText::write(entry.address.trimmed()));
    if (entry.icon.empty())
        tag.erase("icon");
    else
        tag.put("icon", entry.icon);
    if (entry.acceptTextures)
        tag.put("acceptTextures", nbt::tag_byte(static_cast<int8_t>(*entry.acceptTextures ? 1 : 0)));
    else
        tag.erase("acceptTextures");
    if (entry.hidden)
        tag.put("hidden", nbt::tag_byte(1));
    else
        tag.erase("hidden");
    return tag;
}

// Throws when it is not a server list.
std::shared_ptr<nbt::tag_compound> parse(const QByteArray& bytes)
{
    std::istringstream in(std::string(bytes.constData(), static_cast<size_t>(bytes.size())));
    return nbt::io::read_compound(in).second;
}

QByteArray packed(const nbt::tag_compound& root)
{
    std::ostringstream out;
    nbt::io::write_tag("", root, out);
    const std::string bytes = out.str();
    return QByteArray(bytes.data(), static_cast<qsizetype>(bytes.size()));
}

}  // namespace

File::File(const QString& path)
    : m_path(path), m_file(path, QCoreApplication::translate("ServersDat", "The game's server list could not be read, so a new one was started."))
{}

File::State File::read(int tries)
{
    servers.clear();
    m_before.clear();
    m_bytes.clear();
    m_written.reset();
    KeptFile::State found = KeptFile::State::NotRead;
    const auto bytes = KeptFile::bytesOf(m_path, &found, tries);
    if (!bytes) {
        m_state = found == KeptFile::State::Missing ? State::Missing : State::Unreadable;
        return m_state;
    }
    m_state = State::Damaged;
    m_bytes = *bytes;
    try {
        const auto root = parse(*bytes);
        if (!root)
            return m_state;
        QList<Entry> entries;
        if (root->has_key("servers", nbt::tag_type::List)) {
            const auto& list = root->at("servers").as<nbt::tag_list>();
            for (const auto& value : list) {
                if (value.get_type() == nbt::tag_type::Compound)
                    entries.append(entryOf(value.as<nbt::tag_compound>()));
            }
        }
        servers = entries;
        m_before = entries;
        m_written = std::make_shared<nbt::tag_compound>(*root);
        m_state = State::Read;
    } catch (const std::exception& error) {
        qWarning() << m_path << "is not a server list:" << error.what();
    }
    return m_state;
}

// Three lists: the one both started from, ours and theirs. What only one of them changed goes in, and where both changed the
// same server ours does.
void File::joinWith(const File& theirs)
{
    const auto isIt = [](const Entry& one) {
        return [&one](const Entry& other) { return other.address == one.address && other.name == one.name; };
    };
    QList<Entry> both;
    for (const Entry& entry : std::as_const(servers)) {
        const auto before = std::ranges::find_if(m_before, isIt(entry));
        if (before == m_before.end() || !(tagOf(entry) == tagOf(*before))) {
            both.append(entry);
        } else if (const auto now = std::ranges::find_if(theirs.servers, isIt(entry)); now != theirs.servers.end()) {
            both.append(*now);
        }
    }
    for (const Entry& entry : theirs.servers) {
        if (std::ranges::none_of(m_before, isIt(entry)) && std::ranges::none_of(servers, isIt(entry)))
            both.append(entry);
    }
    servers = both;
    m_written = theirs.m_written;
}

QString File::write(bool* joined)
{
    if (m_state == State::NotRead || m_state == State::Unreadable)
        return QCoreApplication::translate("ServersDat", "The server list is open in another program.");
    if (m_state == State::Read || m_state == State::Missing) {
        File now(m_path);
        if (now.read() == State::Read && now.m_bytes != m_bytes) {
            joinWith(now);
            if (joined)
                *joined = true;
        }
    }
    try {
        nbt::tag_compound root = m_written ? *m_written : nbt::tag_compound();
        nbt::tag_list list;
        for (const Entry& entry : std::as_const(servers))
            list.push_back(tagOf(entry));
        root.put("servers", nbt::value(std::move(list)));
        const QByteArray data = packed(root);

        // Read again: it is the only way to say that it may be written.
        const bool there = m_file.read().has_value();
        if (there && m_state == State::Damaged)
            m_file.damaged();
        if (m_file.state() == KeptFile::State::Unreadable)
            return QCoreApplication::translate("ServersDat", "The server list is open in another program.");
        const QString why = m_file.write(data);
        if (why.isEmpty()) {
            m_state = State::Read;
            m_bytes = data;
            m_before = servers;
            m_written = std::make_shared<nbt::tag_compound>(root);
        }
        return why;
    } catch (const std::exception& error) {
        return QString::fromUtf8(error.what());
    }
}

QList<Entry> read(const QString& serversDatPath)
{
    File file(serversDatPath);
    file.read();
    QList<Entry> out = file.servers;
    out.removeIf([](const Entry& entry) { return entry.address.trimmed().isEmpty(); });
    return out;
}

int mergeAppend(const QString& serversDatPath, const QList<Entry>& entries)
{
    if (entries.isEmpty())
        return 0;
    File file(serversDatPath);
    const File::State state = file.read();
    if (state != File::State::Read && state != File::State::Missing)
        return -1;

    QSet<QString> present;
    for (const Entry& entry : std::as_const(file.servers)) {
        // One the menu does not show is not there for the player.
        if (!entry.hidden)
            present.insert(entry.address.trimmed().toLower());
    }
    int added = 0;
    for (const Entry& entry : entries) {
        const QString key = entry.address.trimmed().toLower();
        if (key.isEmpty() || present.contains(key))
            continue;
        present.insert(key);
        // Only the name and the address: whether to take its textures is for each player to say.
        file.servers.append({ entry.name.trimmed().isEmpty() ? QStringLiteral("Minecraft Server") : entry.name, entry.address });
        added++;
    }
    if (added == 0)
        return 0;
    return file.write().isEmpty() ? added : -1;
}

std::optional<QByteArray> without(const QByteArray& serversDat, const std::function<bool(const Entry&)>& drop, int* dropped)
{
    if (dropped)
        *dropped = 0;
    try {
        const auto root = parse(serversDat);
        if (!root)
            return std::nullopt;
        if (!root->has_key("servers", nbt::tag_type::List))
            return serversDat;
        auto& list = root->at("servers").as<nbt::tag_list>();
        nbt::tag_list kept(list.el_type());
        int gone = 0;
        for (auto& value : list) {
            if (value.get_type() == nbt::tag_type::Compound && drop(entryOf(value.as<nbt::tag_compound>())))
                gone++;
            else
                kept.push_back(std::move(value));
        }
        if (gone == 0)
            return serversDat;
        root->put("servers", nbt::value(std::move(kept)));
        if (dropped)
            *dropped = gone;
        return packed(*root);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

}  // namespace ServersDat
