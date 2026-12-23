// SPDX-License-Identifier: GPL-3.0-only
#include "CrashBook.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

#include "KeptFile.h"
#include "crashfix/RunStage.h"

namespace CrashBook {

namespace {

constexpr int kFormat = 1;
// More than anybody would try, and enough to see that nothing helped.
constexpr int kWays = 20;
constexpr int kChanges = 40;

QString word(Answer answer)
{
    switch (answer) {
        case Answer::No:
            return QStringLiteral("no");
        case Answer::Yes:
            return QStringLiteral("yes");
        case Answer::Unknown:
            return QStringLiteral("unknown");
        case Answer::Waiting:
            break;
    }
    return QStringLiteral("waiting");
}

Answer answerOf(const QString& word)
{
    return word == QLatin1String("no")        ? Answer::No
           : word == QLatin1String("yes")     ? Answer::Yes
           : word == QLatin1String("unknown") ? Answer::Unknown
                                              : Answer::Waiting;
}

// Whether a game that got this far went past where the crash was. In a world the time counts: twice as long as last
// time and never under five minutes, or a crash that needs a quarter of an hour would be called solved after one.
bool pastIt(const Entry& crash, int stage, int worldSeconds)
{
    if (crash.stage >= RunStage::World)
        return stage >= RunStage::World && worldSeconds >= std::max(5 * 60, 2 * crash.worldSeconds);
    return RunStage::past(crash.stage, stage);
}

QString text(const QJsonObject& from, const char* key, int most = 400)
{
    return from.value(QLatin1String(key)).toString().left(most);
}

// A time, or 0 for anything that is none.
double moment(const QJsonObject& from, const char* key)
{
    const double at = from.value(QLatin1String(key)).toDouble();
    return std::isfinite(at) && at > 0 && at < 4102444800000.0 ? at : 0;
}

}  // namespace

bool same(const Entry& a, const Entry& b)
{
    return !a.signature.isEmpty() && a.signature == b.signature;
}

const Entry* newest(const Book& book)
{
    return book.entries.isEmpty() ? nullptr : &book.entries.constFirst();
}

const Entry* find(const Book& book, const QString& identity)
{
    const auto it = std::find_if(book.entries.cbegin(), book.entries.cend(), [&identity](const Entry& one) { return one.identity == identity; });
    return it == book.entries.cend() ? nullptr : &*it;
}

const Entry* before(const Book& book, const Entry& entry)
{
    const auto it = std::find_if(book.entries.cbegin(), book.entries.cend(),
                                 [&entry](const Entry& one) { return one.identity != entry.identity && one.when <= entry.when && same(one, entry); });
    return it == book.entries.cend() ? nullptr : &*it;
}

void crashed(Book& book, Entry entry)
{
    for (Entry& known : book.entries) {
        if (known.identity != entry.identity)
            continue;
        // Read again: what the player did about it since stays, and so does what a search found.
        const bool searched = known.sure && std::any_of(known.ways.cbegin(), known.ways.cend(), [](const Way& way) { return way.key == QLatin1String("hunt"); });
        if (!searched) {
            known.modId = entry.modId;
            known.modFile = entry.modFile;
            known.mod = entry.mod;
            known.modVersion = entry.modVersion.isEmpty() ? known.modVersion : entry.modVersion;
            known.sure = entry.sure;
        }
        known.signature = entry.signature;
        known.kind = entry.kind;
        known.title = entry.title;
        known.stage = entry.stage;
        known.seconds = entry.seconds;
        known.worldSeconds = entry.worldSeconds;
        // What had changed is only right when it is read right after the game.
        if (known.changed.isEmpty())
            known.changed = entry.changed;
        return;
    }
    // One from before the newest here is an old file somebody put back; it says nothing about what was tried since.
    const bool latest = book.entries.isEmpty() || book.entries.constFirst().when <= entry.when;
    if (latest && !book.entries.isEmpty()) {
        Entry& last = book.entries.first();
        const bool again = same(last, entry);
        const bool past = !again && pastIt(last, entry.stage, entry.worldSeconds);
        for (Way& way : last.ways) {
            if (way.answer == Answer::Waiting)
                way.answer = again ? Answer::No : past ? Answer::Yes : Answer::Unknown;
        }
        if (past && !last.solved) {
            last.solved = true;
            last.solvedAt = entry.when;
            for (const Way& way : std::as_const(last.ways)) {
                if (way.answer == Answer::Yes) {
                    last.solvedBy = way.key;
                    last.solvedWhat = way.what;
                }
            }
        }
        entry.another = last.solved && !again;
    }
    // Back after all: what was thought to have helped did not.
    for (Entry& known : book.entries) {
        if (!known.solved || !same(known, entry))
            continue;
        known.solved = false;
        known.solvedAt = 0;
        known.solvedBy.clear();
        known.solvedWhat.clear();
        for (Way& way : known.ways) {
            if (way.answer == Answer::Yes)
                way.answer = Answer::No;
        }
        entry.back = true;
        entry.another = false;
    }
    const auto place = std::find_if(book.entries.cbegin(), book.entries.cend(), [&entry](const Entry& one) { return one.when <= entry.when; });
    book.entries.insert(place - book.entries.cbegin(), entry);
    while (book.entries.size() > kKept)
        book.entries.removeLast();
}

bool wentWell(Book& book, const Good& game)
{
    if (book.entries.isEmpty())
        return false;
    Entry& last = book.entries.first();
    if (last.solved || game.when <= last.when || !pastIt(last, game.stage, game.worldSeconds))
        return false;
    last.solved = true;
    last.solvedAt = game.when;
    for (Way& way : last.ways) {
        if (way.answer != Answer::Waiting && way.answer != Answer::Unknown)
            continue;
        way.answer = Answer::Yes;
        // The last one that was tried gets the credit.
        last.solvedBy = way.key;
        last.solvedWhat = way.what;
    }
    return true;
}

void tried(Book& book, const Way& way)
{
    if (book.entries.isEmpty())
        return;
    Entry& last = book.entries.first();
    last.ways.removeIf([&way](const Way& one) { return one.answer == Answer::Waiting && one.mark == way.mark; });
    last.ways.append(way);
    while (last.ways.size() > kWays)
        last.ways.removeFirst();
}

bool untried(Book& book, const QString& mark)
{
    if (book.entries.isEmpty())
        return false;
    return book.entries.first().ways.removeIf([&mark](const Way& one) { return one.answer == Answer::Waiting && one.mark == mark; }) > 0;
}

void foundBySearch(Book& book, const QString& file, const QString& id, const QString& name, const QString& version)
{
    if (book.entries.isEmpty())
        return;
    Entry& last = book.entries.first();
    last.modFile = file;
    last.modId = id;
    last.mod = name;
    last.modVersion = version;
    last.sure = true;
}

QList<Way> failed(const Book& book, const Entry& entry)
{
    QList<Way> out;
    for (const Entry& one : book.entries) {
        if (one.identity != entry.identity && !same(one, entry))
            continue;
        for (auto way = one.ways.crbegin(); way != one.ways.crend(); ++way) {
            if (way->answer == Answer::No && std::none_of(out.cbegin(), out.cend(), [&way](const Way& there) { return there.mark == way->mark; }))
                out.append(*way);
        }
    }
    return out;
}

bool inVain(const Book& book, const Entry& entry, const QString& key, const QString& mark)
{
    const QList<Way> all = failed(book, entry);
    return std::any_of(all.cbegin(), all.cend(), [&](const Way& way) { return key == QLatin1String("memory") ? way.key == key : way.mark == mark; });
}

std::optional<Way> cure(const QList<Book>& books, const QString& signature)
{
    if (signature.isEmpty())
        return std::nullopt;
    const Entry* found = nullptr;
    for (const Book& book : books) {
        for (const Entry& one : book.entries) {
            if (one.solved && one.signature == signature && !one.solvedBy.isEmpty() && (!found || one.solvedAt > found->solvedAt))
                found = &one;
        }
    }
    if (!found)
        return std::nullopt;
    for (const Way& way : found->ways) {
        if (way.key == found->solvedBy && way.answer == Answer::Yes)
            return way;
    }
    return std::nullopt;
}

const Entry* ofMod(const Book& book, const QString& file, const QString& id, const QString& version)
{
    for (const Entry& one : book.entries) {
        const bool here = !id.isEmpty() && !one.modId.isEmpty() ? id.compare(one.modId, Qt::CaseInsensitive) == 0
                                                                : !one.modFile.isEmpty() && file.compare(one.modFile, Qt::CaseInsensitive) == 0;
        if (!here)
            continue;
        if (!one.solved)
            return &one;
        // Solved by leaving this version of it: that version is still the one that stopped the game.
        static const QStringList byIt{ QStringLiteral("fix"), QStringLiteral("hunt"), QStringLiteral("undo"), QStringLiteral("update") };
        if (byIt.contains(one.solvedBy) && !version.isEmpty() && version == one.modVersion)
            return &one;
    }
    return nullptr;
}

QString dayOf(double when, double now)
{
    const QDate day = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(when)).date();
    const QDate today = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(now)).date();
    const qint64 ago = day.daysTo(today);
    if (ago <= 0)
        return Words::tr("today");
    if (ago == 1)
        return Words::tr("yesterday");
    if (ago < 7)
        return Words::tr("on %1", "a day of the week").arg(QLocale().dayName(day.dayOfWeek()));
    return Words::tr("on %1", "a date").arg(QLocale().toString(day, day.year() == today.year() ? QStringLiteral("d MMMM") : QStringLiteral("d MMMM yyyy")));
}

