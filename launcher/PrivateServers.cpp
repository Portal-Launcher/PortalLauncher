// SPDX-License-Identifier: GPL-3.0-only
#include "PrivateServers.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QRegularExpression>

#include <algorithm>

#include "FileSystem.h"

namespace PrivateServers {

namespace {

constexpr int kUsualPort = 25565;

struct Parts {
    QString host;
    int port = kUsualPort;
};

// The same reading of an address as the statistics agent's (Place.normal), so both name a server alike.
Parts split(const QString& address)
{
    const QString text = address.trimmed().toLower();
    if (text.isEmpty() || text.size() > 255)
        return {};
    Parts parts;
    QString port;
    if (text.startsWith(QLatin1Char('['))) {
        const qsizetype end = text.indexOf(QLatin1Char(']'));
        if (end < 0)
            return {};
        parts.host = text.left(end + 1);
        const QString rest = text.mid(end + 1);
        if (rest.startsWith(QLatin1Char(':')))
            port = rest.mid(1);
    } else if (text.count(QLatin1Char(':')) > 1) {
        // A bare IPv6 address.
        parts.host = QLatin1Char('[') + text + QLatin1Char(']');
    } else {
        parts.host = text.section(QLatin1Char(':'), 0, 0);
        port = text.section(QLatin1Char(':'), 1);
    }
    while (parts.host.endsWith(QLatin1Char('.')))
        parts.host.chop(1);
    parts.host = parts.host.trimmed();
    if (parts.host.isEmpty())
        return {};
    // The game takes its usual port when what stands there is none.
    bool ok = false;
    const int number = port.trimmed().toInt(&ok);
    if (ok && number > 0 && number <= 65535)
        parts.port = number;
    return parts;
}

// The name the statistics agent gives a server's file: Place.hash("server host:port").
QString statisticsId(const QString& address)
{
    const Parts parts = split(address);
    const QByteArray text = QStringLiteral("server %1:%2").arg(parts.host).arg(parts.port).toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(text, QCryptographicHash::Sha256).toHex().left(24));
}

// The game's list and its own copy of the last one, the copies takeOut() keeps, and what is set beside any of them when
// it is damaged or changed (servers.dat.bad, servers.dat.changed).
bool isServerList(const QString& name)
{
    return name.startsWith(QLatin1String("servers.dat")) || (name.startsWith(QLatin1String("servers-")) && name.contains(QLatin1String(".dat")));
}

// Whether `host` stands in `path` as a name of its own: "Multiplayer_play.example.com/map.zip" for play.example.com,
// not "display.example.com".
bool namedIn(const QString& path, const QString& host)
{
    if (!host.contains(QLatin1Char('.')) || host.size() < 4)
        return false;
    for (qsizetype at = path.indexOf(host); at >= 0; at = path.indexOf(host, at + 1)) {
        const QChar before = at > 0 ? path.at(at - 1) : QLatin1Char('/');
        const qsizetype end = at + host.size();
        const QChar after = end < path.size() ? path.at(end) : QLatin1Char('/');
        const bool starts = !before.isLetterOrNumber() && before != QLatin1Char('.') && before != QLatin1Char('-');
        if (starts && !after.isLetterOrNumber() && after != QLatin1Char('-'))
            return true;
    }
    return false;
}

QStringList sorted(const QSet<QString>& keys)
{
    QStringList list(keys.begin(), keys.end());
    list.sort();
    return list;
}

}  // namespace

QString key(const QString& address)
{
    const Parts parts = split(address);
    if (parts.host.isEmpty() || parts.port == kUsualPort)
        return parts.host;
    return parts.host + QLatin1Char(':') + QString::number(parts.port);
}

QString host(const QString& address)
{
    return split(address).host;
}

Store::Store(const QString& file, QObject* parent) : QObject(parent), m_file(QFileInfo(file).absoluteFilePath()) {}

