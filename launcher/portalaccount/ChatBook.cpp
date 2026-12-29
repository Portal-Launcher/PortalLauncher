// SPDX-License-Identifier: GPL-3.0-only
#include "ChatBook.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUuid>

#ifdef LAUNCHER_HAS_QTSQL
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#endif

#include <algorithm>
#include <utility>

namespace PortalAccount {

ChatBook::~ChatBook()
{
    close();
}

#ifdef LAUNCHER_HAS_QTSQL

namespace {

const QString kDriver = QStringLiteral("QSQLITE");
const QString kColumns = QStringLiteral("peer, id, at, mine, state, text, seal");
// Everything that has not been sent stands after everything that has, in the order it was written.
const QString kNewestFirst = QStringLiteral("ORDER BY (state IN (0, 4)) DESC, at DESC, rowid DESC");

// Prepares, binds in order and runs. What goes wrong is said once, without what was in the message.
QSqlQuery run(const QString& connection, const QString& words, const QVariantList& values = {}, bool* ok = nullptr)
{
    QSqlQuery query(QSqlDatabase::database(connection, false));
    query.setForwardOnly(true);
    bool fine = query.prepare(words);
    for (const QVariant& value : values)
        query.addBindValue(value);
    fine = fine && query.exec();
    if (!fine)
        qWarning() << "Messages:" << query.lastError().text();
    if (ok)
        *ok = fine;
    return query;
}

ChatNote noteOf(const QSqlQuery& row)
{
    ChatNote out;
    out.peer = row.value(0).toString();
    out.id = row.value(1).toString();
    out.at = row.value(2).toLongLong();
    out.mine = row.value(3).toInt() != 0;
    out.state = static_cast<ChatNote::State>(std::clamp(row.value(4).toInt(), 0, 5));
    out.text = row.value(5).toString();
    out.seal = row.value(6).toString();
    return out;
}

QList<ChatNote> notesOf(QSqlQuery query)
{
    QList<ChatNote> out;
    while (query.next())
        out.append(noteOf(query));
    return out;
}

qint64 numberOf(QSqlQuery query)
{
    return query.next() ? query.value(0).toLongLong() : 0;
}

// Which of two things known about the player's own message says more.
int weight(ChatNote::State state)
{
    switch (state) {
        case ChatNote::State::Delivered:
            return 5;
        case ChatNote::State::Unsure:
            return 4;
        case ChatNote::State::Kept:
            return 3;
        case ChatNote::State::Passed:
            return 2;
        case ChatNote::State::Sending:
            return 1;
        case ChatNote::State::Failed:
            return 0;
    }
    return 0;
}

}  // namespace

bool ChatBook::possible()
{
    return QSqlDatabase::isDriverAvailable(kDriver);
}

bool ChatBook::open(const QString& path)
{
    close();
    if (!possible() || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    if (begin(path))
        return true;
    close();
    // Not a database any more. It is kept beside the new one, for whoever can still read something out of it.
    if (!QFileInfo::exists(path))
        return false;
    const QString aside = path + QStringLiteral(".bad");
    QFile::remove(aside);
    if (!QFile::rename(path, aside))
        return false;
    QFile::remove(path + QStringLiteral("-wal"));
    QFile::remove(path + QStringLiteral("-shm"));
    qWarning() << "Messages: the file could not be read, so a new one is begun.";
    if (begin(path))
        return true;
    close();
    return false;
}

bool ChatBook::begin(const QString& path)
{
    m_connection = QStringLiteral("messages-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase db = QSqlDatabase::addDatabase(kDriver, m_connection);
    db.setDatabaseName(path);
    db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=2000"));
    if (!db.open())
        return false;
#ifndef Q_OS_WIN
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
    bool ok = true;
    const auto say = [&](const char* words) {
        if (ok)
            run(m_connection, QString::fromLatin1(words), {}, &ok);
    };
    // Written ahead and flushed now and then: a message costs no wait for the drive, and a crash loses nothing that was
    // written before it. What is deleted is overwritten and not only forgotten.
    say("PRAGMA journal_mode = WAL");
    say("PRAGMA synchronous = NORMAL");
    say("PRAGMA secure_delete = ON");
    say("CREATE TABLE IF NOT EXISTS messages (peer TEXT NOT NULL, id TEXT NOT NULL, at INTEGER NOT NULL, mine INTEGER NOT NULL, state "
        "INTEGER NOT NULL, "
        "text TEXT NOT NULL, seal TEXT NOT NULL DEFAULT '', PRIMARY KEY (peer, id))");
    say("CREATE INDEX IF NOT EXISTS messages_by_time ON messages (peer, at)");
    say("CREATE INDEX IF NOT EXISTS messages_in_order ON messages (at)");
    say("CREATE TABLE IF NOT EXISTS talks (peer TEXT PRIMARY KEY, name TEXT NOT NULL DEFAULT '', read INTEGER NOT NULL DEFAULT 0, cleared "
        "INTEGER NOT NULL DEFAULT 0, "
        "draft TEXT NOT NULL DEFAULT '')");
    say("CREATE TABLE IF NOT EXISTS numbers (key TEXT PRIMARY KEY, value INTEGER NOT NULL)");
    say("SELECT count(*) FROM messages");
    return ok;
}

void ChatBook::close()
{
    if (m_connection.isEmpty())
        return;
    const QString connection = std::exchange(m_connection, {});
    {
        QSqlDatabase db = QSqlDatabase::database(connection, false);
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(connection);
}

bool ChatBook::put(const ChatNote& note, bool* ok)
{
    if (ok)
        *ok = isOpen();
    return isOpen() && insert(note, ok);
}

bool ChatBook::putAll(const QList<ChatNote>& notes, QList<ChatNote>* fresh)
{
    if (!isOpen())
        return false;
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    if (!db.transaction())
        return false;
    for (const ChatNote& note : notes) {
        bool ok = true;
        if (insert(note, &ok) && fresh)
            fresh->append(note);
        if (!ok) {
            db.rollback();
            if (fresh)
                fresh->clear();
            return false;
        }
    }
    if (db.commit())
        return true;
    db.rollback();
    if (fresh)
        fresh->clear();
    return false;
}

bool ChatBook::insert(const ChatNote& note, bool* ok)
{
    if (note.at <= cleared(note.peer))
        return false;
    const auto there = find(note.peer, note.id);
    if (!there) {
        run(m_connection, QStringLiteral("INSERT INTO messages (peer, id, at, mine, state, text, seal) VALUES (?, ?, ?, ?, ?, ?, ?)"),
            { note.peer, note.id, note.at, note.mine ? 1 : 0, static_cast<int>(note.state), note.text,
              note.seal.isNull() ? QStringLiteral("") : note.seal },
            ok);
        return !ok || *ok;
    }
    // Somebody else's message can never take the place of the player's own, nor the other way round.
    if (there->mine != note.mine)
        return false;
    const bool proven = there->seal.isEmpty() && !note.seal.isEmpty();
    const bool further = note.mine && weight(note.state) > weight(there->state);
    if (proven || further)
        run(m_connection, QStringLiteral("UPDATE messages SET at = ?, seal = ?, text = ?, state = ? WHERE peer = ? AND id = ?"),
            { proven ? note.at : there->at, proven ? note.seal : there->seal, proven ? note.text : there->text,
              static_cast<int>(further ? note.state : there->state), note.peer, note.id },
            ok);
    return false;
}

std::optional<ChatNote> ChatBook::find(const QString& peer, const QString& id) const
{
    if (!isOpen())
        return {};
    QSqlQuery query = run(m_connection, QStringLiteral("SELECT %1 FROM messages WHERE peer = ? AND id = ?").arg(kColumns), { peer, id });
    if (!query.next())
        return {};
    return noteOf(query);
}

void ChatBook::setState(const QString& peer, const QString& id, ChatNote::State state)
{
    if (isOpen())
        run(m_connection, QStringLiteral("UPDATE messages SET state = ? WHERE peer = ? AND id = ? AND mine = 1"),
            { static_cast<int>(state), peer, id });
}

void ChatBook::sent(const QString& peer, const QString& id, qint64 at, const QString& seal, const QString& text, ChatNote::State state)
{
    if (!isOpen())
        return;
    // The friend's launcher may have said it has it before Portal's answer came.
    const auto there = find(peer, id);
    if (there)
        run(m_connection, QStringLiteral("UPDATE messages SET at = ?, seal = ?, text = ?, state = ? WHERE peer = ? AND id = ?"),
            { at, seal, text, static_cast<int>(there->state == ChatNote::State::Delivered ? there->state : state), peer, id });
}

void ChatBook::drop(const QString& peer, const QString& id)
{
    if (isOpen())
        run(m_connection, QStringLiteral("DELETE FROM messages WHERE peer = ? AND id = ? AND state IN (0, 4)"), { peer, id });
}

QList<ChatNote> ChatBook::page(const QString& peer, int most, qint64 before) const
{
    if (!isOpen())
        return {};
    if (before > 0)
        return notesOf(run(m_connection,
                           QStringLiteral("SELECT %1 FROM messages WHERE peer = ? AND at < ? AND state NOT IN (0, 4) %2 LIMIT ?")
                               .arg(kColumns, kNewestFirst),
                           { peer, before, most }));
    return notesOf(
        run(m_connection, QStringLiteral("SELECT %1 FROM messages WHERE peer = ? %2 LIMIT ?").arg(kColumns, kNewestFirst), { peer, most }));
}

QList<ChatNote> ChatBook::after(qint64 since, int most) const
{
    return !isOpen() ? QList<ChatNote>()
                     : notesOf(run(m_connection,
                                   QStringLiteral("SELECT %1 FROM messages WHERE at > ? AND state NOT IN (0, 4) ORDER BY at, rowid LIMIT ?")
                                       .arg(kColumns),
                                   { since, most }));
}

qint64 ChatBook::newestButFor(int n) const
{
    return isOpen() ? numberOf(run(m_connection, QStringLiteral("SELECT at FROM messages ORDER BY at DESC LIMIT 1 OFFSET ?"), { n })) : 0;
}

QList<ChatNote> ChatBook::own(ChatNote::State state) const
{
    return !isOpen() ? QList<ChatNote>()
                     : notesOf(run(m_connection,
                                   QStringLiteral("SELECT %1 FROM messages WHERE mine = 1 AND state = ? ORDER BY at, rowid").arg(kColumns),
                                   { static_cast<int>(state) }));
}

QList<ChatTalk> ChatBook::talks() const
{
    QList<ChatTalk> out;
    if (!isOpen())
        return out;
    QStringList peers;
    QSqlQuery all = run(m_connection, QStringLiteral("SELECT DISTINCT peer FROM messages"));
    while (all.next())
        peers.append(all.value(0).toString());
    for (const QString& peer : std::as_const(peers)) {
        const QList<ChatNote> newest = page(peer, 1);
        if (!newest.isEmpty())
            out.append({ peer, nameOf(peer), newest.constFirst(), unread(peer) });
    }
    std::sort(out.begin(), out.end(), [](const ChatTalk& a, const ChatTalk& b) { return a.last.at > b.last.at; });
    return out;
}

int ChatBook::unread(const QString& peer) const
{
    return isOpen() ? static_cast<int>(
                          numberOf(run(m_connection, QStringLiteral("SELECT count(*) FROM messages WHERE peer = ? AND at > ? AND mine = 0"),
                                       { peer, read(peer) })))
                    : 0;
}

qint64 ChatBook::newest(const QString& peer) const
{
    return isOpen() ? numberOf(run(m_connection, QStringLiteral("SELECT max(at) FROM messages WHERE peer = ? AND mine = 0"), { peer })) : 0;
}

qint64 ChatBook::read(const QString& peer) const
{
    return isOpen() ? numberOf(run(m_connection, QStringLiteral("SELECT read FROM talks WHERE peer = ?"), { peer })) : 0;
}

bool ChatBook::setRead(const QString& peer, qint64 at)
{
    if (!isOpen() || at <= read(peer))
        return false;
    const int before = unread(peer);
    run(m_connection, QStringLiteral("INSERT INTO talks (peer, read) VALUES (?, ?) ON CONFLICT (peer) DO UPDATE SET read = excluded.read"),
        { peer, at });
    return before != unread(peer);
}

QString ChatBook::nameOf(const QString& peer) const
{
    if (!isOpen())
        return {};
    QSqlQuery query = run(m_connection, QStringLiteral("SELECT name FROM talks WHERE peer = ?"), { peer });
    return query.next() ? query.value(0).toString() : QString();
}

void ChatBook::setName(const QString& peer, const QString& name)
{
    if (isOpen() && !name.isEmpty() && nameOf(peer) != name)
        run(m_connection,
            QStringLiteral("INSERT INTO talks (peer, name) VALUES (?, ?) ON CONFLICT (peer) DO UPDATE SET name = excluded.name"),
            { peer, name });
}

QString ChatBook::draft(const QString& peer) const
{
    if (!isOpen())
        return {};
    QSqlQuery query = run(m_connection, QStringLiteral("SELECT draft FROM talks WHERE peer = ?"), { peer });
    return query.next() ? query.value(0).toString() : QString();
}

void ChatBook::setDraft(const QString& peer, const QString& text)
{
    if (isOpen() && draft(peer) != text)
        run(m_connection,
            QStringLiteral("INSERT INTO talks (peer, draft) VALUES (?, ?) ON CONFLICT (peer) DO UPDATE SET draft = excluded.draft"),
            { peer, text.isNull() ? QStringLiteral("") : text });
}

qint64 ChatBook::cleared(const QString& peer) const
{
    return std::max(numberOf(run(m_connection, QStringLiteral("SELECT cleared FROM talks WHERE peer = ?"), { peer })),
                    number(QStringLiteral("cleared")));
}

void ChatBook::clear(const QString& peer)
{
    if (!isOpen())
        return;
    // Counted in Portal's time, which the messages have, and not in this PC's, which may be days ahead of it.
    const qint64 upTo =
        numberOf(run(m_connection, QStringLiteral("SELECT max(at) FROM messages WHERE peer = ? AND state NOT IN (0, 4)"), { peer }));
    run(m_connection, QStringLiteral("DELETE FROM messages WHERE peer = ?"), { peer });
    run(m_connection,
        QStringLiteral("INSERT INTO talks (peer, cleared, read) VALUES (?, ?, ?) ON CONFLICT (peer) DO UPDATE SET cleared = max(cleared, "
                       "excluded.cleared), "
                       "read = max(read, excluded.read), draft = ''"),
        { peer, upTo, upTo });
    // Out of the file that is written ahead as well.
    run(m_connection, QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)"));
}

void ChatBook::clearAll()
{
    if (!isOpen())
        return;
    const qint64 upTo = numberOf(run(m_connection, QStringLiteral("SELECT max(at) FROM messages WHERE state NOT IN (0, 4)")));
    run(m_connection, QStringLiteral("DELETE FROM messages"));
    run(m_connection, QStringLiteral("DELETE FROM talks"));
    setNumber(QStringLiteral("cleared"), std::max(upTo, number(QStringLiteral("cleared"))));
    run(m_connection, QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)"));
    run(m_connection, QStringLiteral("VACUUM"));
}

int ChatBook::count() const
{
    return isOpen() ? static_cast<int>(numberOf(run(m_connection, QStringLiteral("SELECT count(*) FROM messages")))) : 0;
}

qint64 ChatBook::number(const QString& key) const
{
    return isOpen() ? numberOf(run(m_connection, QStringLiteral("SELECT value FROM numbers WHERE key = ?"), { key })) : 0;
}

void ChatBook::setNumber(const QString& key, qint64 value)
{
    if (isOpen())
        run(m_connection,
            QStringLiteral("INSERT INTO numbers (key, value) VALUES (?, ?) ON CONFLICT (key) DO UPDATE SET value = excluded.value"),
            { key, value });
}

#else  // A build without Qt Sql has nowhere to keep messages, so it has none.

bool ChatBook::possible()
{
    return false;
}
bool ChatBook::open(const QString&)
{
    return false;
}
bool ChatBook::begin(const QString&)
{
    return false;
}
void ChatBook::close() {}
bool ChatBook::insert(const ChatNote&, bool*)
{
    return false;
}
bool ChatBook::put(const ChatNote&, bool* ok)
{
    if (ok)
        *ok = false;
    return false;
}
bool ChatBook::putAll(const QList<ChatNote>&, QList<ChatNote>*)
{
    return false;
}
std::optional<ChatNote> ChatBook::find(const QString&, const QString&) const
{
    return {};
}
void ChatBook::setState(const QString&, const QString&, ChatNote::State) {}
void ChatBook::sent(const QString&, const QString&, qint64, const QString&, const QString&, ChatNote::State) {}
void ChatBook::drop(const QString&, const QString&) {}
QList<ChatNote> ChatBook::page(const QString&, int, qint64) const
{
    return {};
}
QList<ChatNote> ChatBook::after(qint64, int) const
{
    return {};
}
qint64 ChatBook::newestButFor(int) const
{
    return 0;
}
QList<ChatNote> ChatBook::own(ChatNote::State) const
{
    return {};
}
QList<ChatTalk> ChatBook::talks() const
{
    return {};
}
int ChatBook::unread(const QString&) const
{
    return 0;
}
qint64 ChatBook::newest(const QString&) const
{
    return 0;
}
qint64 ChatBook::read(const QString&) const
{
    return 0;
}
bool ChatBook::setRead(const QString&, qint64)
{
    return false;
}
QString ChatBook::nameOf(const QString&) const
{
    return {};
}
void ChatBook::setName(const QString&, const QString&) {}
QString ChatBook::draft(const QString&) const
{
    return {};
}
void ChatBook::setDraft(const QString&, const QString&) {}
qint64 ChatBook::cleared(const QString&) const
{
    return 0;
}
void ChatBook::clear(const QString&) {}
void ChatBook::clearAll() {}
int ChatBook::count() const
{
    return 0;
}
qint64 ChatBook::number(const QString&) const
{
    return 0;
}
void ChatBook::setNumber(const QString&, qint64) {}

#endif

}  // namespace PortalAccount
