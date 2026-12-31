// SPDX-License-Identifier: GPL-3.0-only
#include "PlayerLog.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTimeZone>
#include <QUrl>

#include <algorithm>

#include "KeptFile.h"

namespace PortalSocial {

namespace {

bool validName(const QString& name)
{
    // Old accounts can have one and two letter names; nothing has ever been longer than 16.
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_]{1,16}$"));
    return valid.match(name).hasMatch();
}

bool validKey(const QString& key)
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{40}$"));
    return hex.match(key).hasMatch();
}

// Only Mojang's own texture host; the session server has never pointed anywhere else.
QString textureUrl(const QJsonObject& texture)
{
    QUrl url(texture.value(QStringLiteral("url")).toString());
    if (!url.isValid() || url.host().compare(QLatin1String("textures.minecraft.net"), Qt::CaseInsensitive) != 0)
        return {};
    url.setScheme(QStringLiteral("https"));
    return url.toString();
}

qint64 number(const QJsonObject& o, const char* key)
{
    return static_cast<qint64>(o.value(QLatin1String(key)).toDouble());
}

void sortByLast(QList<SkinSeen>& list)
{
    std::stable_sort(list.begin(), list.end(), [](const SkinSeen& a, const SkinSeen& b) { return a.last > b.last; });
}

void sortByLast(QList<CapeSeen>& list)
{
    std::stable_sort(list.begin(), list.end(), [](const CapeSeen& a, const CapeSeen& b) { return a.last > b.last; });
}

}  // namespace

QString plainUuid(const QString& uuid)
{
    QString plain = uuid.trimmed().toLower();
    plain.remove(QLatin1Char('-'));
    plain.remove(QLatin1Char('{'));
    plain.remove(QLatin1Char('}'));
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{32}$"));
    return hex.match(plain).hasMatch() ? plain : QString();
}

QString dashedUuid(const QString& uuid)
{
    const QString p = plainUuid(uuid);
    if (p.isEmpty())
        return {};
    return p.left(8) + QLatin1Char('-') + p.mid(8, 4) + QLatin1Char('-') + p.mid(12, 4) + QLatin1Char('-') + p.mid(16, 4) + QLatin1Char('-') + p.mid(20);
}

bool defaultSkinIsSlim(const QString& uuid)
{
    const QString p = plainUuid(uuid);
    if (p.isEmpty())
        return false;
    // Java's UUID.hashCode: the two halves xored, then the two halves of that.
    const quint64 most = p.left(16).toULongLong(nullptr, 16);
    const quint64 least = p.right(16).toULongLong(nullptr, 16);
    const quint64 both = most ^ least;
    const quint32 hash = static_cast<quint32>(both >> 32) ^ static_cast<quint32>(both);
    return (hash & 1u) != 0;
}

QString defaultSkinUrl(bool slim)
{
    // The textures of the MHF_Steve and MHF_Alex accounts, the same pictures the game ships.
    return slim ? QStringLiteral("https://textures.minecraft.net/texture/83cee5ca6afcdb171285aa00e8049c297b2dbeba0efb8ff970a5677a1b644032")
                : QStringLiteral("https://textures.minecraft.net/texture/1a4af718455d4aab528e7a61f86fa25e6a369d1768dcb13f7df319a713eb810b");
}

