// SPDX-License-Identifier: GPL-3.0-only
#include "Shelf.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QStorageInfo>
#include <QThread>
#include <QtConcurrent>

#include <algorithm>
#include <exception>
#include <optional>
#include <utility>

#include "KeptFile.h"
#include "SharedWorld.h"
#include "worldkeep/KeepTalk.h"

Q_LOGGING_CATEGORY(shelfLog, "portal.shelf")

namespace PortalAccount {

using WorldKeep::Pack;

namespace {

// Left free in the player's account: one that is full stops their mail.
constexpr qint64 kSpareThere = 2LL * 1024 * 1024 * 1024;
constexpr qint64 kPart = 32 * GoogleDrive::kPart;
// While a game runs: a small part every two seconds.
constexpr qint64 kGentlePart = 4 * GoogleDrive::kPart;
constexpr int kGentleWait = 2000;
constexpr qint64 kStretch = 4 * 1024 * 1024;
constexpr int kAtOnce = 3;
// Whoever is fetching the save before has this long to come to the end.
constexpr qint64 kGrace = 24LL * 60 * 60 * 1000;
constexpr int kCovers = 2;
// A virus scanner can have a note open while Portal starts. So long it is asked for again.
constexpr int kLoads = 10;
constexpr int kLoadAgain = 4000;
constexpr qint64 kHour = 60LL * 60 * 1000;
// More than this lying there for nothing is worth putting the world up anew.
constexpr qint64 kWaste = 256LL * 1024 * 1024;
const QString kFolderName = QStringLiteral("Portal shared worlds");

qint64 nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}
QString hex(const QByteArray& bytes)
{
    return QString::fromLatin1(bytes.toHex());
}
QByteArray unhex(const QJsonValue& value)
{
    return QByteArray::fromHex(value.toString().toLatin1());
}
QStringList texts(const QJsonValue& value)
{
    QStringList out;
    for (const auto& one : value.toArray())
        out.append(one.toString());
    return out;
}
qint64 sumOf(const QList<Pack>& packs)
{
    qint64 out = 0;
    for (const Pack& one : packs)
        out += one.bytes();
    return out;
}
bool lacksAny(const QStringList& people, const QStringList& now)
{
    return std::any_of(people.cbegin(), people.cend(), [&](const QString& one) { return !now.contains(one); });
}
// A name that says nothing to whoever finds the file by its link, and enough to its owner in this folder.
QString fileName(const QString& kind)
{
    return kind + QLatin1Char(' ') + hex(WorldKeep::freshKey().first(6)) + QStringLiteral(".portal");
}

}  // namespace

// ---------------------------------------------------------------------------
// What is written down

QJsonObject Shelf::Book::json() const
{
    QJsonArray packed;
    for (const Pack& one : packs)
        packed.append(one.json());
    QJsonArray under;
    for (const Going& one : going) {
        QJsonObject json = one.pack.json();
        json.insert(QStringLiteral("session"), one.session);
        json.insert(QStringLiteral("sum"), hex(one.sum));
        under.append(json);
    }
    QJsonArray covered;
    for (const Covered& one : covers)
        covered.append(QJsonObject{ { QStringLiteral("mark"), hex(one.mark) },
                                    { QStringLiteral("number"), one.number },
                                    { QStringLiteral("id"), one.id },
                                    { QStringLiteral("resource"), one.resource },
                                    { QStringLiteral("packs"), QJsonArray::fromStringList(one.packs) },
                                    { QStringLiteral("people"), QJsonArray::fromStringList(one.people) },
                                    { QStringLiteral("told"), one.told },
                                    { QStringLiteral("gone"), one.gone },
                                    { QStringLiteral("at"), static_cast<double>(one.at) } });
    QJsonArray gone;
    for (const Trash& one : trash)
        gone.append(QJsonObject{ { QStringLiteral("id"), one.id }, { QStringLiteral("after"), static_cast<double>(one.after) } });
    QJsonArray wishes;
    for (const Wish& one : others)
        wishes.append(QJsonObject{ { QStringLiteral("in"), one.instance }, { QStringLiteral("asked"), one.asked } });
    return { { QStringLiteral("format"), 1 },          { QStringLiteral("account"), account }, { QStringLiteral("packs"), packed },
             { QStringLiteral("going"), under },       { QStringLiteral("covers"), covered },  { QStringLiteral("trash"), gone },
             { QStringLiteral("keyFile"), keyFile },
             { QStringLiteral("address"), address },
             { QStringLiteral("name"), about.name },
             { QStringLiteral("game"), about.game },
             { QStringLiteral("instance"), about.instance },
             { QStringLiteral("since"), static_cast<double>(since) },
             { QStringLiteral("ends"), static_cast<double>(ends) },
             { QStringLiteral("sure"), sure },
             { QStringLiteral("atLeast"), static_cast<double>(atLeast) },
             { QStringLiteral("own"), own },
             { QStringLiteral("ownNumber"), ownNumber },
             { QStringLiteral("ownMark"), hex(ownMark) },
             { QStringLiteral("ownAt"), static_cast<double>(ownAt) },
             { QStringLiteral("wantedIn"), wish.instance },
             { QStringLiteral("wanted"), wish.asked },
             { QStringLiteral("alsoWanted"), wishes } };
}

Shelf::Book Shelf::Book::read(const QJsonObject& json)
{
    Book out;
    out.account = json.value(QStringLiteral("account")).toString();
    out.keyFile = json.value(QStringLiteral("keyFile")).toString();
    out.address = json.value(QStringLiteral("address")).toString();
    out.about = { json.value(QStringLiteral("name")).toString(), json.value(QStringLiteral("game")).toObject(), json.value(QStringLiteral("instance")).toString() };
    out.since = static_cast<qint64>(json.value(QStringLiteral("since")).toDouble());
    out.ends = static_cast<qint64>(json.value(QStringLiteral("ends")).toDouble());
    out.sure = json.value(QStringLiteral("sure")).toBool();
    out.atLeast = static_cast<qint64>(json.value(QStringLiteral("atLeast")).toDouble());
    out.own = json.value(QStringLiteral("own")).toString();
    out.ownNumber = json.value(QStringLiteral("ownNumber")).toInt();
    out.ownMark = unhex(json.value(QStringLiteral("ownMark")));
    out.ownAt = static_cast<qint64>(json.value(QStringLiteral("ownAt")).toDouble());
    out.wish = { json.value(QStringLiteral("wantedIn")).toString(), json.value(QStringLiteral("wanted")).toString() };
    for (const auto& value : json.value(QStringLiteral("alsoWanted")).toArray())
        out.others.append(Wish{ value.toObject().value(QStringLiteral("in")).toString(), value.toObject().value(QStringLiteral("asked")).toString() });
    for (const auto& one : json.value(QStringLiteral("packs")).toArray()) {
        if (const auto pack = Pack::read(one.toObject()); pack && !pack->id.isEmpty())
            out.packs.append(*pack);
    }
    for (const auto& value : json.value(QStringLiteral("going")).toArray()) {
        const QJsonObject one = value.toObject();
        if (const auto pack = Pack::read(one))
            out.going.append({ *pack, one.value(QStringLiteral("session")).toString(), unhex(one.value(QStringLiteral("sum"))) });
    }
    for (const auto& value : json.value(QStringLiteral("covers")).toArray()) {
        const QJsonObject one = value.toObject();
        out.covers.append({ unhex(one.value(QStringLiteral("mark"))), one.value(QStringLiteral("number")).toInt(), one.value(QStringLiteral("id")).toString(),
                            one.value(QStringLiteral("resource")).toString(), texts(one.value(QStringLiteral("packs"))), texts(one.value(QStringLiteral("people"))), one.value(QStringLiteral("told")).toBool(),
                            one.value(QStringLiteral("gone")).toBool(), static_cast<qint64>(one.value(QStringLiteral("at")).toDouble()) });
    }
    for (const auto& value : json.value(QStringLiteral("trash")).toArray())
        out.trash.append({ value.toObject().value(QStringLiteral("id")).toString(), static_cast<qint64>(value.toObject().value(QStringLiteral("after")).toDouble()) });
    return out;
}

bool Shelf::Book::uses(const QString& id) const
{
    return keyFile == id || std::any_of(packs.cbegin(), packs.cend(), [&id](const Pack& one) { return one.id == id; })
           || std::any_of(covers.cbegin(), covers.cend(), [&id](const Covered& one) { return one.id == id; });
}

