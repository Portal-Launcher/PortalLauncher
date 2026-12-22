// SPDX-License-Identifier: GPL-3.0-only
#include "ShotBook.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace Shots {

namespace {

constexpr int kFormat = 1;
// A world's folder is made a moment before the game says anything in it, and drives round their times.
constexpr qint64 kSlack = 60'000;

const std::pair<Place::Kind, const char*> kKinds[] = {
    { Place::Kind::World, "world" }, { Place::Kind::Server, "server" }, { Place::Kind::Friend, "friend" }, { Place::Kind::Realms, "realms" }
};

QString wordOf(Place::Kind kind)
{
    for (const auto& [value, word] : kKinds) {
        if (value == kind)
            return QString::fromLatin1(word);
    }
    return {};
}

Place::Kind kindOf(const QString& word)
{
    for (const auto& [value, text] : kKinds) {
        if (word == QLatin1String(text))
            return value;
    }
    return Place::Kind::None;
}

}  // namespace

Book::Book(const QString& instanceRoot) : m_file(QDir(instanceRoot).filePath(QString::fromLatin1(kFile))) {}

bool Book::take(const QByteArray& data)
{
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (!document.isObject())
        return false;
    const QJsonObject root = document.object();
    for (const QJsonValue& value : root.value("favorites").toArray()) {
        if (const QString path = value.toString(); !path.isEmpty() && !m_unstarred.contains(path))
            m_starred.insert(path);
    }
    const QJsonObject places = root.value("places").toObject();
    for (auto it = places.begin(); it != places.end(); ++it) {
        const QJsonObject place = it->toObject();
        const Kept kept{ { kindOf(place.value("kind").toString()), place.value("name").toString() }, place.value("folder").toString() };
        if (kept.place.kind != Place::Kind::None && !m_places.contains(it.key()))
            m_places.insert(it.key(), kept);
    }
    const QJsonObject logs = root.value("logs").toObject();
    for (auto it = logs.begin(); it != logs.end(); ++it) {
        const QJsonObject log = it->toObject();
        if (!m_logs.contains(it.key()))
            m_logs.insert(it.key(), { log.value("size").toInteger(), log.value("modified").toInteger() });
    }
    const QJsonObject former = root.value("formerNames").toObject();
    for (auto it = former.begin(); it != former.end(); ++it) {
        for (const QJsonValue& name : it->toArray()) {
            if (!m_former[it.key()].contains(name.toString()))
                m_former[it.key()].append(name.toString());
        }
    }
    return true;
}

void Book::load()
{
    if (const auto data = m_file.read(); data && !take(*data))
        m_file.damaged();
}

void Book::star(const QStringList& paths, bool on)
{
    for (const QString& path : paths) {
        if (on) {
            m_starred.insert(path);
            m_unstarred.remove(path);
        } else {
            m_starred.remove(path);
            m_unstarred.insert(path);
        }
    }
}

QString Book::folderOf(const QString& name, qint64 taken, const QList<World>& worlds, const QHash<QString, QStringList>& formerNames)
{
    QString found;
    for (const World& world : worlds) {
        if (world.name != name && !formerNames.value(world.folder).contains(name))
            continue;
        if (!found.isEmpty())
            return {};
        // Without knowing when it was made it could be a newer world of the same name.
        if (world.made <= 0 || taken + kSlack < world.made)
            return {};
        found = world.folder;
    }
    return found;
}

void Book::learn(const QHash<QString, Place>& said, const QHash<QString, Stamp>& logs, const QHash<QString, qint64>& pictures, const QList<World>& worlds)
{
    // The log only says the file's name. One that is there twice could be either.
    QHash<QString, QString> byName;
    QSet<QString> twice;
    for (auto it = pictures.begin(); it != pictures.end(); ++it) {
        const QString name = it.key().section(QLatin1Char('/'), -1);
        if (byName.contains(name))
            twice.insert(name);
        byName.insert(name, it.key());
    }
    for (auto it = said.begin(); it != said.end(); ++it) {
        const QString path = byName.value(it.key());
        if (path.isEmpty() || twice.contains(it.key()) || it->kind == Place::Kind::None)
            continue;
        // What is known already stays: the worlds have been renamed and deleted since.
        if (const auto known = m_places.constFind(path); known != m_places.cend() && (known->place.kind != Place::Kind::World || !known->folder.isEmpty()))
            continue;
        Kept kept{ *it, {} };
        if (it->kind == Place::Kind::World)
            kept.folder = folderOf(it->name, pictures.value(path), worlds, m_former);
        m_places.insert(path, kept);
    }
    for (auto it = logs.begin(); it != logs.end(); ++it)
        m_logs.insert(it.key(), it.value());
}

void Book::renamed(const QString& folder, const QString& formerName)
{
    if (!formerName.isEmpty() && !m_former[folder].contains(formerName))
        m_former[folder].append(formerName);
}

void Book::forget(const QStringList& paths)
{
    star(paths, false);
    for (const QString& path : paths)
        m_places.remove(path);
}

QString Book::save()
{
    if (!m_file.ready([this](const QByteArray& data) { return take(data); }))
        return QStringLiteral("busy");
    QStringList starred(m_starred.begin(), m_starred.end());
    starred.sort();
    QJsonObject places;
    for (auto it = m_places.begin(); it != m_places.end(); ++it) {
        QJsonObject place{ { "kind", wordOf(it->place.kind) } };
        if (!it->place.name.isEmpty())
            place.insert("name", it->place.name);
        if (!it->folder.isEmpty())
            place.insert("folder", it->folder);
        places.insert(it.key(), place);
    }
    QJsonObject logs;
    for (auto it = m_logs.begin(); it != m_logs.end(); ++it)
        logs.insert(it.key(), QJsonObject{ { "size", it->size }, { "modified", it->modified } });
    QJsonObject former;
    for (auto it = m_former.begin(); it != m_former.end(); ++it)
        former.insert(it.key(), QJsonArray::fromStringList(it.value()));
    const QJsonObject root{ { "formatVersion", kFormat }, { "favorites", QJsonArray::fromStringList(starred) }, { "places", places }, { "logs", logs }, { "formerNames", former } };
    const QString why = m_file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (why.isEmpty())
        m_unstarred.clear();
    return why;
}

}  // namespace Shots
