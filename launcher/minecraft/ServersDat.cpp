// SPDX-License-Identifier: GPL-3.0-only
#include "ServersDat.h"

#include <QFile>
#include <QSet>

#include <sstream>

#include <io/stream_reader.h>
#include <io/stream_writer.h>
#include <tag_compound.h>
#include <tag_list.h>
#include <tag_string.h>

#include "FileSystem.h"

namespace ServersDat {

namespace {

std::unique_ptr<nbt::tag_compound> parse(const QByteArray& input)
{
    try {
        std::istringstream in(std::string(input.constData(), input.size()));
        auto pair = nbt::io::read_compound(in);
        if (pair.first != "" || pair.second == nullptr)
            return nullptr;
        return std::move(pair.second);
    } catch (...) {
        return nullptr;
    }
}

std::unique_ptr<nbt::tag_compound> parseFile(const QString& path)
{
    const auto read = FS::read(path);
    return read ? parse(*read) : nullptr;
}

Entry entryOf(nbt::tag_compound& server)
{
    Entry entry;
    if (server.has_key("ip", nbt::tag_type::String))
        entry.address = QString::fromUtf8(std::string(server["ip"]).c_str());
    if (server.has_key("name", nbt::tag_type::String))
        entry.name = QString::fromUtf8(std::string(server["name"]).c_str());
    return entry;
}

bool writeFile(const QString& path, nbt::tag_compound& root)
{
    try {
        if (!FS::ensureFilePathExists(path))
            return false;
        std::ostringstream out;
        nbt::io::write_tag("", root, out);
        QByteArray bytes(out.str().data(), static_cast<int>(out.str().size()));
        return FS::write(path, bytes).has_value();
    } catch (...) {
        return false;
    }
}

}  // namespace

QList<Entry> read(const QString& serversDatPath)
{
    QList<Entry> out;
    if (!QFile::exists(serversDatPath))
        return out;
    auto root = parseFile(serversDatPath);
    if (!root || !root->has_key("servers", nbt::tag_type::List))
        return out;
    try {
        auto& list = (*root)["servers"].as<nbt::tag_list>();
        for (auto& value : list) {
            if (value.get_type() != nbt::tag_type::Compound)
                continue;
            const Entry entry = entryOf(value.as<nbt::tag_compound>());
            if (!entry.address.trimmed().isEmpty())
                out.append(entry);
        }
    } catch (...) {
        return {};
    }
    return out;
}

int mergeAppend(const QString& serversDatPath, const QList<Entry>& entries)
{
    if (entries.isEmpty())
        return 0;

    std::unique_ptr<nbt::tag_compound> root;
    if (QFile::exists(serversDatPath)) {
        root = parseFile(serversDatPath);
        if (!root)
            return -1;  // never clobber a file we cannot parse
    } else {
        root = std::make_unique<nbt::tag_compound>();
    }

    try {
        if (!root->has_key("servers", nbt::tag_type::List))
            root->insert("servers", nbt::value(nbt::tag_list()));
        auto& list = root->at("servers").as<nbt::tag_list>();

        QSet<QString> present;
        for (auto& value : list) {
            if (value.get_type() != nbt::tag_type::Compound)
                continue;
            auto& server = value.as<nbt::tag_compound>();
            if (server.has_key("ip", nbt::tag_type::String))
                present.insert(QString::fromUtf8(std::string(server["ip"]).c_str()).trimmed().toLower());
        }

        int added = 0;
        for (const auto& entry : entries) {
            const QString key = entry.address.trimmed().toLower();
            if (key.isEmpty() || present.contains(key))
                continue;
            present.insert(key);
            nbt::tag_compound server;
            server.insert("name", entry.name.trimmed().isEmpty() ? std::string("Minecraft Server")
                                                                 : entry.name.trimmed().toUtf8().toStdString());
            server.insert("ip", entry.address.trimmed().toUtf8().toStdString());
            list.push_back(std::move(server));
            added++;
        }
        if (added == 0)
            return 0;
        return writeFile(serversDatPath, *root) ? added : -1;
    } catch (...) {
        return -1;
    }
}

std::optional<QByteArray> without(const QByteArray& serversDat, const std::function<bool(const Entry&)>& drop, int* dropped)
{
    if (dropped)
        *dropped = 0;
    auto root = parse(serversDat);
    if (!root)
        return std::nullopt;
    if (!root->has_key("servers", nbt::tag_type::List))
        return serversDat;
    try {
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
        (*root)["servers"] = nbt::value(std::move(kept));
        std::ostringstream out;
        nbt::io::write_tag("", *root, out);
        const std::string bytes = out.str();
        if (dropped)
            *dropped = gone;
        return QByteArray(bytes.data(), static_cast<qsizetype>(bytes.size()));
    } catch (...) {
        return std::nullopt;
    }
}

}  // namespace ServersDat