Shelf::Shelf(GoogleDrive* drive, QObject* parent) : QObject(parent), m_drive(drive), m_stop(std::make_shared<std::atomic_bool>(false))
{
    m_pool.setMaxThreadCount(1);
    m_pool.setThreadPriority(QThread::LowPriority);
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, &Shelf::next);
    connect(drive, &GoogleDrive::changed, this, [this] {
        if (m_drive->connected() && m_folderOf == m_drive->accountId())
            return;
        // Another account, or none: what was going on belongs to the one before.
        m_run.reset();
        m_folder.clear();
        m_folderOf = m_drive->connected() ? m_drive->accountId() : QString();
        for (World& one : m_worlds) {
            one.is = Is::Nothing;
            one.notBefore = 0;
            one.failures = 0;
            one.looked = false;
        }
        // What this account says about a file of the one before means nothing.
        for (const auto& get : std::as_const(m_gets))
            get->fetch.own = false;
        emit changed({});
        soon();
    });
    m_folderOf = drive->connected() ? drive->accountId() : QString();
}

Shelf::~Shelf()
{
    stop();
}

void Shelf::stop()
{
    if (m_stop->exchange(true))
        return;
    m_again.stop();
    m_run.reset();
    m_gets.clear();
    // What is written down is written to the end.
    m_pool.waitForDone();
}

template <typename Work, typename Then>
void Shelf::work(QObject* ctx, Work job, Then then)
{
    using Out = std::invoke_result_t<Work>;
    auto* watcher = new QFutureWatcher<std::optional<Out>>(ctx);
    connect(watcher, &QFutureWatcherBase::finished, ctx, [this, ctx, watcher, then] {
        watcher->deleteLater();
        if (!watcher->future().isValid() || watcher->future().resultCount() == 0)
            return;
        if (auto out = watcher->future().takeResult())
            then(std::move(*out));
        else
            broke(ctx);
    });
    watcher->setFuture(QtConcurrent::run(&m_pool, [job = std::move(job)]() mutable -> std::optional<Out> {
        try {
            return job();
        } catch (const std::exception& why) {
            qCWarning(shelfLog) << "a job did not end:" << why.what();
            return std::nullopt;
        }
    }));
}

// There was no room for it in memory, say. Whoever waits for it hears that it came to nothing.
void Shelf::broke(QObject* ctx)
{
    if (m_run && m_run->ctx == ctx)
        return failed(Answer{ .trouble = Trouble::Away });
    for (auto it = m_gets.cbegin(); it != m_gets.cend(); ++it) {
        if (it.value() && it.value()->ctx == ctx)
            return placeFailed(QString(it.key()), Fail::Broken);
    }
}

void Shelf::open(const QString& notes, const QString& device)
{
    const int round = ++m_round;
    m_run.reset();
    m_gets.clear();
    m_worlds.clear();
    m_refused.clear();
    m_ready = false;
    m_notes = notes;
    m_device = device;
    m_loads = 0;
    if (!notes.isEmpty())
        load(round);
}

void Shelf::load(int round)
{
    struct Out {
        QHash<QString, World> worlds;
        bool held = false;
    };
    work(
        this,
        [notes = m_notes] {
            Out all;
            QHash<QString, World>& out = all.worlds;
            const auto keys = QDir(notes).entryInfoList({ QStringLiteral("*.key") }, QDir::Files);
            for (const QFileInfo& file : keys) {
                KeptFile::State state = KeptFile::State::NotRead;
                if (const auto bytes = KeptFile::bytesOf(file.filePath(), &state); bytes && isWorldId(file.completeBaseName()))
                    out[file.completeBaseName()].key = QByteArray::fromHex(*bytes);
                all.held = all.held || state == KeptFile::State::Unreadable;
            }
            const auto books = QDir(notes).entryInfoList({ QStringLiteral("*.shelf") }, QDir::Files);
            for (const QFileInfo& file : books) {
                KeptFile::State state = KeptFile::State::NotRead;
                const QString world = file.fileName().section(QLatin1Char('.'), 0, 0);
                const auto bytes = KeptFile::bytesOf(file.filePath(), &state);
                Book book = bytes ? Book::read(QJsonDocument::fromJson(*bytes).object()) : Book();
                if (!book.wish.isEmpty())
                    book.known.append(book.wish.asked);
                all.held = all.held || state == KeptFile::State::Unreadable;
                if (isWorldId(world) && !book.account.isEmpty()) {
                    World& one = out[world];
                    one.books.insert(book.account, book);
                    one.left = one.left || book.ends > 0;
                }
            }
            return all;
        },
        [this, round](Out all) {
            if (round != m_round)
                return;
            // Taken for a world with nothing in the Drive, its note would be written over, and the way back with it.
            if (all.held && ++m_loads < kLoads) {
                QTimer::singleShot(kLoadAgain, this, [this, round] {
                    if (round == m_round && !m_stop->load())
                        load(round);
                });
                return;
            }
            m_worlds = std::move(all.worlds);
            m_ready = true;
            emit changed({});
            soon();
        });
}

Shelf::Book& Shelf::book(const QString& world)
{
    Book& out = of(world).books[m_drive->accountId()];
    out.account = m_drive->accountId();
    out.address = m_drive->address();
    return out;
}
const Shelf::Book* Shelf::bookNow(const QString& world) const
{
    const auto it = m_worlds.constFind(world);
    if (it == m_worlds.cend())
        return nullptr;
    const auto at = it->books.constFind(m_drive->accountId());
    return at == it->books.cend() ? nullptr : &*at;
}

void Shelf::write(const QString& world)
{
    book(world);
    write(world, m_drive->accountId());
}

// The account is part of the name, and says nothing about it.
QString Shelf::noteOf(const QString& world, const QString& account) const
{
    return m_notes + QLatin1Char('/') + world + QLatin1Char('.') + hex(QCryptographicHash::hash(account.toUtf8(), QCryptographicHash::Sha256).first(6)) + QStringLiteral(".shelf");
}

void Shelf::write(const QString& world, const QString& account)
{
    const Book now = of(world).books.value(account);
    if (now.account.isEmpty())
        return;
    const QString path = noteOf(world, now.account);
    if (now.empty())
        of(world).books.remove(now.account);
    m_pool.start([path, book = now]() mutable {
        if (book.empty()) {
            QFile::remove(path);
            return;
        }
        // Another Portal on this PC can want it back as well. That is only for that one to take away.
        KeptFile::State state = KeptFile::State::NotRead;
        if (const auto bytes = KeptFile::bytesOf(path, &state)) {
            const Book there = Book::read(QJsonDocument::fromJson(*bytes).object());
            book.others = there.others;
            book.others.prepend(there.wish);
            book.others.removeIf([&book](const Wish& one) { return one.isEmpty() || book.known.contains(one.asked); });
            if (book.wish.isEmpty() && !book.others.isEmpty())
                book.wish = book.others.takeFirst();
        }
        QDir().mkpath(QFileInfo(path).path());
        if (const QString problem = KeptFile::save(path, QJsonDocument(book.json()).toJson(QJsonDocument::Compact)); !problem.isEmpty())
            qCWarning(shelfLog) << "note:" << problem;
    });
}

// ---------------------------------------------------------------------------
// The key

QByteArray Shelf::key(const QString& world) const
{
    const auto it = m_worlds.constFind(world);
    return it == m_worlds.cend() ? QByteArray() : it->key;
}

void Shelf::setKey(const QString& world, const QByteArray& key)
{
    if (key.size() != WorldKeep::kKey || m_notes.isEmpty() || of(world).key == key)
        return;
    if (!std::exchange(of(world).key, key).isEmpty() && m_drive->connected() && bookNow(world)) {
        // What was sealed with the one before opens for nobody any more. The packs have keys of their own and stay.
        Book& now = book(world);
        for (const Covered& one : std::as_const(now.covers))
            now.trash.append({ one.id, 0 });
        now.covers.clear();
        if (!now.keyFile.isEmpty())
            now.trash.append({ std::exchange(now.keyFile, {}), 0 });
        write(world);
    }
    if (m_run && m_run->world == world)
        m_run.reset();
    m_pool.start([path = m_notes + QLatin1Char('/') + world + QStringLiteral(".key"), key] {
        QDir().mkpath(QFileInfo(path).path());
        if (const QString problem = KeptFile::save(path, key.toHex()); !problem.isEmpty())
            qCWarning(shelfLog) << "key:" << problem;
    });
    emit changed(world);
    soon();
}