Store& Store::get()
{
    static Store store(QStringLiteral("private-servers.json"));
    return store;
}

void Store::read() const
{
    // A file another program held is tried again the next time.
    if (m_read)
        return;
    m_trouble.clear();
    m_damaged = false;
    QFile file(m_file);
    if (!file.exists()) {
        m_read = true;
        return;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        m_trouble = tr("The list of servers you keep private could not be read (%1). Until it can be, no server leaves this PC.")
                        .arg(file.errorString());
        return;
    }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        m_trouble = tr("The list of servers you keep private could not be read (%1). Until it can be, no server leaves this PC.")
                        .arg(file.errorString());
        return;
    }
    const QJsonObject root = QJsonDocument::fromJson(bytes).object();
    const QJsonValue servers = root.value(QStringLiteral("servers"));
    m_read = true;
    if (!servers.isArray()) {
        m_damaged = true;
        m_trouble = tr("The list of servers you keep private is damaged. No server leaves this PC until you choose again which ones to keep "
                       "private.");
        return;
    }
    const QJsonObject since = root.value(QStringLiteral("since")).toObject();
    for (const QJsonValue& one : servers.toArray()) {
        const QString address = key(one.toString());
        if (address.isEmpty())
            continue;
        m_keys.insert(address);
        if (const qint64 when = since.value(address).toInteger(); when > 0)
            m_since.insert(address, when);
    }
    for (const QJsonValue& one : root.value(QStringLiteral("waiting")).toArray()) {
        const Waiting wait{ one[QStringLiteral("instance")].toString(), key(one[QStringLiteral("address")].toString()) };
        if (!wait.instance.isEmpty() && m_keys.contains(wait.address))
            m_waiting.append(wait);
    }
}

bool Store::write(const QSet<QString>& keys, const QHash<QString, qint64>& since, const QList<Waiting>& waiting, QString* error)
{
    QJsonObject times;
    for (auto it = since.cbegin(); it != since.cend(); ++it)
        times.insert(it.key(), it.value());
    QJsonObject all{ { QStringLiteral("version"), 1 },
                     { QStringLiteral("servers"), QJsonArray::fromStringList(sorted(keys)) },
                     { QStringLiteral("since"), times } };
    QJsonArray waits;
    for (const Waiting& one : waiting)
        waits.append(QJsonObject{ { QStringLiteral("instance"), one.instance }, { QStringLiteral("address"), one.address } });
    if (!waits.isEmpty())
        all.insert(QStringLiteral("waiting"), waits);
    if (const auto written = FS::write(m_file, QJsonDocument(all).toJson()); !written) {
        if (error)
            *error = written.error();
        return false;
    }
    m_keys = keys;
    m_since = since;
    m_waiting = waiting;
    return true;
}

QList<Store::Waiting> Store::waiting() const
{
    const QMutexLocker lock(&m_lock);
    read();
    return m_waiting;
}

bool Store::setWaiting(const QList<Waiting>& waiting)
{
    const QMutexLocker lock(&m_lock);
    read();
    if (!m_read || m_damaged)
        return false;
    QList<Waiting> next;
    for (const Waiting& one : waiting) {
        const Waiting wait{ one.instance, key(one.address) };
        if (m_keys.contains(wait.address) && !next.contains(wait))
            next.append(wait);
    }
    return next == m_waiting || write(m_keys, m_since, next, nullptr);
}

bool Store::contains(const QString& address) const
{
    const QMutexLocker lock(&m_lock);
    read();
    return m_keys.contains(key(address));
}

QStringList Store::addresses() const
{
    const QMutexLocker lock(&m_lock);
    read();
    return sorted(m_keys);
}

QStringList Store::hosts() const
{
    const QMutexLocker lock(&m_lock);
    read();
    QSet<QString> out;
    for (const QString& address : std::as_const(m_keys))
        out.insert(host(address));
    return sorted(out);
}