QString storyOf(const Book& book, const Entry& entry, double now)
{
    QStringList said;
    if (entry.solved) {
        said.append(entry.solvedWhat.isEmpty() ? Words::tr("It has not come back since.") : Words::tr("%1 solved it. It has not come back since.").arg(entry.solvedWhat));
        return said.join(QLatin1Char(' '));
    }
    if (const Entry* last = before(book, entry)) {
        said.append(entry.back ? Words::tr("This crash is back. It was here %1 too.").arg(dayOf(last->when, now))
                               : Words::tr("The same crash as %1.").arg(dayOf(last->when, now)));
    } else if (entry.another) {
        said.append(Words::tr("The crash before this one is gone. This is a new one."));
    }
    QStringList vain;
    for (const Way& way : failed(book, entry)) {
        if (!way.what.isEmpty() && !vain.contains(way.what))
            vain.append(way.what);
    }
    if (vain.size() == 1)
        said.append(Words::tr("%1 did not help.").arg(vain.constFirst()));
    else if (vain.size() > 1)
        said.append(Words::tr("These did not help: %1.").arg(vain.mid(0, 4).join(QStringLiteral(", "))));
    for (auto way = entry.ways.crbegin(); way != entry.ways.crend(); ++way) {
        if (way->answer != Answer::Waiting || way->what.isEmpty())
            continue;
        said.append(Words::tr("Changed since: %1. Play to see whether that was it.").arg(way->what));
        break;
    }
    return said.join(QLatin1Char(' '));
}

