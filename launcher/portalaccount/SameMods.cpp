// SPDX-License-Identifier: GPL-3.0-only
#include "SameMods.h"

#include <QCryptographicHash>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <utility>

namespace PortalAccount {

namespace {

// Larger than any mod there is; past it a size is a mistake or a trick.
constexpr double kLargest = 2.0 * 1024 * 1024 * 1024;

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

// Shown to a person, in a window of this launcher: one line, without anything that turns the text around it.
QString words(const QJsonValue& value, int longest)
{
    QString out;
    for (const QChar c : value.toString()) {
        const QChar::Category kind = c.category();
        if (kind == QChar::Other_Control || kind == QChar::Other_Format || kind == QChar::Separator_Line || kind == QChar::Separator_Paragraph)
            continue;
        out += c;
        if (out.size() >= longest)
            break;
    }
    if (!out.isEmpty() && out.back().isHighSurrogate())
        out.chop(1);
    return out.trimmed();
}

bool isHex(const QString& text, int length)
{
    return text.size() == length && std::all_of(text.begin(), text.end(), [](QChar c) { return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f'); });
}

const QHash<QString, WorldMod::Side>& sides()
{
    static const QHash<QString, WorldMod::Side> all{ { str("both"), WorldMod::Side::Both }, { str("client"), WorldMod::Side::Client }, { str("server"), WorldMod::Side::Server } };
    return all;
}

QJsonObject written(const WorldMod& mod)
{
    QJsonObject out{ { str("f"), mod.file }, { str("h"), mod.sha1 }, { str("z"), double(mod.size) } };
    const auto put = [&](const char* key, const QString& value) {
        if (!value.isEmpty())
            out.insert(str(key), value);
    };
    put("i", mod.id);
    put("n", mod.name);
    put("v", mod.version);
    put("h5", mod.sha512);
    if (mod.fingerprint != 0)
        out.insert(str("m"), double(mod.fingerprint));
    put("s", sides().key(mod.side));
    return out;
}

QByteArray compact(const QJsonObject& object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

// "sodium-extra" and "sodium_extra" are one mod.
QString plainId(QString id)
{
    return id.toLower().remove(u'-').remove(u'_');
}

}  // namespace

bool isJarName(const QString& name)
{
    if (name.size() < 5 || name.size() > 200 || !name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive) || name.startsWith(u'.') || name.startsWith(u' '))
        return false;
    for (const QChar c : name) {
        const QChar::Category kind = c.category();
        if (kind == QChar::Other_Control || kind == QChar::Other_Format || kind == QChar::Separator_Line || kind == QChar::Separator_Paragraph
            || QStringLiteral("/\\:*?\"<>|").contains(c))
            return false;
    }
    // Windows opens a device for these, whatever comes after the dot.
    static const QRegularExpression device(QStringLiteral("^(con|prn|aux|nul|com[0-9\\x{B9}\\x{B2}\\x{B3}]|lpt[0-9\\x{B9}\\x{B2}\\x{B3}]|conin\\$|conout\\$) *(\\.|$)"), QRegularExpression::CaseInsensitiveOption);
    return !device.match(name).hasMatch();
}

QString sharedMark(const QString& sharedPackId, const QString& salt)
{
    if (sharedPackId.isEmpty() || salt.isEmpty())
        return {};
    return QString::fromLatin1(QCryptographicHash::hash("portal shared pack\n" + salt.toUtf8() + '\n' + sharedPackId.toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool samePack(const QString& one, const QString& other)
{
    return !one.isEmpty() && one.section(u':', 0, 1) == other.section(u':', 0, 1);
}

QList<QByteArray> tellMods(const WorldMods& world)
{
    if (world.mods.size() > ModsHeard::kMods)
        return {};
    QList<QByteArray> out;
    QJsonObject first{ { str("t"), str("mods") },
                       { str("count"), int(world.mods.size()) },
                       { str("minecraft"), world.minecraft },
                       { str("loader"), world.loader },
                       { str("loaderVersion"), world.loaderVersion },
                       { str("shared"), world.shared },
                       { str("salt"), world.salt } };
    // An older Portal reads past these.
    if (!world.pack.isEmpty()) {
        first.insert(str("pack"), world.pack);
        first.insert(str("packVersion"), world.packVersion);
    }
    if (!world.rules.isEmpty())
        first.insert(str("rules"), world.rules);
    out.append(compact(first));
    QJsonArray part;
    qsizetype size = 0;
    const auto send = [&] {
        if (!part.isEmpty())
            out.append(compact({ { str("t"), str("mods.more") }, { str("mods"), part } }));
        part = {};
        size = 0;
    };
    for (const WorldMod& mod : world.mods) {
        const QJsonObject one = written(mod);
        const qsizetype length = compact(one).size() + 1;
        // room for the words around the list
        if (size + length > ModsHeard::kMessage - 100)
            send();
        part.append(one);
        size += length;
    }
    send();
    const bool fits = out.size() <= ModsHeard::kMessages && std::all_of(out.begin(), out.end(), [](const QByteArray& one) { return one.size() <= ModsHeard::kMessage; });
    return fits ? out : QList<QByteArray>();
}

QByteArray tellNoMods()
{
    return compact({ { str("t"), str("mods.none") } });
}

QByteArray tellModsSoon()
{
    return compact({ { str("t"), str("mods.soon") } });
}

QByteArray askMods()
{
    return compact({ { str("t"), str("mods?") } });
}

QByteArray tellGetting(int percent)
{
    return compact({ { str("t"), str("getting") }, { str("percent"), std::clamp(percent, 0, 100) } });
}

FriendSays readFriend(const QByteArray& message)
{
    // Nothing a friend's launcher says is long.
    if (message.size() > 1024)
        return {};
    const QJsonObject said = QJsonDocument::fromJson(message).object();
    const QString kind = said.value(str("t")).toString();
    if (kind.isEmpty())
        return {};
    if (kind == QLatin1String("mods?"))
        return { FriendSays::Kind::AskMods, 0 };
    if (kind == QLatin1String("getting")) {
        const int percent = said.value(str("percent")).toInt(-1);
        return percent < 0 || percent > 100 ? FriendSays{} : FriendSays{ FriendSays::Kind::Getting, percent };
    }
    return { FriendSays::Kind::Other, 0 };
}

ModsHeard::State ModsHeard::bad()
{
    m_world = {};
    m_names.clear();
    return m_state = State::Bad;
}

bool ModsHeard::take(const QJsonObject& said)
{
    WorldMod mod;
    mod.file = said.value(str("f")).toString();
    mod.sha1 = said.value(str("h")).toString();
    mod.sha512 = said.value(str("h5")).toString();
    const double size = said.value(str("z")).toDouble(-1);
    if (!isJarName(mod.file) || !isHex(mod.sha1, 40) || (!mod.sha512.isEmpty() && !isHex(mod.sha512, 128)) || !(size > 0 && size <= kLargest))
        return false;
    mod.size = qint64(size);
    if (const double mark = said.value(str("m")).toDouble(); mark >= 1 && mark <= 4294967295.0)
        mod.fingerprint = quint32(mark);
    mod.id = words(said.value(str("i")), 100);
    mod.name = words(said.value(str("n")), 100);
    mod.version = words(said.value(str("v")), 60);
    mod.side = sides().value(said.value(str("s")).toString(), WorldMod::Side::Unknown);
    m_names.append(mod.file.toCaseFolded());
    m_world.mods.append(mod);
    return true;
}

ModsHeard::State ModsHeard::hear(const QByteArray& message)
{
    if (m_state != State::Waiting)
        return m_state;
    if (message.size() > kMessage)
        return bad();
    const QJsonObject said = QJsonDocument::fromJson(message).object();
    const QString kind = said.value(str("t")).toString();
    // Once, and only before the list.
    if (kind == QLatin1String("mods.soon") && m_expected < 0 && !std::exchange(m_soon, true))
        return m_state;
    if (++m_messages > kMessages)
        return bad();
    if (m_expected < 0 && kind == QLatin1String("mods.none"))
        return m_state = State::None;
    if (m_expected < 0) {
        const int count = said.value(str("count")).toInt(-1);
        if (kind != QLatin1String("mods") || count < 0 || count > kMods)
            return bad();
        static const QStringList loaders{ QString(), str("fabric"), str("quilt"), str("forge"), str("neoforge") };
        static const QRegularExpression version(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9 ._+-]{0,59}$"));
        const QString shared = said.value(str("shared")).toString();
        const QString salt = said.value(str("salt")).toString();
        m_world.minecraft = said.value(str("minecraft")).toString();
        m_world.loader = said.value(str("loader")).toString();
        m_world.loaderVersion = said.value(str("loaderVersion")).toString();
        // These choose what is installed, so they are what they should be or the list is worth nothing.
        if (!version.match(m_world.minecraft).hasMatch() || !loaders.contains(m_world.loader)
            || (!m_world.loaderVersion.isEmpty() && !version.match(m_world.loaderVersion).hasMatch()) || (!shared.isEmpty() && (!isHex(shared, 64) || !isHex(salt, 32))))
            return bad();
        m_world.shared = shared;
        m_world.salt = shared.isEmpty() ? QString() : salt;
        // These only decide what is asked, and a pack is looked up on its own site by its id: odd ones count as not said.
        static const QRegularExpression published(QStringLiteral("^(modrinth|flame):[A-Za-z0-9_-]{1,64}:[A-Za-z0-9_-]{1,64}$"));
        if (const QString pack = said.value(str("pack")).toString(); published.match(pack).hasMatch()) {
            m_world.pack = pack;
            m_world.packVersion = words(said.value(str("packVersion")), 60);
        }
        if (const QString rules = said.value(str("rules")).toString(); rules == kNoRules || isHex(rules, 64))
            m_world.rules = rules;
        m_expected = count;
    } else {
        const QJsonArray mods = said.value(str("mods")).toArray();
        if (kind != QLatin1String("mods.more") || mods.isEmpty() || m_world.mods.size() + mods.size() > m_expected)
            return bad();
        for (const QJsonValue& one : mods) {
            if (!take(one.toObject()))
                return bad();
        }
    }
    if (m_world.mods.size() < m_expected)
        return m_state;
    // Two files of one name would overwrite each other here, whatever they are there.
    if (QSet<QString>(m_names.begin(), m_names.end()).size() != m_names.size())
        return bad();
    m_names.clear();
    return m_state = State::Whole;
}

ModsApart compareMods(const QList<WorldMod>& theirs, const QList<WorldMod>& mine)
{
    ModsApart out;
    QHash<QString, int> bySum;
    QHash<QString, int> byId;
    for (int i = 0; i < mine.size(); i++) {
        bySum.insert(mine.at(i).sha1, i);
        if (!mine.at(i).id.isEmpty())
            byId.insert(plainId(mine.at(i).id), i);
    }
    QSet<int> met;
    for (const WorldMod& mod : theirs) {
        int here = bySum.value(mod.sha1, -1);
        if (here >= 0) {
            met.insert(here);
            continue;
        }
        here = mod.id.isEmpty() ? -1 : byId.value(plainId(mod.id), -1);
        if (here >= 0) {
            met.insert(here);
            // The same release from the other site is another file and the same mod.
            if (!mod.version.isEmpty() && mine.at(here).version == mod.version)
                continue;
        }
        // Only on a server: a world on a player's PC never loads it.
        if (mod.side == WorldMod::Side::Server)
            continue;
        if (mod.side == WorldMod::Side::Client)
            out.onlyLooks.append(mod);
        else if (here >= 0)
            out.changed.append({ mod, mine.at(here) });
        else
            out.missing.append(mod);
    }
    for (int i = 0; i < mine.size(); i++) {
        const WorldMod::Side side = mine.at(i).side;
        if (!met.contains(i) && side != WorldMod::Side::Client && side != WorldMod::Side::Server)
            out.extra.append(mine.at(i));
    }
    return out;
}

}  // namespace PortalAccount
