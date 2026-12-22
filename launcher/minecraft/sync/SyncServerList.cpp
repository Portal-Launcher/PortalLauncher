// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/SyncServerList.h"

#include <QObject>
#include <QSet>

#include <utility>

#include "PrivateServers.h"
#include "minecraft/ServersDat.h"

namespace Sync {

namespace {

// ServersDat compares addresses the same way when it merges, so the count agrees with what a merge adds.
QString addressKey(const ServersDat::Entry& entry)
{
    return entry.address.trimmed().toLower();
}

}  // namespace

std::optional<QByteArray> ServersDatMerger::toShare(const QByteArray& file)
{
    return toShare(file, PrivateServers::Store::get());
}

std::optional<QByteArray> ServersDatMerger::toShare(const QByteArray& file, const PrivateServers::Store& kept)
{
    // Which of them are private is not known, so the shared copy is left alone: an empty one would be handed on.
    if (!kept.trouble().isEmpty())
        return std::nullopt;
    if (kept.isEmpty())
        return file;
    return ServersDat::without(file, [&kept](const ServersDat::Entry& entry) { return kept.hides(entry.address); });
}

int ServersDatMerger::missingCount(const QString& from, const QString& into)
{
    using State = ServersDat::File::State;
    ServersDat::File theirs(from);
    if (theirs.read() != State::Read)
        return -1;
    // The shared copy can be older than the choice to keep one of them private.
    theirs.servers = PrivateServers::without(theirs.servers);
    ServersDat::File ours(into);
    if (const State state = ours.read(); state != State::Read && state != State::Missing)
        return -2;
    QSet<QString> have;
    for (const ServersDat::Entry& entry : std::as_const(ours.servers))
        have.insert(addressKey(entry));
    int missing = 0;
    for (const ServersDat::Entry& entry : std::as_const(theirs.servers)) {
        const QString key = addressKey(entry);
        if (key.isEmpty() || have.contains(key))
            continue;
        have.insert(key);
        ++missing;
    }
    return missing;
}

bool ServersDatMerger::readable(const QString& path)
{
    return ServersDat::File(path).read() == ServersDat::File::State::Read;
}

bool ServersDatMerger::merge(const QString& from, const QString& into, QString* error)
{
    ServersDat::File theirs(from);
    if (theirs.read() == ServersDat::File::State::Read && ServersDat::mergeAppend(into, PrivateServers::without(theirs.servers)) >= 0)
        return true;
    if (error)
        *error = QObject::tr("The server list of this instance could not be read or written, so it was left as it is.");
    return false;
}

}  // namespace Sync