bool Store::hides(const QString& address) const
{
    const QMutexLocker lock(&m_lock);
    read();
    return !m_trouble.isEmpty() || m_keys.contains(key(address));
}

bool Store::hidesHost(const QString& address) const
{
    const QMutexLocker lock(&m_lock);
    read();
    if (!m_trouble.isEmpty())
        return true;
    const QString name = host(address);
    return !name.isEmpty() && std::any_of(m_keys.cbegin(), m_keys.cend(), [&name](const QString& one) { return host(one) == name; });
}

bool Store::hidesStatistics(const QString& id) const
{
    const QMutexLocker lock(&m_lock);
    read();
    return !m_trouble.isEmpty() ||
           std::any_of(m_keys.cbegin(), m_keys.cend(), [&id](const QString& one) { return statisticsId(one) == id; });
}

qint64 Store::since(const QString& address) const
{
    const QMutexLocker lock(&m_lock);
    read();
    return m_since.value(key(address));
}

bool Store::isEmpty() const
{
    const QMutexLocker lock(&m_lock);
    read();
    return m_trouble.isEmpty() && m_keys.isEmpty();
}

QString Store::trouble() const
{
    const QMutexLocker lock(&m_lock);
    read();
    return m_trouble;
}

bool Store::set(const QString& address, bool on, QString* error)
{
    const QString wanted = key(address);
    if (wanted.isEmpty()) {
        if (error)
            *error = tr("That is no server address.");
        return false;
    }
    {
        const QMutexLocker lock(&m_lock);
        read();
        if (!m_read) {
            if (error)
                *error = m_trouble;
            return false;
        }
        if (!m_damaged && m_keys.contains(wanted) == on)
            return true;
        // The damaged file is kept beside the new one: it may still be read by eye.
        if (m_damaged) {
            const QString kept = m_file + QStringLiteral(".damaged-") + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
            if (!QFile::copy(m_file, kept)) {
                if (error)
                    *error = tr("The damaged list could not be set aside, so nothing was changed.");
                return false;
            }
        }
        QSet<QString> next = m_keys;
        QHash<QString, qint64> since = m_since;
        QList<Waiting> waiting = m_waiting;
        if (on) {
            next.insert(wanted);
            since.insert(wanted, QDateTime::currentMSecsSinceEpoch());
        } else {
            next.remove(wanted);
            since.remove(wanted);
            waiting.removeIf([&wanted](const Waiting& one) { return one.address == wanted; });
        }
        if (!write(next, since, waiting, error))
            return false;
        m_damaged = false;
        m_trouble.clear();
    }
    emit changed();
    return true;
}

bool contains(const QString& address)
{
    return Store::get().contains(address);
}

QStringList hosts()
{
    return Store::get().hosts();
}

QList<ServersDat::Entry> without(const QList<ServersDat::Entry>& servers)
{
    return without(servers, Store::get());
}

QList<ServersDat::Entry> without(const QList<ServersDat::Entry>& servers, const Store& store)
{
    QList<ServersDat::Entry> out;
    for (const ServersDat::Entry& entry : servers) {
        if (!store.hides(entry.address))
            out.append(entry);
    }
    return out;
}

QString mark()
{
    return mark(Store::get());
}

