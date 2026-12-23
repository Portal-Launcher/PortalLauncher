// SPDX-License-Identifier: GPL-3.0-only
#include "ShotBook.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <utility>

#include "PrivateServers.h"

namespace Shots {

namespace {

constexpr int kFormat = 1;
// A world's folder is made a moment before the game says anything in it, and drives round their times.
constexpr qint64 kSlack = 60'000;
// Between the world's own note of when it was saved and the log's: a big one takes a while.
constexpr qint64 kSameSave = 3 * 60'000;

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

// A world's name as a game on Java 17 or older could write it into its log: in the letters of the PC's own encoding, with a
// question mark for every other one.
QString inThisPcsLetters(const QString& name)
{
    QString out;
    for (qsizetype i = 0; i < name.size();) {
        const qsizetype size = i + 1 < name.size() && name.at(i).isHighSurrogate() && name.at(i + 1).isLowSurrogate() ? 2 : 1;
        const QString letter = name.mid(i, size);
        out += QString::fromLocal8Bit(letter.toLocal8Bit()) == letter ? letter : QStringLiteral("?");
        i += size;
    }
    return out;
}

// What the game calls a new world until somebody gives it a name, in the languages most people play in.
bool everyWorldsName(const QString& name)
{
    static const QRegularExpression number(QStringLiteral("\\s*\\(?\\d*\\)?$"));
    static const QSet<QString> names{ QStringLiteral("new world"),      QStringLiteral("neue welt"),   QStringLiteral("nouveau monde"), QStringLiteral("nuevo mundo"),
                                      QStringLiteral("mundo nuevo"),    QStringLiteral("novo mundo"),  QStringLiteral("mundo novo"),    QStringLiteral("nuovo mondo"),
                                      QStringLiteral("nieuwe wereld"),  QStringLiteral("nowy świat"),  QStringLiteral("новый мир"),     QStringLiteral("новий світ"),
                                      QStringLiteral("新的世界"),       QStringLiteral("新世界"),      QStringLiteral("新規ワールド"),  QStringLiteral("新しい世界"),
                                      QStringLiteral("새로운 세계"),    QStringLiteral("새 세계"),     QStringLiteral("yeni dünya"),    QStringLiteral("ny värld"),
                                      QStringLiteral("ny verden"),      QStringLiteral("nový svět"),   QStringLiteral("uusi maailma"),  QStringLiteral("új világ") };
    QString plain = name.toLower().trimmed();
    plain.remove(number);
    return names.contains(plain);
}

}  // namespace

bool Book::keptPrivate(const QString& address)
{
    const PrivateServers::Store& store = PrivateServers::Store::get();
    return store.trouble().isEmpty() && store.hidesHost(address);
}

Book::Book(const QString& instanceRoot, Hidden hidden)
    : m_root(instanceRoot), m_file(QDir(instanceRoot).filePath(QString::fromLatin1(kFile))), m_hidden(std::move(hidden))
{}

bool Book::take(const QByteArray& data)
{
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (!document.isObject())
        return false;
    const QJsonObject root = document.object();
    if (root.value("formatVersion").toInt(kFormat) > kFormat)
        m_later = true;
    for (const QJsonValue& value : root.value("favorites").toArray()) {
        if (const QString path = value.toString(); !path.isEmpty() && !m_unstarred.contains(path))
            m_starred.insert(path);
    }
    const QJsonObject places = root.value("places").toObject();
    for (auto it = places.begin(); it != places.end(); ++it) {
        const QJsonObject place = it->toObject();
        const Kept kept{ { kindOf(place.value("kind").toString()), place.value("name").toString() }, place.value("folder").toString(), place.value("seed").toString() };
        if (kept.place.kind != Place::Kind::None && !m_places.contains(it.key()))
            m_places.insert(it.key(), kept);
    }
    // Up to 2.3.0 every log was read as UTF-8, and a name in another encoding came out broken. The logs that are still there
    // say it right, so they are read again, once.
    if (!root.value("anyEncoding").toBool() &&
        std::any_of(m_places.cbegin(), m_places.cend(), [](const Kept& kept) { return kept.place.name.contains(QChar(QChar::ReplacementCharacter)); }))
        readAgain();
    const QJsonObject logs = root.value("logs").toObject();
    for (auto it = logs.begin(); it != logs.end(); ++it) {
        const QJsonObject log = it->toObject();
        if (!m_again && !m_logs.contains(it.key()))
            m_logs.insert(it.key(), { log.value("size").toInteger(), log.value("modified").toInteger() });
    }
    const QJsonObject former = root.value("formerNames").toObject();
    for (auto it = former.begin(); it != former.end(); ++it) {
        // Names from before the file could be read come first, as they do in it.
        QList<Former> names;
        for (const QJsonValue& value : it->toArray())
            names.append({ value.toObject().value("name").toString(), value.toObject().value("until").toInteger() });
        for (const Former& known : m_former.value(it.key())) {
            if (std::none_of(names.cbegin(), names.cend(), [&known](const Former& one) { return one.name == known.name && one.until == known.until; }))
                names.append(known);
        }
        m_former.insert(it.key(), names);
    }
    const QJsonObject chosen = root.value("worldPictures").toObject();
    for (auto it = chosen.begin(); it != chosen.end(); ++it) {
        if (!m_chosen.contains(it.key()))
            m_chosen.insert(it.key(), { it->toObject().value("seed").toString(), it->toObject().value("picture").toString() });
    }
    const QJsonObject met = root.value("worlds").toObject();
    for (auto it = met.begin(); it != met.end(); ++it) {
        for (const QJsonValue& seed : it->toArray())
            m_met[it.key()].insert(seed.toString());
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

std::optional<Book::World> Book::worldOf(const QString& name, qint64 taken, const QList<World>& worlds, const QHash<QString, QList<Former>>& formerNames, qint64 left, const QSet<QString>& gone)
{
    std::optional<World> found;
    bool blurred = false;
    for (const World& world : worlds) {
        // What it was called when the picture was taken: the first of its names that had not ended by then.
        QString then = world.name;
        const QList<Former> before = formerNames.value(world.folder);
        for (const Former& one : before) {
            if (taken <= one.until) {
                then = one.name;
                break;
            }
        }
        const bool same = then == name;
        if (!same && (!name.contains(QLatin1Char('?')) || inThisPcsLetters(then) != name))
            continue;
        if (found)
            return std::nullopt;
        found = world;
        // Question marks for letters fit many names, also that of a world which is gone.
        blurred = !same;
    }
    // Without knowing which world it is and when it was made and played, it could be another one of the same name.
    if (!found || found->seed.isEmpty() || found->made <= 0 || taken + kSlack < found->made || taken > found->lastPlayed + kSlack)
        return std::nullopt;
    if ((blurred || everyWorldsName(name) || gone.contains(name)) && (left <= 0 || qAbs(left - found->lastPlayed) > kSameSave))
        return std::nullopt;
    return found;
}

bool Book::met(const QList<World>& worlds)
{
    bool fresh = false;
    for (const World& world : worlds) {
        if (world.seed.isEmpty() || everyWorldsName(world.name) || m_met.value(world.name).contains(world.seed))
            continue;
        m_met[world.name].insert(world.seed);
        fresh = true;
    }
    return fresh;
}

void Book::learn(const QHash<QString, Place>& said, const QHash<QString, Stamp>& logs, const QHash<QString, qint64>& pictures, const QList<World>& worlds)
{
    met(worlds);
    QSet<QString> seeds;
    for (const World& world : worlds)
        seeds.insert(world.seed);
    QSet<QString> gone;
    for (auto it = m_met.cbegin(); it != m_met.cend(); ++it) {
        if (!seeds.contains(it.value()))
            gone.insert(it.key());
    }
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
        // What is known already stays: the worlds have been renamed and deleted since. A server without its address was
        // kept private; it gets it back when it is not any more.
        if (const auto known = m_places.constFind(path); known != m_places.cend()) {
            const bool hidden = known->place.kind == Place::Kind::Server && known->place.name.isEmpty();
            if (hidden ? it->kind != Place::Kind::Server || m_hidden(it->name) : known->place.kind != Place::Kind::World || !known->folder.isEmpty())
                continue;
        }
        Kept kept{ *it, {}, {} };
        if (it->kind == Place::Kind::World) {
            const qint64 taken = pictures.value(path);
            if (const auto world = worldOf(it->name, taken, worlds, m_former, it->stayed < 0 ? 0 : taken + it->stayed, gone)) {
                kept.folder = world->folder;
                kept.seed = world->seed;
            }
        }
        m_places.insert(path, kept);
    }
    for (auto it = logs.begin(); it != logs.end(); ++it)
        m_logs.insert(it.key(), it.value());
}

void Book::renamed(const QString& folder, const QString& formerName, qint64 when)
{
    if (!formerName.isEmpty())
        m_former[folder].append({ formerName, when });
}

void Book::pictured(const QString& folder, const QString& seed, const QString& path)
{
    m_chosen.insert(folder, { seed, path });
}

QString Book::pictureOf(const QString& folder, const QString& seed) const
{
    // Another world has that folder by now.
    const Chosen chosen = m_chosen.value(folder);
    return chosen.seed == seed ? chosen.path : QString();
}

bool Book::hideServers()
{
    bool any = false;
    for (Kept& kept : m_places) {
        if (kept.place.kind != Place::Kind::Server || kept.place.name.isEmpty() || !m_hidden(kept.place.name))
            continue;
        kept.place.name.clear();
        any = true;
    }
    return any;
}

void Book::readAgain()
{
    m_logs.clear();
    m_again = true;
}

void Book::forget(const QStringList& paths)
{
    star(paths, false);
    for (const QString& path : paths)
        m_places.remove(path);
}

QString Book::save()
{
    // The instance has been deleted. Its folder would come back with nothing but this in it, and be in the way of Undo.
    if (!QFileInfo(m_root).isDir())
        return {};
    if (!m_file.ready([this](const QByteArray& data) { return take(data); }))
        return QStringLiteral("busy");
    if (m_later)
        return {};
    // The file may have been read only now, with an address in it that is to be gone.
    hideServers();
    QStringList starred(m_starred.begin(), m_starred.end());
    starred.sort();
    QJsonObject places;
    for (auto it = m_places.begin(); it != m_places.end(); ++it) {
        QJsonObject place{ { "kind", wordOf(it->place.kind) } };
        if (!it->place.name.isEmpty())
            place.insert("name", it->place.name);
        if (!it->folder.isEmpty())
            place.insert("folder", it->folder);
        if (!it->seed.isEmpty())
            place.insert("seed", it->seed);
        places.insert(it.key(), place);
    }
    QJsonObject logs;
    for (auto it = m_logs.begin(); it != m_logs.end(); ++it)
        logs.insert(it.key(), QJsonObject{ { "size", it->size }, { "modified", it->modified } });
    QJsonObject former;
    for (auto it = m_former.begin(); it != m_former.end(); ++it) {
        QJsonArray names;
        for (const Former& one : it.value())
            names.append(QJsonObject{ { "name", one.name }, { "until", one.until } });
        former.insert(it.key(), names);
    }
    QJsonObject chosen;
    for (auto it = m_chosen.cbegin(); it != m_chosen.cend(); ++it) {
        if (!it->path.isEmpty())
            chosen.insert(it.key(), QJsonObject{ { "seed", it->seed }, { "picture", it->path } });
    }
    QJsonObject met;
    for (auto it = m_met.cbegin(); it != m_met.cend(); ++it) {
        QStringList seeds(it->cbegin(), it->cend());
        seeds.sort();
        met.insert(it.key(), QJsonArray::fromStringList(seeds));
    }
    const QJsonObject root{ { "formatVersion", kFormat }, { "anyEncoding", true }, { "favorites", QJsonArray::fromStringList(starred) }, { "places", places }, { "logs", logs }, { "formerNames", former }, { "worlds", met }, { "worldPictures", chosen } };
    const QString why = m_file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (why.isEmpty())
        m_unstarred.clear();
    return why;
}

}  // namespace Shots