MojangProfile parseMojangProfile(const QByteArray& json)
{
    MojangProfile out;
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return out;
    const QJsonObject root = doc.object();
    out.id = plainUuid(root.value(QStringLiteral("id")).toString());
    out.name = root.value(QStringLiteral("name")).toString();
    if (out.id.isEmpty() || !validName(out.name))
        return out;

    for (const QJsonValue& value : root.value(QStringLiteral("properties")).toArray()) {
        const QJsonObject property = value.toObject();
        if (property.value(QStringLiteral("name")).toString() != QLatin1String("textures"))
            continue;
        const auto decoded = QByteArray::fromBase64Encoding(property.value(QStringLiteral("value")).toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded)
            return out;
        out.value = property.value(QStringLiteral("value")).toString();
        out.signature = property.value(QStringLiteral("signature")).toString();
        const QJsonObject textures = QJsonDocument::fromJson(*decoded).object().value(QStringLiteral("textures")).toObject();
        const QJsonObject skin = textures.value(QStringLiteral("SKIN")).toObject();
        out.skinUrl = textureUrl(skin);
        out.slim = !out.skinUrl.isEmpty() &&
                   skin.value(QStringLiteral("metadata")).toObject().value(QStringLiteral("model")).toString() == QLatin1String("slim");
        out.capeUrl = textureUrl(textures.value(QStringLiteral("CAPE")).toObject());
        break;
    }
    // No textures at all is a player in the default skin with nothing on their back.
    if (out.skinUrl.isEmpty())
        out.slim = defaultSkinIsSlim(out.id);
    out.ok = true;
    return out;
}