QString mark(const Store& store)
{
    if (store.isEmpty())
        return {};
    // A hash: this ends up in files that hold no addresses.
    return QString::fromLatin1(
        QCryptographicHash::hash(store.addresses().join(QLatin1Char('\n')).toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
}

QString nameWithout(const QString& name)
{
    return nameWithout(name, Store::get());
}

QString nameWithout(const QString& name, const Store& store)
{
    if (store.isEmpty())
        return name;
    QString out = name;
    for (const QString& one : store.hosts()) {
        // "home" alone is a word like any other.
        if (!one.contains(QLatin1Char('.')) || one.size() < 4)
            continue;
        const QRegularExpression address(QStringLiteral("(?<![\\w.-])") + QRegularExpression::escape(one) + QStringLiteral("\\.?(?::[0-9]{1,5})?(?![\\w-])(?!\\.\\w)"),
                                         QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
        out.remove(address);
    }
    if (out == name)
        return name;
    // What stood around it: "My pack (home.example.com)", "home.example.com - modded".
    static const QRegularExpression emptied(QStringLiteral("\\(\\s*\\)|\\[\\s*\\]"));
    static const QRegularExpression edges(QStringLiteral("^[\\s|:,/-]+|[\\s|:,/-]+$"));
    return out.remove(emptied).simplified().remove(edges);
}

Travel travel(const QString& path, const QString& file, QByteArray* instead)
{
    return travel(path, file, instead, Store::get());
}

Travel travel(const QString& path, const QString& file, QByteArray* instead, const Store& store)
{
    if (store.isEmpty())
        return Travel::AsItIs;
    const QString lower = path.toLower();
    const QString name = lower.section(QLatin1Char('/'), -1);

    if (isServerList(name)) {
        const auto bytes = FS::read(file);
        int dropped = 0;
        const auto clean = bytes ? ServersDat::without(
                                       *bytes, [&store](const ServersDat::Entry& entry) { return store.hides(entry.address); }, &dropped)
                                 : std::nullopt;
        // One that cannot be read may hold any of them.
        if (!clean)
            return Travel::LeftOut;
        if (dropped == 0)
            return Travel::AsItIs;
        *instead = *clean;
        return Travel::Instead;
    }

    // Also one that was set beside it (options.txt.changed).
    if (name.startsWith(QLatin1String("options.txt"))) {
        const auto bytes = FS::read(file);
        if (!bytes)
            return Travel::AsItIs;
        QList<QByteArray> lines = bytes->split('\n');
        bool changed = false;
        for (QByteArray& line : lines) {
            if (!line.startsWith("lastServer:"))
                continue;
            const bool carriage = line.endsWith('\r');
            const QString typed = QString::fromUtf8(line.mid(11)).trimmed();
            if (typed.isEmpty() || !store.hides(typed))
                continue;
            line = carriage ? QByteArray("lastServer:\r") : QByteArray("lastServer:");
            changed = true;
        }
        if (!changed)
            return Travel::AsItIs;
        *instead = lines.join('\n');
        return Travel::Instead;
    }

    if (lower.contains(QLatin1String(".portal/stats/")) && name.startsWith(QLatin1String("server-"))) {
        return store.hidesStatistics(name.mid(7).section(QLatin1Char('.'), 0, 0)) ? Travel::LeftOut : Travel::AsItIs;
    }

    const QStringList names = store.hosts();
    return std::any_of(names.cbegin(), names.cend(), [&lower](const QString& one) { return namedIn(lower, one); }) ? Travel::LeftOut
                                                                                                                     : Travel::AsItIs;
}

int takeOut(const QString& serversDat, const QString& address, const QString& backupFolder, QString* error)
{
    const auto fail = [error](const QString& why) {
        if (error)
            *error = why;
        return -1;
    };
    if (!QFile::exists(serversDat))
        return 0;
    const auto bytes = FS::read(serversDat);
    if (!bytes)
        return fail(bytes.error());
    const QString gone = key(address);
    int dropped = 0;
    const auto clean = ServersDat::without(*bytes, [&gone](const ServersDat::Entry& entry) { return key(entry.address) == gone; }, &dropped);
    if (!clean)
        return fail(Store::tr("Its server list could not be read."));
    if (dropped == 0)
        return 0;
    // First the copy, so there is a way back whatever happens next.
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    if (const auto kept = FS::write(QDir(backupFolder).filePath(QStringLiteral("servers-%1.dat").arg(stamp)), *bytes); !kept)
        return fail(kept.error());
    if (const auto written = FS::write(serversDat, *clean); !written)
        return fail(written.error());
    return dropped;
}

}  // namespace PrivateServers