void Shelf::lookForKey(const QString& world, const QByteArray& print, const std::function<void(Found)>& then)
{
    if (!m_drive->connected())
        return then(Found::Later);
    const int round = m_round;
    m_drive->list(this, { { QStringLiteral("portal"), QStringLiteral("key") }, { QStringLiteral("world"), world } }, [this, world, print, then, round](const Answer& answer) {
        if (round != m_round)
            return;
        if (!answer.ok())
            return then(Found::Later);
        const auto ids = std::make_shared<QStringList>();
        for (const auto& one : answer.json.value(QStringLiteral("files")).toArray())
            ids->append(one.toObject().value(QStringLiteral("id")).toString());
        // There can be an old one beside the right one.
        const auto step = std::make_shared<std::function<void()>>();
        *step = [this, world, print, then, ids, round, weak = std::weak_ptr<std::function<void()>>(step)] {
            const auto again = weak.lock();
            if (ids->isEmpty())
                return then(Found::No);
            m_drive->readOwn(this, ids->takeFirst(), 0, 0, 4096, [this, world, print, then, round, again](const Answer& file) {
                if (round != m_round)
                    return;
                if (!file.ok() && file.trouble != Trouble::Gone)
                    return then(Found::Later);
                const QByteArray key = QByteArray::fromBase64(QJsonDocument::fromJson(file.bytes).object().value(QStringLiteral("key")).toString().toLatin1());
                if (key.size() != WorldKeep::kKey || WorldKeep::printOf(key) != print)
                    return (*again)();
                setKey(world, key);
                then(Found::Yes);
            });
        };
        (*step)();
    });
}

// ---------------------------------------------------------------------------
// Putting one up

void Shelf::put(const Job& job)
{
    if (!m_ready || !m_drive->connected() || key(job.world).isEmpty())
        return;
    stay(job.world);
    if (holds(job.world, job.save.mark, job.people)) {
        // Whoever came in since may ask for it from now on.
        Covered& cover = book(job.world).covers.first();
        if (lacksAny(job.people, cover.people)) {
            cover.people = job.people;
            write(job.world);
        }
        return;
    }
    World& world = of(job.world);
    world.left = false;
    if (world.job && world.job->save.mark == job.save.mark && world.job->people == job.people)
        return;
    world.job = job;
    // An older save on its way up is not needed any more. What went up of it stays, as most of it is in this one too.
    if (m_run && m_run->world == job.world)
        m_run.reset();
    world.notBefore = 0;
    soon();
}

bool Shelf::holds(const QString& world, const QByteArray& mark, const QStringList& people) const
{
    const Book* book = bookNow(world);
    return book && !book->covers.isEmpty() && !book->covers.constFirst().gone && book->covers.constFirst().mark == mark && !lacksAny(book->covers.constFirst().people, people);
}

bool Shelf::covers(const QString& world, const QByteArray& mark) const
{
    const Book* book = bookNow(world);
    return book && !book->covers.isEmpty() && !book->covers.constFirst().gone && book->covers.constFirst().mark == mark;
}
bool Shelf::knows(const QString& world, const QByteArray& mark) const
{
    return covers(world, mark) && bookNow(world)->covers.constFirst().told;
}

QString Shelf::placeOf(const QString& world, const QByteArray& mark) const
{
    const Book* book = bookNow(world);
    if (!book || !m_drive->connected() || book->covers.isEmpty() || book->covers.constFirst().gone || book->covers.constFirst().mark != mark || key(world).isEmpty())
        return {};
    return WorldKeep::writePlace(key(world), world, mark, { book->covers.constFirst().id, book->covers.constFirst().resource });
}

void Shelf::told(const QString& world, const QByteArray& mark)
{
    if (!bookNow(world) || book(world).covers.isEmpty() || book(world).covers.constFirst().mark != mark)
        return;
    Book& now = book(world);
    // Somebody who knew of the older ones is not in it any more.
    const bool moved = std::any_of(now.covers.cbegin() + 1, now.covers.cend(), [&](const Covered& one) { return lacksAny(one.people, now.covers.constFirst().people); });
    const qsizetype stay = moved ? 1 : kCovers;
    now.covers.first().told = true;
    while (now.covers.size() > stay)
        now.trash.append({ now.covers.takeLast().id, 0 });
    QStringList needed;
    for (const Covered& one : std::as_const(now.covers))
        needed += one.packs;
    for (qsizetype i = now.packs.size() - 1; i >= 0; i--) {
        if (!needed.contains(now.packs.at(i).id))
            now.trash.append({ now.packs.takeAt(i).id, nowMs() + kGrace });
    }
    write(world);
    soon();
}

// Nothing of it is needed any more, so all of it goes as soon as it can.
void Shelf::throwAway(Book& book)
{
    for (Trash& old : book.trash)
        old.after = 0;
    for (const Pack& pack : std::as_const(book.packs))
        book.trash.append({ pack.id, 0 });
    for (const Covered& cover : std::as_const(book.covers))
        book.trash.append({ cover.id, 0 });
    if (!book.keyFile.isEmpty())
        book.trash.append({ book.keyFile, 0 });
    book.packs.clear();
    book.covers.clear();
    book.going.clear();
    book.keyFile.clear();
    book.wish = {};
    book.atLeast = 0;
}

void Shelf::leave(const QString& world, qint64 when, const About& about)
{
    if (!m_worlds.contains(world))
        return;
    World& one = of(world);
    const bool now = when <= 0;
    // Said again, the day it goes stays the one it was. It may be on its way back here.
    if (std::exchange(one.left, true) && !now)
        return;
    one.job.reset();
    one.is = Is::Nothing;
    one.notBefore = 0;
    if (m_run && m_run->world == world)
        m_run.reset();
    // What lies in another account can still be on its way from there.
    if (!now || !wantedElsewhere(world))
        stopGetting(world);
    if (now) {
        if (bookNow(world)) {
            throwAway(book(world));
            write(world);
        }
    } else {
        // Whichever account it lies in: with another one connected it is still known there.
        const QStringList accounts = one.books.keys();
        for (const QString& account : accounts) {
            Book& book = one.books[account];
            book.since = nowMs();
            book.ends = when;
            book.sure = false;
            book.going.clear();
            for (Trash& old : book.trash)
                old.after = std::min(old.after, when);
            if (!about.name.isEmpty())
                book.about = about;
            write(world, account);
        }
    }
    if (of(world).books.isEmpty())
        forgetWorld(world);
    emit changed(world);
    soon();
}

// It is over, and nothing of it lies anywhere.
void Shelf::forgetWorld(const QString& world)
{
    m_worlds.remove(world);
    m_pool.start([path = m_notes + QLatin1Char('/') + world + QStringLiteral(".key")] { QFile::remove(path); });
}

void Shelf::want(const QString& world, const Wish& wish, qint64 atLeast)
{
    const auto it = m_worlds.find(world);
    if (it == m_worlds.end())
        return;
    const QStringList accounts = it->books.keys();
    for (const QString& account : accounts) {
        Book& book = it->books[account];
        if (book.wish == wish || (!wish.isEmpty() && book.covers.isEmpty()))
            continue;
        book.wish = wish;
        if (!wish.isEmpty())
            book.known.append(wish.asked);
        // Not by this PC's clock, which may be weeks off either way.
        else if (book.ends > 0)
            book.atLeast = std::max(book.atLeast, atLeast);
        write(world, account);
    }
    // While it was wanted nothing was looked at, and perhaps nothing of it is left there.
    if (wish.isEmpty()) {
        it->looked = false;
        // Nor does it wait for hours because its day was still to come: the day may be another one now.
        if (!it->job)
            it->notBefore = 0;
    }
    soon();
}

bool Shelf::wantedElsewhere(const QString& world) const
{
    const auto it = m_worlds.constFind(world);
    return it != m_worlds.cend() && std::any_of(it->books.cbegin(), it->books.cend(), [this](const Book& one) { return one.account != m_drive->accountId() && !one.wish.isEmpty() && one.there(); });
}

