// SPDX-License-Identifier: GPL-3.0-only
#include "Shelf.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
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
                                    { QStringLiteral("told"), one.told } });
    QJsonArray gone;
    for (const Trash& one : trash)
        gone.append(QJsonObject{ { QStringLiteral("id"), one.id }, { QStringLiteral("after"), static_cast<double>(one.after) } });
    return { { QStringLiteral("format"), 1 },          { QStringLiteral("account"), account }, { QStringLiteral("packs"), packed },
             { QStringLiteral("going"), under },       { QStringLiteral("covers"), covered },  { QStringLiteral("trash"), gone },
             { QStringLiteral("keyFile"), keyFile } };
}

Shelf::Book Shelf::Book::read(const QJsonObject& json)
{
    Book out;
    out.account = json.value(QStringLiteral("account")).toString();
    out.keyFile = json.value(QStringLiteral("keyFile")).toString();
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
                            one.value(QStringLiteral("resource")).toString(), texts(one.value(QStringLiteral("packs"))), texts(one.value(QStringLiteral("people"))), one.value(QStringLiteral("told")).toBool() });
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
        }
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
            return placeFailed(QString(it.key()), true);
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
    if (notes.isEmpty())
        return;
    work(
        this,
        [notes] {
            QHash<QString, World> out;
            const auto keys = QDir(notes).entryInfoList({ QStringLiteral("*.key") }, QDir::Files);
            for (const QFileInfo& file : keys) {
                KeptFile::State state = KeptFile::State::NotRead;
                if (const auto bytes = KeptFile::bytesOf(file.filePath(), &state); bytes && isWorldId(file.completeBaseName()))
                    out[file.completeBaseName()].key = QByteArray::fromHex(*bytes);
            }
            const auto books = QDir(notes).entryInfoList({ QStringLiteral("*.shelf") }, QDir::Files);
            for (const QFileInfo& file : books) {
                KeptFile::State state = KeptFile::State::NotRead;
                const QString world = file.fileName().section(QLatin1Char('.'), 0, 0);
                const auto bytes = KeptFile::bytesOf(file.filePath(), &state);
                const Book book = bytes ? Book::read(QJsonDocument::fromJson(*bytes).object()) : Book();
                if (isWorldId(world) && !book.account.isEmpty())
                    out[world].books.insert(book.account, book);
            }
            return out;
        },
        [this, round](QHash<QString, World> all) {
            if (round != m_round)
                return;
            m_worlds = std::move(all);
            m_ready = true;
            emit changed({});
            soon();
        });
}

