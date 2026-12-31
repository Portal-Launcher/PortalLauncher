// SPDX-License-Identifier: GPL-3.0-only
#include "VisitServers.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QSaveFile>
#include <QStringList>

#include <algorithm>
#include <utility>

#include "PrivateServers.h"
#include "ServersDat.h"

namespace {
constexpr int kVersion = 1;
}

VisitServers& VisitServers::get()
{
    static VisitServers instance(QStringLiteral("visit-servers.json"), PrivateServers::Store::get());
    return instance;
}

void VisitServers::read() const
{
    if (std::exchange(m_read, true))
        return;
    QFile file(m_file);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject all = QJsonDocument::fromJson(file.readAll()).object();
    m_newer = all.value(QStringLiteral("version")).toInt() > kVersion;
    if (m_newer)
        return;
    for (const auto& value : all.value(QStringLiteral("places")).toArray()) {
        const QJsonObject one = value.toObject();
        const Place place{ one.value(QStringLiteral("list")).toString(), one.value(QStringLiteral("address")).toString() };
        if (!place.list.isEmpty() && !place.address.isEmpty())
            m_places.append(place);
    }
}

bool VisitServers::write() const
{
    QJsonArray places;
    for (const Place& one : std::as_const(m_places))
        places.append(QJsonObject{ { QStringLiteral("list"), one.list }, { QStringLiteral("address"), one.address } });
    if (places.isEmpty())
        return !QFile::exists(m_file) || QFile::remove(m_file);
    QSaveFile file(m_file);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(QJsonObject{ { QStringLiteral("version"), kVersion }, { QStringLiteral("places"), places } }).toJson());
    return file.commit();
}

bool VisitServers::takeOut(const Place& place) const
{
    using State = ServersDat::File::State;
    ServersDat::File list(place.list);
    const State state = list.read(1);
    if (state == State::Missing)
        return true;
    // One that cannot be read now is looked at again later. A damaged one is not Portal's to repair.
    if (state != State::Read)
        return state == State::Damaged;
    const QString wanted = PrivateServers::key(place.address);
    // The last address somebody typed in themselves is not this entry, even when it is the same.
    const auto ours = [&wanted](const ServersDat::Entry& entry) { return !entry.hidden && PrivateServers::key(entry.address) == wanted; };
    if (list.servers.removeIf(ours) == 0)
        return true;
    return list.write().isEmpty();
}

bool VisitServers::put(const QString& serversDat, const QString& name, const QString& address)
{
    if (serversDat.isEmpty() || address.isEmpty())
        return false;
    take(serversDat);
    {
        const QMutexLocker lock(&m_lock);
        read();
        // One from before is still in there: two would be one too many.
        if (m_newer || std::any_of(m_places.cbegin(), m_places.cend(), [&](const Place& one) { return one.list == serversDat; }))
            return false;
        m_places.append({ serversDat, address });
        if (!write()) {
            m_places.removeLast();
            return false;
        }
    }
    bool done = false;
    // Kept private before anything can read it out of the list.
    if (m_hidden.set(address, true)) {
        using State = ServersDat::File::State;
        ServersDat::File list(serversDat);
        const State state = list.read(1);
        if (state == State::Read || state == State::Missing) {
            ServersDat::Entry entry;
            entry.name = name;
            entry.address = address;
            list.servers.prepend(entry);
            done = list.write().isEmpty();
        }
    }
    if (!done)
        take(serversDat);
    return done;
}

void VisitServers::take(const QString& serversDat)
{
    QStringList gone;
    {
        const QMutexLocker lock(&m_lock);
        read();
        const qsizetype before = m_places.size();
        m_places.removeIf([&](const Place& one) {
            if (one.list != serversDat || !takeOut(one))
                return false;
            gone.append(one.address);
            return true;
        });
        if (m_places.size() != before)
            write();
        gone.removeIf([this](const QString& address) { return std::any_of(m_places.cbegin(), m_places.cend(), [&](const Place& one) { return one.address == address; }); });
    }
    // Without the lock: whoever hears of it may ask here.
    for (const QString& address : std::as_const(gone))
        m_hidden.set(address, false);
}

void VisitServers::takeAll(const QString& except)
{
    QStringList lists;
    {
        const QMutexLocker lock(&m_lock);
        read();
        for (const Place& one : std::as_const(m_places)) {
            if (one.list != except && !lists.contains(one.list))
                lists.append(one.list);
        }
    }
    for (const QString& list : std::as_const(lists))
        take(list);
}

bool VisitServers::is(const QString& address) const
{
    const QMutexLocker lock(&m_lock);
    read();
    if (m_places.isEmpty())
        return false;
    const QString wanted = PrivateServers::key(address);
    return std::any_of(m_places.cbegin(), m_places.cend(), [&](const Place& one) { return PrivateServers::key(one.address) == wanted; });
}