std::function<bool(const QString&)> Shelf::askNotes() const
{
    return [notes = m_notes](const QString& world) {
        const auto books = QDir(notes).entryInfoList({ world + QStringLiteral(".*.shelf") }, QDir::Files);
        return std::any_of(books.cbegin(), books.cend(), [](const QFileInfo& file) {
            KeptFile::State state = KeptFile::State::NotRead;
            const auto bytes = KeptFile::bytesOf(file.filePath(), &state);
            return state == KeptFile::State::Unreadable || (bytes && !Book::read(QJsonDocument::fromJson(*bytes).object()).wish.isEmpty());
        });
    };
}

void Shelf::stay(const QString& world)
{
    const auto it = m_worlds.find(world);
    if (it == m_worlds.end() || !it->left)
        return;
    it->left = false;
    const QStringList accounts = it->books.keys();
    for (const QString& account : accounts) {
        Book& book = it->books[account];
        if (book.ends == 0)
            continue;
        book.since = book.ends = 0;
        book.sure = false;
        book.atLeast = 0;
        book.own.clear();
        book.ownNumber = 0;
        book.ownMark.clear();
        book.ownAt = 0;
        // It would be taken for what friends can get.
        book.covers.removeIf([](const Covered& one) { return one.gone; });
        write(world, account);
    }
    emit changed(world);
}

Shelf::Lying Shelf::lie(const QString& id, const World& world) const
{
    Lying one;
    one.world = id;
    const qint64 now = nowMs();
    int best = -1;
    const Book* own = nullptr;
    for (const Book& book : world.books) {
        if (book.covers.isEmpty() || (book.ends == 0 && book.wish.isEmpty()))
            continue;
        const Covered* newest = book.there();
        if (const int number = newest ? newest->number : 0; number > best) {
            best = number;
            one.about = book.about;
            one.address = book.address;
        }
        if (!book.own.isEmpty() && (!own || book.ownNumber > own->ownNumber))
            own = &book;
        // Until Google was asked for the time, its days have not begun.
        if (book.ends > 0)
            one.until = std::max(one.until, book.sure || book.ends > now ? book.ends : now + std::max<qint64>(0, book.ends - book.since));
        one.bytes = std::max(one.bytes, sumOf(book.packs));
        const bool connected = m_drive->connected() && book.account == m_drive->accountId();
        one.connected = one.connected || connected;
        if (!book.wish.isEmpty())
            one.wish = book.wish;
        for (const Covered& cover : book.covers) {
            one.newest = std::max(one.newest, cover.number);
            if (!cover.gone && !world.key.isEmpty())
                one.saves.append({ cover.number, cover.mark, WorldKeep::writePlace(world.key, id, cover.mark, { cover.id, cover.resource }), connected, cover.at });
        }
    }
    std::stable_sort(one.saves.begin(), one.saves.end(), [](const Lying::Save& a, const Lying::Save& b) { return a.number != b.number ? a.number > b.number : a.connected && !b.connected; });
    if (own) {
        one.own = own->own;
        one.ownNumber = own->ownNumber;
        one.ownAt = own->ownAt;
    }
    return one;
}

QList<Shelf::Lying> Shelf::lying() const
{
    QList<Lying> out;
    for (auto it = m_worlds.cbegin(); it != m_worlds.cend(); ++it) {
        if (!it->left)
            continue;
        if (const Lying one = lie(it.key(), *it); !one.saves.isEmpty())
            out.append(one);
    }
    std::sort(out.begin(), out.end(), [](const Lying& a, const Lying& b) { return a.until != b.until ? a.until < b.until : a.world < b.world; });
    return out;
}

Shelf::Lying Shelf::lyingOf(const QString& world) const
{
    const auto it = m_worlds.constFind(world);
    return it == m_worlds.cend() ? Lying() : lie(world, *it);
}

QList<Shelf::Lying> Shelf::wanted() const
{
    QList<Lying> out;
    for (auto it = m_worlds.cbegin(); it != m_worlds.cend(); ++it) {
        if (const Lying one = lie(it.key(), *it); !one.wish.isEmpty())
            out.append(one);
    }
    return out;
}

void Shelf::isOwn(const QString& world, const QString& folder, int number, const QByteArray& mark, qint64 at)
{
    const auto it = m_worlds.find(world);
    if (it == m_worlds.end())
        return;
    const QStringList accounts = it->books.keys();
    for (const QString& account : accounts) {
        Book& book = it->books[account];
        if (number < book.ownNumber && book.own != folder && QFileInfo::exists(book.own))
            continue;
        book.own = folder;
        book.ownNumber = number;
        book.ownMark = mark;
        book.ownAt = at;
        write(world, account);
    }
}

QList<Shelf::Held> Shelf::held() const
{
    QList<Held> out;
    for (auto it = m_worlds.cbegin(); it != m_worlds.cend(); ++it) {
        const Book* book = bookNow(it.key());
        const Covered* newest = book ? book->there() : nullptr;
        if (!newest)
            continue;
        const bool own = book->ownNumber >= newest->number;
        out.append({ it.key(), book->about, book->ends > 0, newest->number, newest->mark, sumOf(book->packs), own ? book->own : QString(), own ? book->ownMark : QByteArray() });
    }
    std::sort(out.begin(), out.end(), [](const Held& a, const Held& b) { return a.world < b.world; });
    return out;
}

void Shelf::clear(const std::function<void(bool)>& then)
{
    m_cleared = then;
    m_clearOf = m_drive->accountId();
    const QStringList all = m_worlds.keys();
    for (const QString& world : all) {
        // It lies in another account, and that is not what is being emptied. Only nothing more of it goes up here now.
        if (!bookNow(world)) {
            World& one = of(world);
            one.job.reset();
            one.is = Is::Nothing;
            if (m_run && m_run->world == world)
                m_run.reset();
            continue;
        }
        // Shared worlds go on, only not from here. They are put up anew if this player wants that again.
        const bool ended = of(world).left;
        const QByteArray had = key(world);
        leave(world, 0);
        if (ended)
            continue;
        setKey(world, had);
        if (m_worlds.contains(world)) {
            of(world).left = false;
            of(world).notBefore = 0;
        }
    }
    checkClear();
}

void Shelf::checkClear()
{
    if (!m_cleared)
        return;
    // Another account that is connected by now has nothing to do with it.
    const bool connected = m_drive->connected() && m_drive->accountId() == m_clearOf;
    const bool all = std::all_of(m_worlds.cbegin(), m_worlds.cend(), [this](const World& one) {
        const auto it = one.books.constFind(m_clearOf);
        return it == one.books.cend() || it->trash.isEmpty();
    });
    if (all || !connected)
        std::exchange(m_cleared, {})(all && connected);
}

void Shelf::again()
{
    for (World& one : m_worlds) {
        one.notBefore = 0;
        one.failures = 0;
        one.looked = false;
        if (one.is == Is::Full || one.is == Is::Refused)
            one.is = one.job ? Is::Waiting : Is::Nothing;
    }
    emit changed({});
    soon();
}

Shelf::Status Shelf::status(const QString& world) const
{
    const auto it = m_worlds.constFind(world);
    if (it == m_worlds.cend())
        return {};
    Status out;
    if (it->job) {
        out.is = it->is == Is::Nothing ? Is::Waiting : it->is;
        out.missing = it->missing;
        out.failing = it->failures > 0 || it->is == Is::Full || it->is == Is::Refused;
    }
    if (m_run && m_run->world == world && !m_run->job.world.isEmpty()) {
        out.is = Is::Going;
        if (m_run->total > 0)
            out.progress = std::clamp(static_cast<double>(m_run->done) / static_cast<double>(m_run->total), 0.0, 1.0);
        // Said once there is something to go by.
        if (m_run->since.isValid() && m_run->since.elapsed() > 4000 && m_run->done > m_run->before)
            out.secondsLeft = (m_run->total - m_run->done) * m_run->since.elapsed() / (m_run->done - m_run->before) / 1000;
    }
    return out;
}

qint64 Shelf::bytes(const QString& world) const
{
    const Book* book = bookNow(world);
    return book ? sumOf(book->packs) : 0;
}

QStringList Shelf::worlds() const
{
    QStringList out;
    for (auto it = m_worlds.cbegin(); it != m_worlds.cend(); ++it) {
        if (const Book* book = bookNow(it.key()); book && (!book->packs.isEmpty() || !book->covers.isEmpty()))
            out.append(it.key());
    }
    return out;
}

bool Shelf::working() const
{
    return m_run && !m_run->job.world.isEmpty();
}