QString rowLine(const Entry& entry, double now)
{
    const QString day = dayOf(entry.when, now);
    if (entry.modVersion.isEmpty())
        return entry.sure ? Words::tr("Stopped the game %1").arg(day) : Words::tr("The game crashed inside it %1").arg(day);
    return entry.sure ? Words::tr("Stopped the game %1 with %2").arg(day, entry.modVersion) : Words::tr("The game crashed inside it %1, with %2").arg(day, entry.modVersion);
}

QByteArray toJson(const Book& book)
{
    QJsonArray entries;
    for (const Entry& one : book.entries) {
        QJsonArray ways;
        for (const Way& way : one.ways)
            ways.append(QJsonObject{ { "key", way.key }, { "mark", way.mark }, { "what", way.what }, { "when", way.when }, { "answer", word(way.answer) } });
        QJsonObject entry{ { "when", one.when },
                           { "identity", one.identity },
                           { "signature", one.signature },
                           { "kind", one.kind },
                           { "title", one.title },
                           { "stage", one.stage },
                           { "seconds", one.seconds },
                           { "worldSeconds", one.worldSeconds } };
        if (!one.mod.isEmpty() || !one.modId.isEmpty())
            entry.insert(QLatin1String("mod"), QJsonObject{ { "id", one.modId }, { "file", one.modFile }, { "name", one.mod }, { "version", one.modVersion }, { "sure", one.sure } });
        if (!one.changed.isEmpty())
            entry.insert(QLatin1String("changed"), QJsonArray::fromStringList(one.changed));
        if (!ways.isEmpty())
            entry.insert(QLatin1String("ways"), ways);
        if (one.solved)
            entry.insert(QLatin1String("solved"), QJsonObject{ { "when", one.solvedAt }, { "by", one.solvedBy }, { "what", one.solvedWhat } });
        if (one.back)
            entry.insert(QLatin1String("back"), true);
        if (one.another)
            entry.insert(QLatin1String("another"), true);
        if (one.dismissed)
            entry.insert(QLatin1String("dismissed"), true);
        if (!one.link.isEmpty())
            entry.insert(QLatin1String("link"), one.link);
        entries.append(entry);
    }
    return QJsonDocument(QJsonObject{ { "formatVersion", kFormat }, { "crashes", entries } }).toJson(QJsonDocument::Indented);
}

