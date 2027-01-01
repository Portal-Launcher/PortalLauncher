// SPDX-License-Identifier: GPL-3.0-only
#include "Chat.h"

#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStringView>

#include <algorithm>
#include <limits>
#include <utility>

namespace PortalAccount {

namespace {

constexpr qint64 kDay = 24LL * 3600 * 1000;
// Several that come together are said to have arrived together.
constexpr int kGotAfter = 1500;
constexpr int kGotAtOnce = 20;
// The friend's launcher answers within seconds. One that has not by now is most likely on a PC that sleeps.
constexpr qint64 kUnheard = 60 * 1000;
constexpr int kSeenAfter = 2500;
constexpr int kPatience = 20 * 1000;
// "Slower" for this long is waited out without a word.
constexpr int kSoon = 20;
constexpr int kTries = 3;
constexpr int kPage = 60;
constexpr int kGapPage = 100;
// What a new PC is told by another one, at most.
constexpr int kBroughtOver = 2000;
// A message of the line may be 48 KB long.
constexpr int kRoom = 40 * 1024;
constexpr int kIds = 200;
const QString kGap = QStringLiteral("gap");
// Portal had messages the last time it was there, so what was said can be read, and written to, before it is back.
const QString kOffered = QStringLiteral("offered");

QString str(const QJsonObject& from, const char* key)
{
    return from.value(QLatin1String(key)).toString();
}
qint64 number(const QJsonObject& from, const char* key)
{
    return static_cast<qint64>(from.value(QLatin1String(key)).toDouble());
}
bool isPerson(const QString& id)
{
    static const QRegularExpression person(QStringLiteral("^[0-9a-f]{32}$"));
    return person.match(id).hasMatch();
}

// Fifteen random bytes: twenty characters that no two messages share.
QString makeId()
{
    QByteArray bytes(16, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(bytes.data()), bytes.size() / 4);
    return QString::fromLatin1(bytes.left(15).toBase64(QByteArray::Base64UrlEncoding));
}

ChatNote noteOf(const QJsonObject& from, const QString& peer, bool mine, ChatNote::State state)
{
    return { peer, str(from, "id"), number(from, "at"), mine, state, str(from, "text"), str(from, "seal") };
}
bool sound(const ChatNote& note)
{
    return isPerson(note.peer) && !note.id.isEmpty() && note.at > 0 && !note.text.isEmpty();
}

QJsonObject asJson(const ChatNote& note)
{
    QJsonObject out{ { QStringLiteral("id"), note.id },
                     { QStringLiteral("at"), note.at },
                     { QStringLiteral("text"), note.text },
                     { QStringLiteral("seal"), note.seal } };
    if (note.mine) {
        out.insert(QStringLiteral("mine"), true);
        out.insert(QStringLiteral("state"),
                   note.state == ChatNote::State::Delivered ? QStringLiteral("delivered") : QStringLiteral("sent"));
    }
    return out;
}
int bytesOf(const QJsonObject& one)
{
    return static_cast<int>(QJsonDocument(one).toJson(QJsonDocument::Compact).size()) + 1;
}

}  // namespace

Chat::Chat(Wire wire, QObject* parent) : QObject(parent), m_wire(std::move(wire))
{
    for (QTimer* timer : { &m_later, &m_watch, &m_got, &m_saySeen, &m_patience })
        timer->setSingleShot(true);
    m_got.setInterval(kGotAfter);
    m_saySeen.setInterval(kSeenAfter);
    m_patience.setInterval(kPatience);
    connect(&m_later, &QTimer::timeout, this, &Chat::flush);
    connect(&m_watch, &QTimer::timeout, this, &Chat::sendAgain);
    connect(&m_got, &QTimer::timeout, this, &Chat::sayGot);
    connect(&m_patience, &QTimer::timeout, this, [this] { m_catching.clear(); });
    connect(&m_saySeen, &QTimer::timeout, this, [this] {
        const auto seen = std::exchange(m_seen, {});
        if (m_pcs + m_pages > 0)
            for (auto it = seen.cbegin(); it != seen.cend(); ++it)
                say({ { QStringLiteral("t"), QStringLiteral("chat.seen") },
                      { QStringLiteral("with"), it.key() },
                      { QStringLiteral("at"), it.value() } });
    });
}

void Chat::open(const QString& path)
{
    lost();
    m_on = false;
    m_me = QStringLiteral("friends");
    m_quiet.clear();
    m_hidden.clear();
    m_tries.clear();
    m_why.clear();
    m_resent.clear();
    m_book.close();
    if (!path.isEmpty())
        m_on = m_book.open(path) && m_book.number(kOffered) != 0;
    emit stateChanged();
    emit changed({});
}

void Chat::say(const QJsonObject& message, const Account::Callback& then)
{
    if (m_up)
        m_wire.ask(message, then);
}

// ---- the line

void Chat::begin(const QJsonObject& chat)
{
    ++m_round;
    m_sending = false;
    m_catching.clear();
    m_owed.clear();
    m_owedMine.clear();
    if (chat.isEmpty() || !m_book.isOpen()) {
        const bool was = std::exchange(m_on, false);
        m_up = false;
        m_book.setNumber(kOffered, 0);
        if (was)
            emit stateChanged();
        return;
    }
    m_on = true;
    m_up = true;
    m_book.setNumber(kOffered, 1);
    m_me = chat.value(QStringLiteral("me")).toString(QStringLiteral("friends"));
    m_keep = std::clamp(chat.value(QStringLiteral("keep")).toInt(30), 1, 365);
    m_longest = std::clamp(chat.value(QStringLiteral("longest")).toInt(500), 1, 10000);
    m_pcs = chat.value(QStringLiteral("pcs")).toInt();
    m_pages = chat.value(QStringLiteral("pages")).toInt();
    m_quiet.clear();
    for (const auto& one : chat.value(QStringLiteral("quiet")).toArray())
        m_quiet.insert(one.toString());
    // Something may have been said on another PC while this one was away: from the newest that is here on. What is missing
    // stays missing until such a PC is on at the same time, however long that takes.
    if (m_book.number(kGap) == 0)
        m_book.setNumber(kGap, std::max<qint64>({ 1, m_book.newestButFor(0), m_book.number(QStringLiteral("cleared")) }));
    emit stateChanged();
    take(chat.value(QStringLiteral("waiting")).toArray(), chat.value(QStringLiteral("more")).toBool());
    checkKept();
    flush();
    catchUp();
}

void Chat::lost()
{
    ++m_round;
    m_sending = false;
    m_pcs = 0;
    m_pages = 0;
    m_catching.clear();
    m_owed.clear();
    m_owedMine.clear();
    m_seen.clear();
    m_watched.clear();
    for (QTimer* timer : { &m_later, &m_watch, &m_got, &m_saySeen, &m_patience })
        timer->stop();
    if (std::exchange(m_up, false))
        emit stateChanged();
}

void Chat::heard(const QJsonObject& message)
{
    const QString kind = str(message, "t");
    if (!kind.startsWith(QLatin1String("chat")) || !m_book.isOpen())
        return;
    if (kind == QLatin1String("chat.on")) {
        begin(message.value(QStringLiteral("chat")).toObject());
        return;
    }
    if (!m_on)
        return;
    if (kind == QLatin1String("chat")) {
        const ChatNote note = noteOf(message, str(message, "from"), false, ChatNote::State::Delivered);
        if (!sound(note))
            return;
        bool ok = true;
        const bool fresh = m_book.put(note, &ok);
        // Not written down: nobody is told that it arrived, and it comes again.
        if (!ok)
            return;
        owe(note.peer, note.id, false);
        if (fresh) {
            emit changed(note.peer);
            emit arrived(note.peer, { note });
        }
    } else if (kind == QLatin1String("chat.mine")) {
        const ChatNote note = noteOf(message, str(message, "to"), true, ChatNote::State::Kept);
        bool ok = true;
        if (!sound(note))
            return;
        m_book.put(note, &ok);
        // What was written on the website waits for this PC. What another PC sent does not.
        if (ok && message.value(QStringLiteral("waits")).toBool())
            owe(note.peer, note.id, true);
        m_book.setRead(note.peer, note.at);
        emit changed(note.peer);
    } else if (kind == QLatin1String("chat.got")) {
        const QString peer = str(message, "by");
        for (const auto& one : message.value(QStringLiteral("ids")).toArray()) {
            m_watched.remove(one.toString());
            if (const auto note = m_book.find(peer, one.toString()); note && note->mine)
                m_book.setState(peer, note->id, ChatNote::State::Delivered);
        }
        emit changed(peer);
    } else if (kind == QLatin1String("chat.seen")) {
        if (m_book.setRead(str(message, "with"), number(message, "at")))
            emit changed(str(message, "with"));
    } else if (kind == QLatin1String("chat.quiet")) {
        const QString peer = str(message, "with");
        if (message.value(QStringLiteral("on")).toBool())
            m_quiet.insert(peer);
        else
            m_quiet.remove(peer);
        emit changed(peer);
    } else if (kind == QLatin1String("chat.lines")) {
        m_pcs = message.value(QStringLiteral("pcs")).toInt();
        m_pages = message.value(QStringLiteral("pages")).toInt();
        catchUp();
    } else if (kind == QLatin1String("chat.me")) {
        m_me = str(message, "me");
        emit stateChanged();
    } else if (kind == QLatin1String("chat.off")) {
        lost();
        m_on = false;
        m_book.setNumber(kOffered, 0);
        emit stateChanged();
    } else if (kind == QLatin1String("chat.wait")) {
        take(message.value(QStringLiteral("waiting")).toArray(), message.value(QStringLiteral("more")).toBool());
    } else if (kind == QLatin1String("chat.ask")) {
        give(message);
    } else if (kind == QLatin1String("chat.give")) {
        given(message);
    }
}

// What waited for this PC, a page of it. It is written down in one go, and only then is Portal told that it can let go.
void Chat::take(const QJsonArray& waiting, bool more)
{
    if (waiting.isEmpty())
        return;
    QList<ChatNote> notes;
    QHash<QString, qint64> seen;
    for (const auto& value : waiting) {
        const QJsonObject one = value.toObject();
        const bool mine = one.value(QStringLiteral("mine")).toBool();
        const ChatNote note = noteOf(one, str(one, "with"), mine, mine ? ChatNote::State::Kept : ChatNote::State::Delivered);
        if (!sound(note))
            continue;
        notes.append(note);
        if (mine || one.value(QStringLiteral("seen")).toBool())
            seen[note.peer] = std::max(seen.value(note.peer), note.at);
    }
    QList<ChatNote> fresh;
    if (notes.isEmpty() || !m_book.putAll(notes, &fresh))
        return;
    for (auto it = seen.cbegin(); it != seen.cend(); ++it)
        m_book.setRead(it.key(), it.value());
    for (const ChatNote& note : std::as_const(notes))
        (note.mine ? m_owedMine : m_owed)[note.peer].append(note.id);
    if (more) {
        // The next page comes with the answer to the last of these.
        const auto theirs = std::exchange(m_owed, {});
        const auto own = std::exchange(m_owedMine, {});
        QList<QJsonObject> all;
        for (const auto* list : { &theirs, &own })
            for (auto it = list->cbegin(); it != list->cend(); ++it) {
                QJsonObject got{ { QStringLiteral("t"), QStringLiteral("chat.got") },
                                 { QStringLiteral("with"), it.key() },
                                 { QStringLiteral("ids"), QJsonArray::fromStringList(it.value()) } };
                if (list == &own)
                    got.insert(QStringLiteral("mine"), true);
                all.append(got);
            }
        all.last().insert(QStringLiteral("more"), true);
        for (const QJsonObject& got : std::as_const(all))
            say(got);
    } else {
        sayGot();
    }
    QHash<QString, QList<ChatNote>> news;
    for (const ChatNote& note : std::as_const(fresh))
        if (!note.mine && note.at > m_book.read(note.peer))
            news[note.peer].append(note);
    emit changed({});
    for (auto it = news.cbegin(); it != news.cend(); ++it)
        emit arrived(it.key(), it.value());
}

void Chat::owe(const QString& peer, const QString& id, bool mine)
{
    QStringList& list = (mine ? m_owedMine : m_owed)[peer];
    if (!list.contains(id))
        list.append(id);
    if (list.size() >= kGotAtOnce)
        sayGot();
    else if (!m_got.isActive())
        m_got.start();
}

void Chat::sayGot()
{
    m_got.stop();
    const auto theirs = std::exchange(m_owed, {});
    const auto own = std::exchange(m_owedMine, {});
    for (auto it = theirs.cbegin(); it != theirs.cend(); ++it)
        say({ { QStringLiteral("t"), QStringLiteral("chat.got") },
              { QStringLiteral("with"), it.key() },
              { QStringLiteral("ids"), QJsonArray::fromStringList(it.value()) } });
    for (auto it = own.cbegin(); it != own.cend(); ++it)
        say({ { QStringLiteral("t"), QStringLiteral("chat.got") },
              { QStringLiteral("with"), it.key() },
              { QStringLiteral("ids"), QJsonArray::fromStringList(it.value()) },
              { QStringLiteral("mine"), true } });
}

// ---- writing

QString Chat::tidy(const QString& text)
{
    QString out = text;
    out.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    out.replace(QChar(0x2028), QLatin1Char('\n')).replace(QChar(0x2029), QLatin1Char('\n'));
    static const QRegularExpression ends(QStringLiteral("[^\\S\\n]+$"), QRegularExpression::MultilineOption);
    static const QRegularExpression many(QStringLiteral("\\n{3,}"));
    out.replace(ends, QString()).replace(many, QStringLiteral("\n\n"));
    out = out.trimmed();
    // Joiners and marks alone are nothing anybody can read. The service looks once more, and takes out what turns text around.
    static const QRegularExpression something(QStringLiteral("[^\\s\\p{C}\\p{M}]"), QRegularExpression::UseUnicodePropertiesOption);
    return something.match(out).hasMatch() ? out : QString();
}

int Chat::lengthOf(const QString& text)
{
    return static_cast<int>(text.toUcs4().size());
}

QString Chat::write(const QString& peer, const QString& text)
{
    const QString words = tidy(text);
    if (words.isEmpty() || !m_on)
        return {};
    const ChatNote note{ peer, makeId(), now(), true, ChatNote::State::Sending, words, {} };
    bool ok = true;
    m_book.put(note, &ok);
    if (!ok)
        return {};
    // Whoever answers has read what was there.
    look(peer);
    emit changed(peer);
    flush();
    return note.id;
}

void Chat::again(const QString& peer, const QString& id)
{
    const auto note = m_book.find(peer, id);
    if (!note || note->state != ChatNote::State::Failed)
        return;
    m_why.remove(id);
    m_tries.remove(id);
    m_book.setState(peer, id, ChatNote::State::Sending);
    emit changed(peer);
    flush();
}

void Chat::drop(const QString& peer, const QString& id)
{
    m_why.remove(id);
    m_book.drop(peer, id);
    emit changed(peer);
}

void Chat::fail(const ChatNote& note, const QString& code)
{
    m_tries.remove(note.id);
    m_why.insert(note.id, code);
    m_book.setState(note.peer, note.id, ChatNote::State::Failed);
    emit changed(note.peer);
}

// One after another, so that they arrive in the order they were written.
void Chat::flush()
{
    if (!m_up || m_sending || m_later.isActive())
        return;
    sendNext();
}

void Chat::sendNext()
{
    const QList<ChatNote> all = m_book.own(ChatNote::State::Sending);
    if (all.isEmpty())
        return;
    const ChatNote note = all.constFirst();
    m_sending = true;
    say({ { QStringLiteral("t"), QStringLiteral("chat.say") },
          { QStringLiteral("to"), note.peer },
          { QStringLiteral("id"), note.id },
          { QStringLiteral("text"), note.text } },
        [this, note, round = m_round](const Reply& reply) {
            // The line went: it is sent once it is back, with the same id.
            if (round != m_round)
                return;
            m_sending = false;
            if (reply.ok) {
                const bool kept = reply.body.value(QStringLiteral("kept")).toBool();
                const QString words = str(reply.body, "text");
                m_tries.remove(note.id);
                m_book.sent(note.peer, note.id, number(reply.body, "at"), str(reply.body, "seal"), words.isEmpty() ? note.text : words,
                            kept ? ChatNote::State::Kept : ChatNote::State::Passed);
                if (!kept)
                    watch(note.id);
                emit changed(note.peer);
            } else if (reply.error == QLatin1String("offline")) {
                return;
            } else if (reply.error == QLatin1String("slow_down") && reply.retryAfter > 0 && reply.retryAfter <= kSoon) {
                m_later.start(reply.retryAfter * 1000 + 200);
                return;
            } else if ((reply.error == QLatin1String("timeout") || reply.error == QLatin1String("server")) && ++m_tries[note.id] < kTries) {
                m_later.start(2000 * m_tries.value(note.id));
                return;
            } else {
                fail(note, reply.error);
            }
            flush();
        });
}

void Chat::watch(const QString& id)
{
    m_watched.insert(id, now() + kUnheard);
    if (!m_watch.isActive())
        m_watch.start(static_cast<int>(kUnheard) + 100);
}

// Passed on, and the friend's launcher never said it has it. Portal gives it back its time and keeps it until they are back.
void Chat::sendAgain()
{
    qint64 next = 0;
    for (const ChatNote& note : m_book.own(ChatNote::State::Passed)) {
        const qint64 due = m_watched.value(note.id);
        if (due > now()) {
            next = next == 0 ? due : std::min(next, due);
            continue;
        }
        m_watched.remove(note.id);
        if (m_resent.contains(note.id))
            continue;
        m_resent.insert(note.id);
        say({ { QStringLiteral("t"), QStringLiteral("chat.say") },
              { QStringLiteral("to"), note.peer },
              { QStringLiteral("id"), note.id },
              { QStringLiteral("text"), note.text },
              { QStringLiteral("at"), note.at },
              { QStringLiteral("seal"), note.seal } },
            [this, note](const Reply& reply) {
                const auto there = m_book.find(note.peer, note.id);
                if (!there || there->state != ChatNote::State::Passed)
                    return;
                if (reply.ok) {
                    m_book.setState(note.peer, note.id, ChatNote::State::Kept);
                } else if (reply.error == QLatin1String("offline") || reply.error == QLatin1String("timeout") ||
                           reply.error == QLatin1String("slow_down") || reply.error == QLatin1String("server")) {
                    // Once more a little later, or when the line is back.
                    m_resent.remove(note.id);
                    if (m_up)
                        watch(note.id);
                    return;
                } else {
                    // No friend any more, or they switched messages off in that minute.
                    m_book.setState(note.peer, note.id, ChatNote::State::Unsure);
                }
                emit changed(note.peer);
            });
    }
    if (next > 0)
        m_watch.start(static_cast<int>(std::clamp<qint64>(next - now() + 100, 100, kUnheard)));
}

// Back on the line: what Portal kept for friends may have been taken meanwhile, and what was only passed on may be lost.
void Chat::checkKept()
{
    m_resent.clear();
    if (!m_book.own(ChatNote::State::Passed).isEmpty())
        m_watch.start(3000);
    QHash<QString, QStringList> kept;
    const QList<ChatNote> all = m_book.own(ChatNote::State::Kept);
    for (auto it = all.crbegin(); it != all.crend(); ++it) {
        QStringList& ids = kept[it->peer];
        if (ids.size() < kIds)
            ids.append(it->id);
    }
    for (auto it = kept.cbegin(); it != kept.cend(); ++it)
        say({ { QStringLiteral("t"), QStringLiteral("chat.check") },
              { QStringLiteral("to"), it.key() },
              { QStringLiteral("ids"), QJsonArray::fromStringList(it.value()) } },
            [this, peer = it.key(), ids = it.value()](const Reply& reply) {
                if (!reply.ok)
                    return;
                QSet<QString> waiting;
                for (const auto& one : reply.body.value(QStringLiteral("waiting")).toArray())
                    waiting.insert(one.toString());
                bool any = false;
                for (const QString& id : ids) {
                    const auto note = m_book.find(peer, id);
                    if (!note || note->state != ChatNote::State::Kept)
                        continue;
                    // Portal lets go of a message after so many days, and then it cannot say who had it.
                    const bool old = note->at < now() - m_keep * kDay;
                    if (waiting.contains(id) && !old)
                        continue;
                    m_book.setState(peer, id, old ? ChatNote::State::Unsure : ChatNote::State::Delivered);
                    any = true;
                }
                if (any)
                    emit changed(peer);
            });
}

// ---- reading

int Chat::unread() const
{
    int all = 0;
    for (const ChatTalk& talk : m_book.talks())
        if (!m_quiet.contains(talk.peer) && !m_hidden.contains(talk.peer))
            all += talk.unread;
    return all;
}

void Chat::setHidden(const QSet<QString>& peers)
{
    if (m_hidden == peers)
        return;
    m_hidden = peers;
    emit changed({});
}

void Chat::look(const QString& peer)
{
    const qint64 newest = m_book.newest(peer);
    if (!m_book.setRead(peer, newest))
        return;
    if (m_up && m_pcs + m_pages > 0) {
        m_seen.insert(peer, newest);
        if (!m_saySeen.isActive())
            m_saySeen.start();
    }
    emit changed(peer);
}

void Chat::mute(const QString& peer, bool on, const Account::Callback& then)
{
    m_wire.ask({ { QStringLiteral("t"), QStringLiteral("chat.mute") }, { QStringLiteral("with"), peer }, { QStringLiteral("on"), on } },
               [this, peer, on, then](const Reply& reply) {
                   if (reply.ok) {
                       if (on)
                           m_quiet.insert(peer);
                       else
                           m_quiet.remove(peer);
                       emit changed(peer);
                   }
                   if (then)
                       then(reply);
               });
}

void Chat::clear(const QString& peer)
{
    m_book.clear(peer);
    emit changed(peer);
}

void Chat::clearAll()
{
    m_book.clearAll();
    emit changed({});
}

// ---- the player's other PCs and pages

// Another PC of the player's is on: it has what was said while this one was away.
void Chat::catchUp()
{
    const qint64 gap = m_book.number(kGap);
    if (!m_up || m_pcs <= 0 || gap == 0 || !m_catching.isEmpty())
        return;
    m_catching = QStringLiteral("pc-%1").arg(++m_asked);
    m_patience.start();
    say({ { QStringLiteral("t"), QStringLiteral("chat.ask") },
          { QStringLiteral("since"), gap > 1 ? gap : 0 },
          { QStringLiteral("key"), m_catching } },
        [this, key = m_catching](const Reply& reply) {
            if (!reply.ok && m_catching == key)
                m_catching.clear();
        });
}

void Chat::given(const QJsonObject& answer)
{
    if (m_catching.isEmpty() || str(answer, "key") != m_catching)
        return;
    m_catching.clear();
    m_patience.stop();
    QList<ChatNote> notes;
    qint64 last = 0;
    for (const auto& value : answer.value(QStringLiteral("messages")).toArray()) {
        const QJsonObject one = value.toObject();
        const bool mine = one.value(QStringLiteral("mine")).toBool();
        const ChatNote note =
            noteOf(one, str(one, "with"), mine,
                   mine && str(one, "state") != QLatin1String("delivered") ? ChatNote::State::Kept : ChatNote::State::Delivered);
        if (!sound(note))
            continue;
        notes.append(note);
        last = std::max(last, note.at);
    }
    if (!notes.isEmpty() && !m_book.putAll(notes))
        return;
    const QJsonObject reads = answer.value(QStringLiteral("reads")).toObject();
    for (auto it = reads.begin(); it != reads.end(); ++it)
        if (isPerson(it.key()))
            m_book.setRead(it.key(), static_cast<qint64>(it.value().toDouble()));
    const bool more = answer.value(QStringLiteral("more")).toBool() && last > m_book.number(kGap);
    m_book.setNumber(kGap, more ? last : 0);
    if (!notes.isEmpty() || !reads.isEmpty())
        emit changed({});
    if (more)
        catchUp();
}

void Chat::give(const QJsonObject& asked)
{
    QJsonObject out{ { QStringLiteral("t"), QStringLiteral("chat.give") }, { QStringLiteral("for"), str(asked, "for") } };
    if (asked.contains(QStringLiteral("key")))
        out.insert(QStringLiteral("key"), str(asked, "key"));
    if (asked.value(QStringLiteral("page")).toBool() && !m_showsPages) {
        out.insert(QStringLiteral("off"), true);
        say(out);
        return;
    }
    QJsonArray list;
    int room = kRoom;
    const auto fits = [&](const QJsonObject& one) {
        room -= bytesOf(one);
        if (room < 0)
            return false;
        list.append(one);
        return true;
    };
    const QString with = str(asked, "with");
    if (!with.isEmpty()) {
        const QList<ChatNote> page =
            m_hidden.contains(with) ? QList<ChatNote>() : m_book.page(with, kPage + 1, std::max<qint64>(0, number(asked, "before")));
        bool more = false;
        int n = 0;
        for (const ChatNote& note : page) {
            // What Portal has not got yet is nobody else's to show.
            if (note.state == ChatNote::State::Sending || note.state == ChatNote::State::Failed)
                continue;
            if (n == kPage || !fits(asJson(note))) {
                more = true;
                break;
            }
            ++n;
        }
        out.insert(QStringLiteral("messages"), list);
        if (more)
            out.insert(QStringLiteral("more"), true);
    } else if (asked.contains(QStringLiteral("since"))) {
        qint64 since = number(asked, "since");
        if (since <= 0)
            since = std::max<qint64>(0, m_book.newestButFor(kBroughtOver));
        const QList<ChatNote> page = m_book.after(since, kGapPage + 1);
        QJsonObject reads;
        int n = 0;
        bool more = false;
        for (const ChatNote& note : page) {
            QJsonObject one = asJson(note);
            one.insert(QStringLiteral("with"), note.peer);
            if (n == kGapPage || !fits(one)) {
                more = true;
                break;
            }
            ++n;
            reads.insert(note.peer, m_book.read(note.peer));
        }
        out.insert(QStringLiteral("messages"), list);
        out.insert(QStringLiteral("reads"), reads);
        if (more)
            out.insert(QStringLiteral("more"), true);
    } else {
        for (const ChatTalk& talk : m_book.talks()) {
            if (m_hidden.contains(talk.peer) || list.size() >= 100)
                continue;
            ChatNote last = talk.last;
            if (last.state == ChatNote::State::Sending || last.state == ChatNote::State::Failed) {
                const QList<ChatNote> sent = m_book.page(talk.peer, 1, std::numeric_limits<qint64>::max());
                if (sent.isEmpty())
                    continue;
                last = sent.constFirst();
            }
            QJsonObject one{ { QStringLiteral("with"), talk.peer },
                             { QStringLiteral("at"), last.at },
                             { QStringLiteral("text"), last.text.left(200) },
                             { QStringLiteral("unread"), talk.unread } };
            if (last.mine)
                one.insert(QStringLiteral("mine"), true);
            if (!fits(one))
                break;
        }
        out.insert(QStringLiteral("chats"), list);
    }
    say(out);
}

QJsonObject chatReport(const QString& about, const QString& why, const QList<ChatNote>& notes)
{
    QJsonArray said;
    const ChatNote* newest = nullptr;
    for (const ChatNote& note : notes) {
        QJsonObject copy{ { QStringLiteral("id"), note.id }, { QStringLiteral("at"), note.at }, { QStringLiteral("text"), note.text }, { QStringLiteral("seal"), note.seal } };
        if (note.mine)
            copy.insert(QStringLiteral("mine"), true);
        else if (!newest || note.at > newest->at)
            newest = &note;
        said.append(copy);
    }
    return { { QStringLiteral("about"), about }, { QStringLiteral("why"), why }, { QStringLiteral("item"), newest ? newest->id : QString() }, { QStringLiteral("messages"), said } };
}

}  // namespace PortalAccount