void Shelf::soon(qint64 wait)
{
    if (m_stop->load())
        return;
    if (!m_again.isActive() || m_again.remainingTime() > wait)
        m_again.start(static_cast<int>(std::clamp<qint64>(wait, 0, 600'000)));
}

// One thing at a time: what friends wait for first, then tidying up.
void Shelf::next()
{
    if (m_run || !m_ready || !m_drive->connected() || m_stop->load())
        return checkClear();
    const qint64 now = nowMs();
    qint64 wait = -1;
    QString toSweep;
    QString toAsk;
    for (auto it = m_worlds.begin(); it != m_worlds.end(); ++it) {
        if (it->job && holds(it.key(), it->job->save.mark, it->job->people))
            it->job.reset();
        if (it->notBefore > now) {
            wait = wait < 0 ? it->notBefore - now : std::min(wait, it->notBefore - now);
            continue;
        }
        const Book* book = bookNow(it.key());
        const bool due = book && std::any_of(book->trash.cbegin(), book->trash.cend(), [now](const Trash& one) { return one.after <= now; });
        // What isn't needed any more may be all the room it takes.
        if (it->job && !(due && it->is == Is::Full)) {
            m_run = std::make_unique<Run>(this);
            m_run->world = it.key();
            m_run->job = *it->job;
            it->is = Is::Going;
            emit changed(it.key());
            return findFolder();
        }
        if (book && book->ends > 0 && !book->bare()) {
            // One that is wanted back has no day.
            if (!book->sure || !it->looked || (book->ends <= now && book->wish.isEmpty()))
                toAsk = it.key();
            else if (book->ends > now)
                wait = wait < 0 ? book->ends - now : std::min(wait, book->ends - now);
        }
        if (book) {
            for (const Trash& one : book->trash) {
                if (one.after <= now)
                    toSweep = it.key();
                else
                    wait = wait < 0 ? one.after - now : std::min(wait, one.after - now);
            }
        }
    }
    if (!toSweep.isEmpty()) {
        m_run = std::make_unique<Run>(this);
        m_run->world = toSweep;
        return sweep(toSweep);
    }
    if (!toAsk.isEmpty()) {
        m_run = std::make_unique<Run>(this);
        m_run->world = toAsk;
        return askDay(toAsk);
    }
    if (wait >= 0)
        soon(wait + 20);
    checkClear();
}

void Shelf::finish(Is is, qint64 again, qint64 missing)
{
    const QString world = m_run->world;
    // Whoever called this may live in there.
    std::shared_ptr<Run> old(m_run.release());
    QMetaObject::invokeMethod(this, [old] {}, Qt::QueuedConnection);
    World& one = of(world);
    one.is = is;
    one.missing = missing;
    one.notBefore = again > 0 ? nowMs() + again : 0;
    if (again == 0)
        one.failures = 0;
    emit changed(world);
    soon();
}

void Shelf::failed(const Answer& answer)
{
    World& one = of(m_run->world);
    if (m_cleared)
        std::exchange(m_cleared, {})(false);
    qCInfo(shelfLog) << "put:" << static_cast<int>(answer.trouble) << answer.status << answer.why;
    switch (answer.trouble) {
        case Trouble::Full:
            return finish(Is::Full, 60 * 60 * 1000LL, std::max<qint64>(0, m_run->total - m_run->done));
        case Trouble::Refused:
            return finish(Is::Refused, 6 * 60 * 60 * 1000LL);
        case Trouble::SignedOut:
            // The connection says it, and it begins again with it.
            return finish(Is::Nothing, 60 * 1000LL);
        default:
            break;
    }
    // Longer each time, and at most ten minutes.
    const qint64 step = std::min<qint64>(600, 5LL << std::min(one.failures, 7));
    one.failures++;
    finish(Is::Waiting, std::max<qint64>(step, answer.retryAfter) * 1000);
}

QJsonObject Shelf::properties(const QString& kind) const
{
    return { { QStringLiteral("portal"), kind }, { QStringLiteral("world"), m_run->world }, { QStringLiteral("maker"), m_device } };
}

void Shelf::findFolder()
{
    if (!m_folder.isEmpty())
        return lookThere();
    const QJsonObject what{ { QStringLiteral("portal"), QStringLiteral("folder") } };
    m_drive->list(m_run->ctx, what, [this, what](const Answer& answer) {
        if (!answer.ok())
            return failed(answer);
        const auto files = answer.json.value(QStringLiteral("files")).toArray();
        if (!files.isEmpty()) {
            // The first one there ever was, should two PCs have made one at once.
            QJsonObject first = files.at(0).toObject();
            for (const auto& one : files) {
                if (one.toObject().value(QStringLiteral("createdTime")).toString() < first.value(QStringLiteral("createdTime")).toString())
                    first = one.toObject();
            }
            m_folder = first.value(QStringLiteral("id")).toString();
            return lookThere();
        }
        m_drive->makeFolder(m_run->ctx, kFolderName, what, [this](const Answer& made) {
            if (!made.ok())
                return failed(made);
            m_folder = made.json.value(QStringLiteral("id")).toString();
            lookThere();
        });
    });
}

// Believed is what lies there, not what was written down: the player may have deleted something, or a note was lost.
void Shelf::lookThere()
{
    const QString world = m_run->world;
    m_drive->list(m_run->ctx, { { QStringLiteral("world"), world } }, [this, world](const Answer& answer) {
        if (!answer.ok())
            return failed(answer);
        Book& now = book(world);
        QHash<QString, qint64> there;
        QStringList mine;
        QString keyFile;
        for (const auto& value : answer.json.value(QStringLiteral("files")).toArray()) {
            const QJsonObject one = value.toObject();
            const QString id = one.value(QStringLiteral("id")).toString();
            const QJsonObject about = one.value(QStringLiteral("appProperties")).toObject();
            there.insert(id, one.value(QStringLiteral("size")).toString().toLongLong());
            if (about.value(QStringLiteral("maker")).toString() != m_device)
                continue;
            mine.append(id);
            if (about.value(QStringLiteral("portal")).toString() == QLatin1String("key"))
                keyFile = id;
        }
        const auto lost = [&there](const QString& id, qint64 size) { return !there.contains(id) || (size > 0 && there.value(id) != size); };
        now.packs.removeIf([&](const Pack& one) { return lost(one.id, one.bytes()); });
        QStringList packs;
        for (const Pack& one : std::as_const(now.packs))
            packs.append(one.id);
        now.covers.removeIf([&](const Covered& one) { return lost(one.id, 0) || lacksAny(one.packs, packs); });
        if (!there.contains(now.keyFile))
            now.keyFile = keyFile;
        // Something this PC put there and doesn't know of any more, from a note that was lost. Nobody else's is touched.
        QStringList known = packs;
        known.append(now.keyFile);
        for (const Covered& one : std::as_const(now.covers))
            known.append(one.id);
        for (const Trash& one : std::as_const(now.trash))
            known.append(one.id);
        for (const QString& id : std::as_const(mine)) {
            if (!known.contains(id))
                now.trash.append({ id, nowMs() + kGrace });
        }
        write(world);
        plan();
    });
}

void Shelf::plan()
{
    if (!m_run->job.name.isEmpty())
        book(m_run->world).about.name = m_run->job.name;
    const Book now = book(m_run->world);
    struct Plan {
        QList<Going> going;
        qint64 need = 0;
    };
    work(
        m_run->ctx,
        [list = m_run->job.save.list, now] {
            Plan out;
            QList<Pack> there = now.packs;
            // Most of what lies there is from long ago: the world goes up whole once more, and the old files go after.
            if (const qint64 all = sumOf(there), needed = WorldKeep::neededOf(list, there); all - needed > kWaste && needed * 2 < all)
                there.clear();
            // What was begun goes on when this save has all of it. What only an older one has can't be read any more.
            QList<Pack> begun;
            for (const Going& one : now.going) {
                if (WorldKeep::neededOf(list, { one.pack }) == one.pack.bytes()) {
                    out.going.append(one);
                    begun.append(one.pack);
                }
            }
            const auto fresh = WorldKeep::packUp(list, there + begun);
            for (const Pack& one : fresh)
                out.going.append({ one, {}, {} });
            for (const Going& one : std::as_const(out.going))
                out.need += one.pack.bytes();
            return out;
        },
        [this](const Plan& plan) {
            Book& now = book(m_run->world);
            now.going = plan.going;
            write(m_run->world);
            m_run->total = plan.need;
            m_run->done = 0;
            if (plan.going.isEmpty())
                return sendKey();
            m_drive->room(m_run->ctx, [this, need = plan.need](const Answer& answer, qint64 free) {
                if (!answer.ok())
                    return failed(answer);
                if (free >= 0 && free < need + kSpareThere)
                    return finish(Is::Full, 60 * 60 * 1000LL, need + kSpareThere - free);
                nextPack();
            });
        });
}

void Shelf::nextPack()
{
    const QString world = m_run->world;
    Book& now = book(world);
    if (now.going.isEmpty())
        return sendKey();
    const Going first = now.going.constFirst();
    const auto reader = std::make_shared<WorldKeep::PackReader>(first.pack, world, QList<WorldKeep::Kept>{ m_run->job.save });
    const auto what = std::make_shared<Sending>();
    what->size = first.pack.bytes();
    what->counts = true;
    what->location = first.session;
    what->read = [reader](qint64 from, qint64 length) { return reader->read(from, length); };
    what->began = [this, world](const QString& location) {
        Book& book = this->book(world);
        if (!book.going.isEmpty()) {
            book.going.first().session = location;
            write(world);
        }
    };
    what->then = [this, world](const QString& id) {
        m_drive->shareByLink(m_run->ctx, id, [this, world, id](const Answer& answer) {
            if (!answer.ok())
                return failed(answer);
            Book& book = this->book(world);
            Pack done = book.going.takeFirst().pack;
            done.id = id;
            done.resource = answer.json.value(QStringLiteral("resourceKey")).toString();
            book.packs.prepend(done);
            // Portal was interrupted when it had just arrived, and took it for a file nobody knows.
            book.trash.removeIf([&id](const Trash& one) { return one.id == id; });
            write(world);
            nextPack();
        });
    };
    if (!first.sum.isEmpty()) {
        what->sum = first.sum;
        return send(fileName(QStringLiteral("part")), properties(QStringLiteral("pack")), what);
    }
    work(
        m_run->ctx, [reader, stop = m_stop] { return reader->sum(WorldKeep::Watch{ stop.get(), {} }); },
        [this, world, what](const QByteArray& sum) {
            // The save isn't on this PC any more, or the drive changed something in it. A newer one comes, or it can be
            // read again later.
            if (sum.isEmpty()) {
                qCWarning(shelfLog) << "a save can't be read";
                Book& book = this->book(world);
                book.going.clear();
                write(world);
                // Longer each time: the Keeper brings the same save again as long as it is the newest.
                return failed(Answer{ .trouble = Trouble::Away });
            }
            book(world).going.first().sum = sum;
            write(world);
            what->sum = sum;
            send(fileName(QStringLiteral("part")), properties(QStringLiteral("pack")), what);
        });
}

// In this player's own Drive and readable by nobody else, so another PC of theirs has it at once, also when this one died.
void Shelf::sendKey()
{
    const QString world = m_run->world;
    if (!book(world).keyFile.isEmpty())
        return sendCover();
    const QByteArray bytes = QJsonDocument(QJsonObject{ { QStringLiteral("world"), m_run->job.name },
                                                        { QStringLiteral("id"), world },
                                                        { QStringLiteral("key"), QString::fromLatin1(key(world).toBase64()) } })
                                 .toJson(QJsonDocument::Compact);
    const auto what = std::make_shared<Sending>();
    what->size = bytes.size();
    what->sum = QCryptographicHash::hash(bytes, QCryptographicHash::Md5);
    what->read = [bytes](qint64 from, qint64 length) { return bytes.mid(from, length); };
    what->then = [this, world](const QString& id) {
        book(world).keyFile = id;
        write(world);
        sendCover();
    };
    send(fileName(QStringLiteral("key")), properties(QStringLiteral("key")), what);
}

void Shelf::sendCover()
{
    const QString world = m_run->world;
    struct Made {
        QByteArray bytes;
        QStringList packs;
    };
    work(
        m_run->ctx,
        [key = key(world), world, save = m_run->job.save, packs = book(world).packs] {
            const auto used = WorldKeep::usedBy(save.list, packs);
            Made out;
            for (const Pack& one : used)
                out.packs.append(one.id);
            out.bytes = WorldKeep::writeCover(key, world, save.mark, { WorldKeep::writeList(save.list), used });
            // As a friend's launcher will look at it: whole, or not at all.
            if (!WorldKeep::readCover(key, world, save.mark, out.bytes))
                out.bytes.clear();
            return out;
        },
        [this, world](const Made& made) {
            if (made.bytes.isEmpty()) {
                qCWarning(shelfLog) << "no cover for this save";
                return failed(Answer{ .trouble = Trouble::Away });
            }
            const auto what = std::make_shared<Sending>();
            what->size = made.bytes.size();
            what->sum = QCryptographicHash::hash(made.bytes, QCryptographicHash::Md5);
            what->read = [bytes = made.bytes](qint64 from, qint64 length) { return bytes.mid(from, length); };
            what->then = [this, world, made](const QString& id) {
                m_drive->shareByLink(m_run->ctx, id, [this, world, made, id](const Answer& answer) {
                    if (!answer.ok())
                        return failed(answer);
                    const QString resource = answer.json.value(QStringLiteral("resourceKey")).toString();
                    m_drive->readByLink(m_run->ctx, id, resource, 0, 0, WorldKeep::kLongestCover, [this, world, made, id, resource](const Answer& back) {
                        // An account that may not share by link: friends would find a closed door.
                        if (!back.ok() && (back.trouble == Trouble::Gone || back.trouble == Trouble::Refused || back.trouble == Trouble::SignedOut)) {
                            qCInfo(shelfLog) << "by link:" << back.status << back.why;
                            book(world).trash.append({ id, 0 });
                            write(world);
                            return finish(Is::Refused, 6 * 60 * 60 * 1000LL);
                        }
                        if (!back.ok())
                            return failed(back);
                        if (back.bytes != made.bytes)
                            return failed(Answer{ .trouble = Trouble::Away });
                        const Job job = m_run->job;
                        Book& book = this->book(world);
                        book.covers.prepend({ job.save.mark, job.save.list.number, id, resource, made.packs, job.people, false, false, WorldKeep::playedAt(job.save) });
                        write(world);
                        of(world).job.reset();
                        finish(Is::Nothing, 0);
                        emit placed(world, job.save.mark);
                    });
                });
            };
            send(fileName(QStringLiteral("cover")), properties(QStringLiteral("cover")), what);
        });
}

// ---------------------------------------------------------------------------
// One file, in parts

void Shelf::send(const QString& name, const QJsonObject& properties, const std::shared_ptr<Sending>& what)
{
    m_run->sending = what;
    if (!m_run->since.isValid())
        m_run->since.start();
    if (!what->location.isEmpty())
        return m_drive->reached(m_run->ctx, what->location, what->size, [this, name, properties, what](const Answer& answer) {
            if (answer.ok()) {
                // What was there already is no sign of how fast it goes.
                const qint64 there = answer.received < 0 ? what->size : std::min(answer.received, what->size);
                if (what->counts) {
                    m_run->done += there;
                    m_run->before += there;
                }
                what->at = there;
                return sent(answer);
            }
            if (answer.trouble == Trouble::Away || answer.trouble == Trouble::Busy || answer.trouble == Trouble::SignedOut)
                return failed(answer);
            // Google keeps it a week.
            what->location.clear();
            send(name, properties, what);
        });
    m_drive->begin(m_run->ctx, name, m_folder, properties, what->size, [this, what](const Answer& answer) {
        if (!answer.ok()) {
            // The folder is gone: it is looked for, or made, next time.
            if (answer.trouble == Trouble::Gone)
                m_folder.clear();
            return failed(answer.trouble == Trouble::Gone ? Answer{ .trouble = Trouble::Away } : answer);
        }
        what->location = answer.location;
        what->at = 0;
        if (what->began)
            what->began(answer.location);
        sendPart();
    });
}

void Shelf::sendPart()
{
    const auto what = m_run->sending;
    const qint64 length = std::min(m_gently ? kGentlePart : kPart, what->size - what->at);
    work(
        m_run->ctx, [what, at = what->at, length] { return what->read(at, length); },
        [this, what, length](const QByteArray& bytes) {
            if (bytes.size() != length) {
                qCWarning(shelfLog) << "a save can't be read any more";
                // Whatever it is, the same pack would stop at the same place again.
                if (Book& book = this->book(m_run->world); what->counts && !book.going.isEmpty()) {
                    book.going.removeFirst();
                    write(m_run->world);
                }
                return failed(Answer{ .trouble = Trouble::Away });
            }
            m_drive->part(m_run->ctx, what->location, bytes, what->at, what->size, [this, what](const Answer& answer) {
                if (answer.ok() || answer.trouble != Trouble::Gone)
                    return sent(answer);
                what->location.clear();
                if (what->began)
                    what->began({});
                failed(Answer{ .trouble = Trouble::Away });
            });
        });
}

void Shelf::sent(const Answer& answer)
{
    if (!answer.ok())
        return failed(answer);
    const auto what = m_run->sending;
    if (answer.received >= 0) {
        if (answer.received > what->size || answer.received < what->at)
            return failed(Answer{ .trouble = Trouble::Away });
        if (what->counts)
            m_run->done += answer.received - what->at;
        what->at = answer.received;
        emit changed(m_run->world);
        if (m_gently) {
            QTimer::singleShot(kGentleWait, m_run->ctx.data(), [this] { sendPart(); });
            return;
        }
        return sendPart();
    }
    const QString id = answer.json.value(QStringLiteral("id")).toString();
    // Google says what it has. Only the very same is good enough.
    if (!WorldKeep::isPlaceId(id) || QByteArray::fromHex(answer.json.value(QStringLiteral("md5Checksum")).toString().toLatin1()) != what->sum
        || answer.json.value(QStringLiteral("size")).toString().toLongLong() != what->size) {
        qCWarning(shelfLog) << "what lies there is not what was sent";
        if (what->began)
            what->began({});
        if (WorldKeep::isPlaceId(id)) {
            book(m_run->world).trash.append({ id, 0 });
            write(m_run->world);
        }
        return failed(Answer{ .trouble = Trouble::Away });
    }
    if (what->counts)
        m_run->done += what->size - what->at;
    what->then(id);
}

// What is still there of a world that ended, and what time it is at Google.
void Shelf::askDay(const QString& world)
{
    m_drive->list(m_run->ctx, { { QStringLiteral("world"), world } }, [this, world](const Answer& answer) {
        if (!answer.ok())
            return failed(answer);
        const Book* now = bookNow(world);
        // It goes on after all, since this was asked.
        if (!now || now->ends == 0)
            return finish(Is::Nothing, 0);
        QStringList there;
        for (const auto& one : answer.json.value(QStringLiteral("files")).toArray())
            there.append(one.toObject().value(QStringLiteral("id")).toString());
        QList<std::pair<QString, QString>> missing;
        for (const Covered& one : now->covers) {
            if (!one.gone && !there.contains(one.id))
                missing.append({ one.id, one.resource });
        }
        for (const Pack& one : now->packs) {
            if (!there.contains(one.id))
                missing.append({ one.id, one.resource });
        }
        whichAreGone(missing, {}, [this, world, said = answer.at](const QStringList& gone) {
            of(world).looked = true;
            if (!gone.isEmpty())
                noteGone(world, [&gone](const Covered& one) { return gone.contains(one.id) || std::any_of(one.packs.cbegin(), one.packs.cend(), [&gone](const QString& pack) { return gone.contains(pack); }); });
            settleDay(world, said);
        });
    });
}

// The list leaves out what lies in Google's bin, and all of it when Portal's permission was taken back and given again. So
// each one is asked for by itself, with the sign-in and by its link.
void Shelf::whichAreGone(QList<std::pair<QString, QString>> files, QStringList gone, const std::function<void(const QStringList&)>& then)
{
    if (files.isEmpty())
        return then(gone);
    const auto [id, resource] = files.takeFirst();
    m_drive->look(m_run->ctx, id, [this, id = id, resource = resource, files, gone, then](const Answer& own) {
        if (own.trouble != Trouble::Gone)
            return whichAreGone(files, gone, then);
        m_drive->readByLink(m_run->ctx, id, resource, 0, 1, 1, [this, id, files, gone, then](const Answer& link) {
            whichAreGone(files, link.trouble == Trouble::Gone ? gone + QStringList{ id } : gone, then);
        });
    });
}

void Shelf::noteGone(const QString& world, const std::function<bool(const Covered&)>& which)
{
    if (!bookNow(world))
        return;
    Book& now = book(world);
    // One that is shared goes up again, and there a cover that is gone isn't one.
    if (now.ends == 0 && now.wish.isEmpty()) {
        if (now.covers.removeIf(which) > 0)
            write(world);
        return;
    }
    bool any = false;
    for (Covered& one : now.covers) {
        if (!one.gone && which(one))
            one.gone = any = true;
    }
    if (any)
        write(world);
}

// It goes when nothing of it can be put together any more, or when its day has come by Google's clock. Never while the
// player wants it back.
void Shelf::settleDay(const QString& world, qint64 said)
{
    if (!bookNow(world) || book(world).ends == 0)
        return finish(Is::Nothing, 0);
    Book& now = book(world);
    const bool wanted = !now.wish.isEmpty();
    if (!wanted && !now.there() && !getting(world)) {
        throwAway(now);
        write(world);
        return sweep(world);
    }
    // Without Google's time nothing is known about its day.
    if (said <= 0)
        return finish(Is::Nothing, kHour);
    if (!now.sure) {
        now.ends = said + std::max<qint64>(0, now.ends - now.since);
        now.since = said;
        now.sure = true;
        write(world);
    }
    if (!wanted && now.atLeast > 0) {
        now.ends = std::max(now.ends, said + std::exchange(now.atLeast, 0));
        write(world);
    }
    if (wanted)
        return finish(Is::Nothing, 0);
    // This PC's clock is ahead. Google says the time in whole seconds.
    if (now.ends > said)
        return finish(Is::Nothing, now.ends <= nowMs() ? std::clamp<qint64>(now.ends - said, 1000, 6 * kHour) : 0);
    // On its way to this PC right now, it isn't pulled away underneath.
    if (getting(world))
        return finish(Is::Nothing, kHour / 6);
    // Another Portal on this PC may have been asked for it since this one read the note. Behind whatever is still being
    // written of it.
    struct Out {
        bool held = false;
        Wish wish;
    };
    work(
        m_run->ctx,
        [path = noteOf(world, now.account)] {
            Out out;
            KeptFile::State state = KeptFile::State::NotRead;
            if (const auto bytes = KeptFile::bytesOf(path, &state))
                out.wish = Book::read(QJsonDocument::fromJson(*bytes).object()).wish;
            out.held = state == KeptFile::State::Unreadable;
            return out;
        },
        [this, world](const Out& out) {
            const Book* there = bookNow(world);
            if (!there || there->ends == 0 || !there->wish.isEmpty())
                return finish(Is::Nothing, 0);
            if (out.held || getting(world))
                return finish(Is::Nothing, kHour / 6);
            // That one goes on with it. It is only asked here again later whether it still is.
            if (!out.wish.isEmpty())
                return finish(Is::Nothing, kHour / 6);
            throwAway(book(world));
            write(world);
            sweep(world);
        });
}

void Shelf::sweep(const QString& world)
{
    // Whatever was written down once: what is needed stays.
    if (bookNow(world)) {
        Book& book = this->book(world);
        if (book.trash.removeIf([&book](const Trash& one) { return book.uses(one.id); }) > 0)
            write(world);
    }
    QString id;
    // Not through book(), which would make a new one where the last file took the old one with it.
    if (const Book* now = bookNow(world)) {
        for (const Trash& one : now->trash) {
            if (one.after <= nowMs()) {
                id = one.id;
                break;
            }
        }
    }
    if (id.isEmpty()) {
        finish(of(world).is, 0);
        if (of(world).left && of(world).books.isEmpty())
            forgetWorld(world);
        return checkClear();
    }
    m_drive->remove(m_run->ctx, id, [this, world, id](const Answer& answer) {
        if (!answer.ok() && answer.trouble != Trouble::Gone)
            return failed(answer);
        book(world).trash.removeIf([&id](const Trash& one) { return one.id == id; });
        write(world);
        sweep(world);
    });
}

// ---------------------------------------------------------------------------
// Fetching one

void Shelf::get(const Fetch& fetch)
{
    if (m_stop->load() || m_gets.contains(fetch.world) || key(fetch.world).isEmpty() || fetch.places.isEmpty())
        return;
    const auto made = std::make_shared<Get>(this);
    made->fetch = fetch;
    made->round = ++m_getRound;
    made->bySignIn = fetch.mine && fetch.own;
    m_gets.insert(fetch.world, made);
    nextPlace(fetch.world);
}

void Shelf::stopGetting(const QString& world)
{
    if (const auto was = m_gets.take(world)) {
        // Whoever called this may live in there.
        QMetaObject::invokeMethod(this, [was] {}, Qt::QueuedConnection);
    }
}

std::shared_ptr<Shelf::Get> Shelf::current(const QString& world, int round) const
{
    const auto get = m_gets.value(world);
    return get && get->round == round ? get : nullptr;
}

void Shelf::placeFailed(const QString& world, Fail why)
{
    const auto get = m_gets.value(world);
    if (!get)
        return;
    get->later = get->later || why == Fail::Later;
    get->broken = get->broken || why == Fail::Broken;
    get->refused = get->refused || why == Fail::Refused;
    get->onlyGone = get->onlyGone && why == Fail::Gone;
    // What is still on its way from there isn't waited for.
    std::exchange(get->ctx, new QObject(this))->deleteLater();
    get->round = ++m_getRound;
    get->flying = 0;
    get->ahead.clear();
    get->cover.reset();
    // The same place once more, by its link.
    if (!std::exchange(get->bySignIn, false))
        get->place++;
    nextPlace(world);
}

void Shelf::readFrom(const std::shared_ptr<Get>& get, const QString& id, const QString& resource, qint64 from, qint64 length, qint64 most, const GoogleDrive::Then& then)
{
    if (get->bySignIn)
        m_drive->readOwn(get->ctx, id, from, length, most, then);
    else
        m_drive->readByLink(get->ctx, id, resource, from, length, most, then);
}

void Shelf::nextPlace(const QString& world)
{
    const auto get = m_gets.value(world);
    if (!get)
        return;
    const Fetch& fetch = get->fetch;
    if (get->place >= fetch.places.size()) {
        Miss why = get->later ? Miss::Later : Miss::Lost;
        const QByteArray mark = fetch.mark;
        if (fetch.mine)
            why = get->broken ? Miss::Broken : !get->onlyGone ? (get->refused && !get->later ? Miss::Refused : Miss::Later) : fetch.own ? Miss::Gone : Miss::Shut;
        stopGetting(world);
        if (why == Miss::Gone)
            noteGone(world, [&mark](const Covered& one) { return one.mark == mark; });
        emit missed(world, mark, why, 0);
        return;
    }
    const auto place = WorldKeep::readPlace(key(world), world, fetch.mark, fetch.places.at(get->place));
    // Not sealed with this world's key: nobody can read that.
    if (!place) {
        QMetaObject::invokeMethod(
            this,
            [this, world, round = get->round] {
                if (current(world, round))
                    placeFailed(world, Fail::Broken);
            },
            Qt::QueuedConnection);
        return;
    }
    readFrom(get, place->id, place->resource, 0, 0, WorldKeep::kLongestCover, [this, world, round = get->round, id = place->id](const Answer& answer) {
        const auto get = current(world, round);
        if (!get)
            return;
        if (!answer.ok()) {
            qCInfo(shelfLog) << "cover:" << answer.status << answer.why;
            if (answer.trouble == Trouble::Refused && get->fetch.mine)
                return placeFailed(world, Fail::Refused);
            // Refused can be for a while. Three times in a row it is for good.
            const bool refused = answer.trouble == Trouble::Refused && ++m_refused[id] >= 3;
            return placeFailed(world, answer.trouble == Trouble::Gone ? Fail::Gone : refused ? Fail::Broken : Fail::Later);
        }
        m_refused.remove(id);
        struct Read {
            std::shared_ptr<const WorldKeep::Cover> cover;
            QList<WorldKeep::Stretch> ahead;
            qint64 total = 0;
            qint64 room = 0;
        };
        work(
            get->ctx,
            [key = key(world), world, fetch = get->fetch, bytes = answer.bytes] {
                Read out;
                const auto cover = WorldKeep::readCover(key, world, fetch.mark, bytes);
                const auto list = cover ? WorldKeep::readList(cover->list) : std::expected<WorldKeep::SaveList, QString>(std::unexpected(QString()));
                if (!list || list->number != fetch.number)
                    return out;
                const auto missing = WorldKeep::missingPieces(*list, fetch.have, fetch.incoming);
                out.room = WorldKeep::roomMissing(*list, fetch.have, missing, fetch.incoming);
                out.ahead = WorldKeep::stretches(*cover, missing, kStretch);
                for (const auto& one : std::as_const(out.ahead))
                    out.total += one.length;
                out.cover = std::make_shared<WorldKeep::Cover>(*cover);
                return out;
            },
            [this, world, round](const Read& read) {
                const auto get = current(world, round);
                if (!get)
                    return;
                if (!read.cover)
                    return placeFailed(world, Fail::Broken);
                if (read.room > 0) {
                    const QByteArray mark = get->fetch.mark;
                    stopGetting(world);
                    emit missed(world, mark, Miss::NoRoom, read.room);
                    return;
                }
                get->cover = read.cover;
                get->ahead = read.ahead;
                get->total = read.total;
                get->done = 0;
                emit moved(world, 0, get->total);
                fetchMore(world);
            });
    });
}

void Shelf::fetchMore(const QString& world)
{
    const auto get = m_gets.value(world);
    if (!get || !get->cover)
        return;
    if (get->ahead.isEmpty() && get->flying == 0) {
        const QByteArray mark = get->fetch.mark;
        const QByteArray list = get->cover->list;
        stopGetting(world);
        emit got(world, mark, list);
        return;
    }
    while (!get->ahead.isEmpty() && get->flying < (m_gently ? 1 : kAtOnce)) {
        const WorldKeep::Stretch one = get->ahead.takeFirst();
        const Pack& pack = get->cover->packs.at(one.pack);
        get->flying++;
        readFrom(get, pack.id, pack.resource, one.from, one.length, one.length, [this, world, round = get->round, one](const Answer& answer) {
            const auto get = current(world, round);
            if (!get)
                return;
            if (!answer.ok()) {
                qCInfo(shelfLog) << "part:" << answer.status << answer.why;
                return placeFailed(world, answer.trouble == Trouble::Gone ? Fail::Gone : answer.trouble == Trouble::Refused && get->fetch.mine ? Fail::Refused : Fail::Later);
            }
            enum class Kept { Yes, Broken, NoDrive };
            work(
                get->ctx,
                [cover = get->cover, one, world, incoming = get->fetch.incoming, bytes = answer.bytes] {
                    const Pack& pack = cover->packs.at(one.pack);
                    qint64 at = 0;
                    for (const qsizetype i : one.pieces) {
                        const qint64 size = pack.sizes.at(i) + WorldKeep::kTag;
                        const auto piece = at + size <= bytes.size() ? WorldKeep::openPiece(pack, world, i, QByteArrayView(bytes).sliced(at, size)) : std::nullopt;
                        if (!piece || QCryptographicHash::hash(*piece, QCryptographicHash::Sha256) != pack.pieces.at(i))
                            return Kept::Broken;
                        if (!WorldKeep::keepPiece(incoming, pack.pieces.at(i), *piece))
                            return Kept::NoDrive;
                        at += size;
                    }
                    return Kept::Yes;
                },
                [this, world, round, one](Kept kept) {
                    const auto get = current(world, round);
                    if (!get)
                        return;
                    if (kept == Kept::Broken)
                        return placeFailed(world, Fail::Broken);
                    if (kept == Kept::NoDrive) {
                        const QByteArray mark = get->fetch.mark;
                        stopGetting(world);
                        emit missed(world, mark, Miss::NotKept, 0);
                        return;
                    }
                    get->flying--;
                    get->done += one.length;
                    emit moved(world, get->done, get->total);
                    if (!m_gently)
                        return fetchMore(world);
                    // As much as fits beside a game.
                    QTimer::singleShot(kGentleWait * 2, get->ctx.data(), [this, world, round] {
                        if (current(world, round))
                            fetchMore(world);
                    });
                });
        });
    }
}

}  // namespace PortalAccount