std::optional<Book> fromJson(const QByteArray& json, bool* newer)
{
    if (newer)
        *newer = false;
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject())
        return std::nullopt;
    const QJsonObject root = document.object();
    const int format = root.value(QLatin1String("formatVersion")).toInt();
    if (format != kFormat) {
        if (newer)
            *newer = format > kFormat;
        return std::nullopt;
    }
    Book book;
    for (const QJsonValue& value : root.value(QLatin1String("crashes")).toArray()) {
        const QJsonObject from = value.toObject();
        Entry one;
        one.when = moment(from, "when");
        one.identity = text(from, "identity", 2000);
        if (one.when <= 0 || one.identity.isEmpty())
            continue;
        one.signature = text(from, "signature", 600);
        one.kind = text(from, "kind", 40);
        one.title = text(from, "title");
        one.stage = std::clamp(from.value(QLatin1String("stage")).toInt(), 0, static_cast<int>(RunStage::World));
        one.seconds = std::max(-1, from.value(QLatin1String("seconds")).toInt(-1));
        one.worldSeconds = std::max(0, from.value(QLatin1String("worldSeconds")).toInt());
        const QJsonObject mod = from.value(QLatin1String("mod")).toObject();
        one.modId = text(mod, "id");
        one.modFile = text(mod, "file");
        one.mod = text(mod, "name");
        one.modVersion = text(mod, "version");
        one.sure = mod.value(QLatin1String("sure")).toBool();
        for (const QJsonValue& change : from.value(QLatin1String("changed")).toArray()) {
            if (one.changed.size() < kChanges)
                one.changed.append(change.toString().left(400));
        }
        for (const QJsonValue& each : from.value(QLatin1String("ways")).toArray()) {
            const QJsonObject way = each.toObject();
            if (one.ways.size() < kWays && !text(way, "key").isEmpty())
                one.ways.append({ text(way, "key"), text(way, "mark"), text(way, "what"), moment(way, "when"), answerOf(text(way, "answer")) });
        }
        if (const QJsonObject solved = from.value(QLatin1String("solved")).toObject(); !solved.isEmpty()) {
            one.solved = true;
            one.solvedAt = moment(solved, "when");
            one.solvedBy = text(solved, "by");
            one.solvedWhat = text(solved, "what");
        }
        one.back = from.value(QLatin1String("back")).toBool();
        one.another = from.value(QLatin1String("another")).toBool();
        one.dismissed = from.value(QLatin1String("dismissed")).toBool();
        // Only a web address is ever offered to be copied or opened.
        if (const QString link = text(from, "link"); link.startsWith(QLatin1String("https://")))
            one.link = link;
        if (book.entries.size() < kKept)
            book.entries.append(one);
    }
    std::stable_sort(book.entries.begin(), book.entries.end(), [](const Entry& a, const Entry& b) { return a.when > b.when; });
    return book;
}

QString fileOf(const QString& instanceRoot)
{
    return QDir(instanceRoot).filePath(QStringLiteral("portal-crashes.json"));
}

namespace {

QMutex& turn()
{
    static QMutex mutex;
    return mutex;
}

// What the file says. `keep` when it must not be written over: it is a newer Portal's, or somebody has it open.
Book readFile(const QString& path, bool* keep)
{
    *keep = false;
    KeptFile::State state = KeptFile::State::NotRead;
    const std::optional<QByteArray> bytes = KeptFile::bytesOf(path, &state);
    if (!bytes) {
        *keep = state == KeptFile::State::Unreadable;
        return {};
    }
    bool newer = false;
    const std::optional<Book> book = fromJson(*bytes, &newer);
    *keep = newer;
    // One that makes no sense starts anew: nothing in it is worth more than the next crash.
    return book.value_or(Book());
}

}  // namespace

Book load(const QString& instanceRoot)
{
    const QMutexLocker lock(&turn());
    bool keep = false;
    return readFile(fileOf(instanceRoot), &keep);
}

Book change(const QString& instanceRoot, const std::function<void(Book&)>& edit)
{
    const QMutexLocker lock(&turn());
    const QString path = fileOf(instanceRoot);
    bool keep = false;
    const Book was = readFile(path, &keep);
    Book now = was;
    edit(now);
    if (keep || now == was || !QDir(instanceRoot).exists())
        return now;
    if (const QString why = KeptFile::save(path, toJson(now)); !why.isEmpty())
        qWarning() << path << "could not be written:" << why;
    return now;
}

void forget(const QString& instanceRoot)
{
    const QMutexLocker lock(&turn());
    QFile::remove(fileOf(instanceRoot));
}

}  // namespace CrashBook