Shelf::Book& Shelf::book(const QString& world)
{
    Book& out = of(world).books[m_drive->accountId()];
    out.account = m_drive->accountId();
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
    const Book now = book(world);
    // The account is part of the name, and says nothing about it.
    const QString path = m_notes + QLatin1Char('/') + world + QLatin1Char('.') + hex(QCryptographicHash::hash(now.account.toUtf8(), QCryptographicHash::Sha256).first(6)) + QStringLiteral(".shelf");
    if (now.empty())
        of(world).books.remove(now.account);
    m_pool.start([path, now] {
        if (now.empty()) {
            QFile::remove(path);
            return;
        }
        QDir().mkpath(QFileInfo(path).path());
        if (const QString problem = KeptFile::save(path, QJsonDocument(now.json()).toJson(QJsonDocument::Compact)); !problem.isEmpty())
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
            m_drive->readOwn(this, ids->takeFirst(), 4096, [this, world, print, then, round, again](const Answer& file) {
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
    return book && !book->covers.isEmpty() && book->covers.constFirst().mark == mark && !lacksAny(book->covers.constFirst().people, people);
}

bool Shelf::covers(const QString& world, const QByteArray& mark) const
{
    const Book* book = bookNow(world);
    return book && !book->covers.isEmpty() && book->covers.constFirst().mark == mark;
}
bool Shelf::knows(const QString& world, const QByteArray& mark) const
{
    return covers(world, mark) && bookNow(world)->covers.constFirst().told;
}

QString Shelf::placeOf(const QString& world, const QByteArray& mark) const
{
    const Book* book = bookNow(world);
    if (!book || !m_drive->connected() || book->covers.isEmpty() || book->covers.constFirst().mark != mark || key(world).isEmpty())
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

void Shelf::leave(const QString& world, qint64 when)
{
    if (!m_worlds.contains(world))
        return;
    World& one = of(world);
    if (std::exchange(one.left, true) && when > nowMs())
        return;
    one.job.reset();
    one.is = Is::Nothing;
    stopGetting(world);
    if (m_run && m_run->world == world)
        m_run.reset();
    const QString now = m_drive->accountId();
    if (bookNow(world)) {
        Book& book = one.books[now];
        for (Trash& old : book.trash)
            old.after = std::min(old.after, when);
        for (const Pack& pack : std::as_const(book.packs))
            book.trash.append({ pack.id, when });
        for (const Covered& cover : std::as_const(book.covers))
            book.trash.append({ cover.id, when });
        if (!book.keyFile.isEmpty())
            book.trash.append({ book.keyFile, when });
        book.packs.clear();
        book.covers.clear();
        book.going.clear();
        book.keyFile.clear();
        write(world);
    }
    if (one.books.isEmpty()) {
        m_worlds.remove(world);
        m_pool.start([path = m_notes + QLatin1Char('/') + world + QStringLiteral(".key")] { QFile::remove(path); });
    }
    emit changed(world);
    soon();
}

void Shelf::clear(const std::function<void(bool)>& then)
{
    m_cleared = then;
    const QStringList all = m_worlds.keys();
    for (const QString& world : all) {
        // Shared worlds go on, only not from here. They are put up anew if this player wants that again.
        const QByteArray had = key(world);
        leave(world, 0);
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
    const bool connected = m_drive->connected();
    const bool all = std::all_of(m_worlds.cbegin(), m_worlds.cend(), [this](const World& one) {
        const auto it = one.books.constFind(m_drive->accountId());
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
                        book.covers.prepend({ job.save.mark, job.save.list.number, id, resource, made.packs, job.people, false });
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

void Shelf::sweep(const QString& world)
{
    // Whatever was written down once: what is needed stays.
    if (Book& book = this->book(world); book.trash.removeIf([&book](const Trash& one) { return book.uses(one.id); }) > 0)
        write(world);
    const Book now = book(world);
    const auto it = std::find_if(now.trash.cbegin(), now.trash.cend(), [](const Trash& one) { return one.after <= nowMs(); });
    if (it == now.trash.cend()) {
        const bool nothing = now.empty();
        finish(of(world).is, 0);
        // This world is over, and nothing of it lies anywhere.
        if (nothing && of(world).left && of(world).books.isEmpty()) {
            m_worlds.remove(world);
            m_pool.start([path = m_notes + QLatin1Char('/') + world + QStringLiteral(".key")] { QFile::remove(path); });
        }
        return checkClear();
    }
    m_drive->remove(m_run->ctx, it->id, [this, world, id = it->id](const Answer& answer) {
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

void Shelf::placeFailed(const QString& world, bool forGood)
{
    const auto get = m_gets.value(world);
    if (!get)
        return;
    get->later = get->later || !forGood;
    // What is still on its way from there isn't waited for.
    std::exchange(get->ctx, new QObject(this))->deleteLater();
    get->round = ++m_getRound;
    get->flying = 0;
    get->ahead.clear();
    get->cover.reset();
    get->place++;
    nextPlace(world);
}

void Shelf::nextPlace(const QString& world)
{
    const auto get = m_gets.value(world);
    if (!get)
        return;
    const Fetch& fetch = get->fetch;
    if (get->place >= fetch.places.size()) {
        const Miss why = get->later ? Miss::Later : Miss::Lost;
        const QByteArray mark = fetch.mark;
        stopGetting(world);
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
                    placeFailed(world, true);
            },
            Qt::QueuedConnection);
        return;
    }
    m_drive->readByLink(get->ctx, place->id, place->resource, 0, 0, WorldKeep::kLongestCover, [this, world, round = get->round, id = place->id](const Answer& answer) {
        const auto get = current(world, round);
        if (!get)
            return;
        if (!answer.ok()) {
            qCInfo(shelfLog) << "cover:" << answer.status << answer.why;
            // Refused can be for a while. Three times in a row it is for good.
            const bool refused = answer.trouble == Trouble::Refused && ++m_refused[id] >= 3;
            return placeFailed(world, answer.trouble == Trouble::Gone || refused);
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
                    return placeFailed(world, true);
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
        m_drive->readByLink(get->ctx, pack.id, pack.resource, one.from, one.length, one.length, [this, world, round = get->round, one](const Answer& answer) {
            const auto get = current(world, round);
            if (!get)
                return;
            if (!answer.ok()) {
                qCInfo(shelfLog) << "part:" << answer.status << answer.why;
                return placeFailed(world, answer.trouble == Trouble::Gone);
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
                        return placeFailed(world, true);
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