QList<CachedName> parseUsercache(const QByteArray& json)
{
    QList<CachedName> out;
    for (const QJsonValue& value : QJsonDocument::fromJson(json).array()) {
        const QJsonObject line = value.toObject();
        CachedName name;
        name.uuid = plainUuid(line.value(QStringLiteral("uuid")).toString());
        name.name = line.value(QStringLiteral("name")).toString();
        if (name.uuid.isEmpty() || !validName(name.name))
            continue;
        // "2026-01-10 12:00:00 +0000": the game keeps a line a month from when it last used the name.
        const QString expires = line.value(QStringLiteral("expiresOn")).toString().trimmed();
        QDateTime when = QDateTime::fromString(expires.left(19), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        if (when.isValid()) {
            when.setTimeZone(QTimeZone::UTC);
            const QString zone = expires.mid(19).trimmed();
            static const QRegularExpression offset(QStringLiteral("^([+-])(\\d\\d)(\\d\\d)$"));
            const auto match = offset.match(zone);
            if (match.hasMatch()) {
                const int seconds = (match.captured(2).toInt() * 60 + match.captured(3).toInt()) * 60;
                when = when.addSecs(match.captured(1) == QLatin1String("+") ? -seconds : seconds);
            }
            name.seenAt = when.addMonths(-1).toMSecsSinceEpoch();
        }
        out.append(name);
    }
    return out;
}

CapeShape capeShape(const QSize& size)
{
    CapeShape out;
    if (size.width() < 64 || size.width() % 64 != 0)
        return out;
    const int frame = size.width() / 2;
    if (size.height() < frame || size.height() % frame != 0)
        return out;
    out.ok = true;
    out.scale = size.width() / 64;
    out.frames = size.height() / frame;
    return out;
}

// ---------------------------------------------------------------------------

QString PlayerRecord::currentName() const
{
    // What Mojang or the game said last is the name now. A usercache only guesses when, so a name
    // the person linked them by (no date, but made on purpose) counts as newer than its guess.
    const NameSpell* latest = nullptr;
    for (auto it = names.crbegin(); it != names.crend() && !latest; ++it) {
        if (it->dated())
            latest = &*it;
    }
    if (latest && latest->how != QLatin1String("usercache"))
        return latest->name;
    if (!names.isEmpty() && !names.first().dated())
        return names.first().name;
    return latest ? latest->name : QString();
}

qint64 PlayerRecord::since() const
{
    qint64 first = 0;
    const auto take = [&first](qint64 at) {
        if (at > 0 && (first == 0 || at < first))
            first = at;
    };
    for (const NameSpell& n : names)
        take(n.first);
    for (const SkinSeen& s : skins)
        take(s.first);
    for (const CapeSeen& c : capes)
        take(c.first);
    for (const Meeting& m : met)
        take(m.first);
    return first;
}

qint64 PlayerRecord::latest() const
{
    qint64 last = checked;
    for (const NameSpell& n : names)
        last = std::max(last, n.last);
    for (const SkinSeen& s : skins)
        last = std::max(last, s.last);
    for (const Meeting& m : met)
        last = std::max(last, m.last);
    return last;
}

const SkinSeen* PlayerRecord::skin(const QString& key) const
{
    for (const SkinSeen& s : skins) {
        if (s.key == key)
            return &s;
    }
    return nullptr;
}

const CapeSeen* PlayerRecord::capeEntry(const QString& key) const
{
    for (const CapeSeen& c : capes) {
        if (c.key == key)
            return &c;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------

PlayerLog::PlayerLog(const QString& folder) : m_folder(folder) {}

QString PlayerLog::filePath() const
{
    return QDir(m_folder).filePath(QStringLiteral("players.json"));
}

QString PlayerLog::texturePath(const QString& key) const
{
    return QDir(m_folder).filePath(QStringLiteral("textures/") + key + QStringLiteral(".png"));
}

PlayerLog::Loaded PlayerLog::load()
{
    m_players.clear();
    m_setAside.clear();
    m_readOnly = false;
    m_dirty = false;
    m_seeded = false;
    auto state = KeptFile::State::NotRead;
    const auto data = KeptFile::bytesOf(filePath(), &state);
    if (state == KeptFile::State::Missing)
        return Loaded::Fresh;
    if (!data) {
        m_readOnly = true;
        return Loaded::Busy;
    }
    int format = 0;
    const bool parsed = parse(*data, &format);
    if (format > FormatVersion) {
        // A newer Portal knows what it wrote; this one only looks.
        m_readOnly = true;
        if (!parsed)
            m_players.clear();
        return Loaded::Newer;
    }
    if (parsed)
        return Loaded::Read;

    m_players.clear();
    // Moved out of the way before anything is written over it, so what was in it can still be looked at.
    QString target = filePath() + QStringLiteral(".bad");
    for (int attempt = 1; QFile::exists(target); attempt++)
        target = filePath() + QStringLiteral(".%1.bad").arg(attempt);
    if (QFile::rename(filePath(), target))
        m_setAside = target;
    qWarning() << "The players record" << filePath() << "could not be read; starting it again." << m_setAside;
    return Loaded::SetAside;
}

bool PlayerLog::parse(const QByteArray& data, int* format)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    const int version = root.value(QStringLiteral("format")).toInt(0);
    if (format)
        *format = version;
    if (version < 1 || !root.value(QStringLiteral("players")).isObject())
        return false;

    // Without its picture an entry has nothing to show; a test with no folder keeps everything.
    const auto pictured = [this](const QString& key) { return validKey(key) && (m_folder.isEmpty() || QFile::exists(texturePath(key))); };

    QHash<QString, PlayerRecord> players;
    const QJsonObject all = root.value(QStringLiteral("players")).toObject();
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QString uuid = plainUuid(it.key());
        if (uuid.isEmpty() || players.contains(uuid))
            continue;
        const QJsonObject o = it.value().toObject();
        PlayerRecord p;
        p.uuid = uuid;
        p.checked = number(o, "checked");
        p.missing = number(o, "missing");
        p.capeKnown = o.value(QStringLiteral("capeKnown")).toBool();
        p.wornAt = number(o, "wornAt");
        for (const QJsonValue& v : o.value(QStringLiteral("names")).toArray()) {
            const QJsonObject n = v.toObject();
            NameSpell spell{ n.value(QStringLiteral("name")).toString(), number(n, "first"), number(n, "last"), n.value(QStringLiteral("how")).toString() };
            if (!validName(spell.name) || spell.first > spell.last || (spell.first == 0) != (spell.last == 0))
                continue;
            p.names.append(spell);
        }
        // Undated first, then by time; a hand edit or a clock that jumped must not leave them shuffled.
        std::stable_sort(p.names.begin(), p.names.end(), [](const NameSpell& a, const NameSpell& b) { return a.first < b.first; });
        for (const QJsonValue& v : o.value(QStringLiteral("skins")).toArray()) {
            const QJsonObject s = v.toObject();
            SkinSeen skin;
            skin.key = s.value(QStringLiteral("key")).toString();
            if (!pictured(skin.key) || p.skin(skin.key))
                continue;
            skin.texture = s.value(QStringLiteral("texture")).toString();
            skin.slim = s.value(QStringLiteral("slim")).toBool();
            skin.legacy = s.value(QStringLiteral("legacy")).toBool();
            skin.fallback = s.value(QStringLiteral("default")).toBool();
            skin.first = number(s, "first");
            skin.last = number(s, "last");
            skin.spells = std::max(1, s.value(QStringLiteral("spells")).toInt(1));
            skin.cape = s.value(QStringLiteral("cape")).toString();
            skin.how = s.value(QStringLiteral("how")).toString();
            p.skins.append(skin);
        }
        sortByLast(p.skins);
        for (const QJsonValue& v : o.value(QStringLiteral("capes")).toArray()) {
            const QJsonObject c = v.toObject();
            CapeSeen cape;
            cape.key = c.value(QStringLiteral("key")).toString();
            if (!pictured(cape.key) || p.capeEntry(cape.key))
                continue;
            cape.texture = c.value(QStringLiteral("texture")).toString();
            cape.scale = std::max(1, c.value(QStringLiteral("scale")).toInt(1));
            cape.frames = std::max(1, c.value(QStringLiteral("frames")).toInt(1));
            cape.first = number(c, "first");
            cape.last = number(c, "last");
            cape.spells = std::max(1, c.value(QStringLiteral("spells")).toInt(1));
            p.capes.append(cape);
        }
        sortByLast(p.capes);
        for (const QJsonValue& v : o.value(QStringLiteral("met")).toArray()) {
            const QJsonObject m = v.toObject();
            Meeting meeting{ m.value(QStringLiteral("instance")).toString(), number(m, "first"), number(m, "last") };
            if (meeting.last > 0 && meeting.first <= meeting.last)
                p.met.append(meeting);
        }
        std::stable_sort(p.met.begin(), p.met.end(), [](const Meeting& a, const Meeting& b) { return a.last > b.last; });
        const QString wearing = o.value(QStringLiteral("wearing")).toString();
        p.wearing = p.skin(wearing) ? wearing : QString();
        const QString cape = o.value(QStringLiteral("cape")).toString();
        p.cape = p.capeEntry(cape) ? cape : QString();
        players.insert(uuid, p);
    }
    m_players = players;
    m_seeded = root.value(QStringLiteral("seeded")).toBool();
    return true;
}

QByteArray PlayerLog::serialize() const
{
    QJsonObject all;
    for (const PlayerRecord& p : m_players) {
        QJsonArray names;
        for (const NameSpell& n : p.names)
            names.append(QJsonObject{ { "name", n.name }, { "first", double(n.first) }, { "last", double(n.last) }, { "how", n.how } });
        QJsonArray skins;
        for (const SkinSeen& s : p.skins) {
            QJsonObject o{ { "key", s.key }, { "slim", s.slim }, { "first", double(s.first) }, { "last", double(s.last) }, { "spells", s.spells } };
            if (!s.texture.isEmpty())
                o.insert("texture", s.texture);
            if (s.legacy)
                o.insert("legacy", true);
            if (s.fallback)
                o.insert("default", true);
            if (!s.cape.isEmpty())
                o.insert("cape", s.cape);
            if (!s.how.isEmpty())
                o.insert("how", s.how);
            skins.append(o);
        }
        QJsonArray capes;
        for (const CapeSeen& c : p.capes) {
            QJsonObject o{ { "key", c.key }, { "first", double(c.first) }, { "last", double(c.last) }, { "spells", c.spells } };
            if (!c.texture.isEmpty())
                o.insert("texture", c.texture);
            if (c.scale != 1)
                o.insert("scale", c.scale);
            if (c.frames != 1)
                o.insert("frames", c.frames);
            capes.append(o);
        }
        QJsonArray met;
        for (const Meeting& m : p.met)
            met.append(QJsonObject{ { "instance", m.instance }, { "first", double(m.first) }, { "last", double(m.last) } });
        QJsonObject o{ { "names", names }, { "skins", skins }, { "capes", capes }, { "met", met } };
        if (p.checked > 0)
            o.insert("checked", double(p.checked));
        if (p.missing > 0)
            o.insert("missing", double(p.missing));
        if (!p.wearing.isEmpty()) {
            o.insert("wearing", p.wearing);
            o.insert("wornAt", double(p.wornAt));
        }
        if (p.capeKnown) {
            o.insert("capeKnown", true);
            o.insert("cape", p.cape);
        }
        all.insert(p.uuid, o);
    }
    QJsonObject root{ { "format", FormatVersion }, { "players", all } };
    if (m_seeded)
        root.insert("seeded", true);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

bool PlayerLog::save()
{
    if (m_readOnly)
        return false;
    if (!m_dirty)
        return true;
    QDir().mkpath(m_folder);
    if (!KeptFile::save(filePath(), serialize()).isEmpty())
        return false;
    m_dirty = false;
    return true;
}

QList<PlayerLog::Known> PlayerLog::search(const QString& text, int limit) const
{
    const QString wanted = text.trimmed().toLower();
    struct Found {
        Known known;
        int order;
    };
    QList<Found> all;
    for (auto it = m_players.cbegin(); it != m_players.cend(); ++it) {
        const QString name = it->currentName();
        if (it->met.isEmpty() || it->missing > 0 || name.isEmpty())
            continue;
        const Known known{ it.key(), name, QString(), it->met.first().last };
        const qsizetype at = name.toLower().indexOf(wanted);
        if (at >= 0) {
            all.append({ known, at == 0 ? 0 : 1 });
            continue;
        }
        for (auto old = it->names.crbegin(); old != it->names.crend(); ++old) {
            if (!old->name.toLower().contains(wanted))
                continue;
            Known renamed = known;
            renamed.was = old->name;
            all.append({ renamed, 2 });
            break;
        }
    }
    std::sort(all.begin(), all.end(), [](const Found& a, const Found& b) { return a.order != b.order ? a.order < b.order : a.known.met != b.known.met ? a.known.met > b.known.met : a.known.name < b.known.name; });
    QList<Known> out;
    for (const Found& one : std::as_const(all)) {
        if (out.size() >= limit)
            break;
        out.append(one.known);
    }
    return out;
}

const PlayerRecord* PlayerLog::find(const QString& uuid) const
{
    const auto it = m_players.constFind(plainUuid(uuid));
    return it == m_players.constEnd() ? nullptr : &it.value();
}

PlayerRecord& PlayerLog::record(const QString& plain)
{
    auto it = m_players.find(plain);
    if (it == m_players.end()) {
        PlayerRecord fresh;
        fresh.uuid = plain;
        it = m_players.insert(plain, fresh);
        trimPlayers(plain);
        it = m_players.find(plain);
    }
    return it.value();
}

bool PlayerLog::addName(PlayerRecord& player, const QString& name, qint64 at, const QString& how)
{
    if (!validName(name))
        return false;
    QList<NameSpell>& names = player.names;
    if (at <= 0) {
        if (std::any_of(names.begin(), names.end(), [&](const NameSpell& s) { return s.name == name; }))
            return false;
        names.prepend({ name, 0, 0, how });
        return true;
    }
    // A date for a name only known without one makes the undated line say nothing new.
    bool changed = names.removeIf([&](const NameSpell& s) { return !s.dated() && s.name == name; }) > 0;

    qsizetype start = 0;
    while (start < names.size() && !names.at(start).dated())
        start++;
    qsizetype place = names.size();
    for (qsizetype i = start; i < names.size(); i++) {
        if (names.at(i).first > at) {
            place = i;
            break;
        }
    }
    if (place > start) {
        NameSpell& before = names[place - 1];
        if (at <= before.last) {
            // Inside a spell already written down. A guess from a usercache does not overrule what was seen.
            return changed;
        }
        if (before.name == name) {
            const bool worth = at - before.last >= QuietMs;
            before.last = at;
            if (place < names.size() && names.at(place).name == name) {
                before.last = names.at(place).last;
                names.removeAt(place);
                return true;
            }
            return changed || worth;
        }
    }
    if (place < names.size() && names.at(place).name == name) {
        names[place].first = at;
        return true;
    }
    names.insert(place, { name, at, at, how });
    return true;
}

bool PlayerLog::addSkin(PlayerRecord& player, const Look& look, qint64 at, const QString& how)
{
    if (!validKey(look.key) || at <= 0)
        return false;
    bool worth = false;
    auto it = std::find_if(player.skins.begin(), player.skins.end(), [&](const SkinSeen& s) { return s.key == look.key; });
    if (it == player.skins.end()) {
        SkinSeen seen;
        seen.key = look.key;
        seen.texture = look.texture;
        seen.slim = look.slim;
        seen.legacy = look.legacy;
        seen.fallback = look.fallback;
        seen.first = at;
        seen.last = at;
        seen.spells = 1;
        seen.how = how;
        player.skins.prepend(seen);
        worth = true;
    } else {
        SkinSeen& seen = *it;
        if (seen.first == 0 || at < seen.first) {
            seen.first = at;
            worth = true;
        }
        if (at > seen.last) {
            worth = worth || at - seen.last >= QuietMs;
            seen.last = at;
        }
        if (player.wearing != look.key && at >= player.wornAt) {
            seen.spells++;
            worth = true;
        }
        if (seen.texture.isEmpty() && !look.texture.isEmpty()) {
            seen.texture = look.texture;
            worth = true;
        }
        // The arms are what Mojang says now; an older guess from a cache gives way.
        if (how == QLatin1String("mojang") && seen.slim != look.slim) {
            seen.slim = look.slim;
            worth = true;
        }
    }
    if (at >= player.wornAt) {
        worth = worth || player.wearing != look.key;
        player.wearing = look.key;
        player.wornAt = at;
    }
    sortByLast(player.skins);
    return worth;
}

bool PlayerLog::addCape(PlayerRecord& player, const Back& back, qint64 at)
{
    bool worth = !player.capeKnown;
    player.capeKnown = true;
    if (back.key.isEmpty() || !validKey(back.key)) {
        worth = worth || !player.cape.isEmpty();
        player.cape.clear();
        return worth;
    }
    auto it = std::find_if(player.capes.begin(), player.capes.end(), [&](const CapeSeen& c) { return c.key == back.key; });
    if (it == player.capes.end()) {
        CapeSeen seen;
        seen.key = back.key;
        seen.texture = back.texture;
        seen.scale = back.scale;
        seen.frames = back.frames;
        seen.first = at;
        seen.last = at;
        seen.spells = 1;
        player.capes.prepend(seen);
        worth = true;
    } else {
        if (at > it->last) {
            worth = worth || at - it->last >= QuietMs;
            it->last = at;
        }
        if (player.cape != back.key) {
            it->spells++;
            worth = true;
        }
    }
    player.cape = back.key;
    sortByLast(player.capes);
    return worth;
}

void PlayerLog::trim(PlayerRecord& player)
{
    // The oldest dated names go first; the undated ones at the front are few and say where a link came from.
    qsizetype undated = 0;
    while (undated < player.names.size() && !player.names.at(undated).dated())
        undated++;
    while (player.names.size() > MaxNames && undated < player.names.size())
        player.names.removeAt(undated);
    while (player.skins.size() > MaxSkins) {
        const auto victim = std::find_if(player.skins.rbegin(), player.skins.rend(), [&](const SkinSeen& s) { return s.key != player.wearing; });
        if (victim == player.skins.rend())
            break;
        player.skins.erase(std::next(victim).base());
    }
    while (player.capes.size() > MaxCapes) {
        const auto victim = std::find_if(player.capes.rbegin(), player.capes.rend(), [&](const CapeSeen& c) { return c.key != player.cape; });
        if (victim == player.capes.rend())
            break;
        player.capes.erase(std::next(victim).base());
    }
    while (player.met.size() > MaxMeetings)
        player.met.removeLast();
}

void PlayerLog::trimPlayers(const QString& keep)
{
    if (m_players.size() <= MaxPlayers)
        return;
    QList<QPair<qint64, QString>> byAge;
    for (const PlayerRecord& p : std::as_const(m_players))
        byAge.append({ p.latest(), p.uuid });
    std::sort(byAge.begin(), byAge.end());
    for (qsizetype i = 0; i < byAge.size() && m_players.size() > MaxPlayers; i++) {
        if (byAge.at(i).second != keep)
            m_players.remove(byAge.at(i).second);
    }
    m_dirty = true;
}

bool PlayerLog::sawProfile(const QString& uuid, const QString& name, const Look& skin, const Back& cape, qint64 at)
{
    const QString plain = plainUuid(uuid);
    if (plain.isEmpty() || at <= 0)
        return false;
    PlayerRecord& player = record(plain);
    bool worth = player.checked == 0 || at - player.checked >= QuietMs || player.missing > 0;
    player.checked = at;
    player.missing = 0;
    worth = addName(player, name, at, QStringLiteral("mojang")) || worth;
    worth = addSkin(player, skin, at, QStringLiteral("mojang")) || worth;
    worth = addCape(player, cape, at) || worth;
    // The cape that went with the skin, so an old look can be shown whole.
    for (SkinSeen& s : player.skins) {
        if (s.key == player.wearing && s.cape != player.cape) {
            s.cape = player.cape;
            worth = true;
        }
    }
    trim(player);
    if (worth)
        m_dirty = true;
    return worth;
}

bool PlayerLog::sawName(const QString& uuid, const QString& name, qint64 at, const QString& how)
{
    const QString plain = plainUuid(uuid);
    if (plain.isEmpty() || !validName(name))
        return false;
    PlayerRecord& player = record(plain);
    const bool worth = addName(player, name, at, how);
    trim(player);
    if (worth)
        m_dirty = true;
    return worth;
}

bool PlayerLog::sawSkin(const QString& uuid, const Look& skin, qint64 at, const QString& how)
{
    const QString plain = plainUuid(uuid);
    if (plain.isEmpty())
        return false;
    PlayerRecord& player = record(plain);
    const bool worth = addSkin(player, skin, at, how);
    trim(player);
    if (worth)
        m_dirty = true;
    return worth;
}

void PlayerLog::sawChecked(const QString& uuid, qint64 at, bool missing)
{
    const QString plain = plainUuid(uuid);
    if (plain.isEmpty())
        return;
    // Only for someone already in the record: a stranger Mojang has never heard of is not kept.
    auto it = m_players.find(plain);
    if (it == m_players.end())
        return;
    if (at - it->checked >= QuietMs || missing != (it->missing > 0))
        m_dirty = true;
    it->checked = at;
    if (missing)
        it->missing = at;
}

bool PlayerLog::sawTogether(const QString& uuid, const QString& instance, qint64 at)
{
    const QString plain = plainUuid(uuid);
    if (plain.isEmpty() || at <= 0)
        return false;
    PlayerRecord& player = record(plain);
    bool worth = false;
    if (!player.met.isEmpty() && player.met.first().instance == instance && at - player.met.first().last <= MeetingGapMs && at >= player.met.first().first) {
        Meeting& now = player.met.first();
        worth = at - now.last >= QuietMs;
        now.last = std::max(now.last, at);
    } else {
        player.met.prepend({ instance, at, at });
        std::stable_sort(player.met.begin(), player.met.end(), [](const Meeting& a, const Meeting& b) { return a.last > b.last; });
        worth = true;
    }
    trim(player);
    if (worth)
        m_dirty = true;
    return worth;
}

QSet<QString> PlayerLog::textureKeys() const
{
    QSet<QString> keys;
    for (const PlayerRecord& p : m_players) {
        for (const SkinSeen& s : p.skins)
            keys.insert(s.key);
        for (const CapeSeen& c : p.capes)
            keys.insert(c.key);
    }
    return keys;
}

}  // namespace PortalSocial
