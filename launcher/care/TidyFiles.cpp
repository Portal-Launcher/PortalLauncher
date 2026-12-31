// SPDX-License-Identifier: GPL-3.0-only
#include "care/TidyFiles.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QSaveFile>

#include <algorithm>
#include <optional>

#include "java/JavaCare.h"

namespace Care {

namespace {

constexpr const char* MARK = ".portal-fetched";

QString plainName(const QString& text)
{
    // Part of a file name: nothing that could lead elsewhere.
    return text.contains(QLatin1Char('/')) || text.contains(QLatin1Char('\\')) || text.startsWith(QLatin1Char('.')) ? QString() : text;
}

// The real address of `below` in `root`, or "" when it is not there or a link on the way leads somewhere else.
QString realPath(const QString& root, const QString& below)
{
    if (below.isEmpty() || QDir::isAbsolutePath(below) || QDir::cleanPath(below) != below || below.startsWith(QLatin1String("..")))
        return {};
    const QString base = QFileInfo(root).canonicalFilePath();
    if (base.isEmpty())
        return {};
    // Step by step: a Windows folder link is not something Qt sees through, so its real address looks like any other.
    QString at = root;
    for (const QString& step : below.split(QLatin1Char('/'))) {
        at += QLatin1Char('/') + step;
        const QFileInfo info(at);
        if (info.isSymLink() || info.isJunction())
            return {};
    }
    const QString real = QFileInfo(at).canonicalFilePath();
#ifdef Q_OS_MACOS
    constexpr auto same = Qt::CaseInsensitive;
#elif defined(Q_OS_WIN)
    constexpr auto same = Qt::CaseInsensitive;
#else
    constexpr auto same = Qt::CaseSensitive;
#endif
    return real.compare(base + QLatin1Char('/') + below, same) == 0 ? real : QString();
}

QString sha1Of(const QString& path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha1);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex());
}

// Folders that are empty now, up to but not including `top`. rmdir refuses one that holds anything.
void removeEmptied(QString folder, const QString& top)
{
    while (folder.startsWith(top + QLatin1Char('/')) && QDir().rmdir(folder))
        folder = QFileInfo(folder).path();
}

std::optional<QSet<QString>> namedIn(const QString& index)
{
    QFile file(index);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.object().value("objects").isObject())
        return {};
    QSet<QString> out;
    const QJsonObject objects = doc.object().value("objects").toObject();
    for (const auto& value : objects) {
        const QString hash = value.toObject().value("hash").toString().toLower();
        if (hash.size() == 40 && std::all_of(hash.cbegin(), hash.cend(), [](QChar c) { return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f'); }))
            out.insert(hash);
    }
    return out;
}

// Names, sizes and dates of everything in it. Reading 300 MB again to find that nobody touched it would be waste.
QString printOf(const QString& folder)
{
    QStringList lines;
    const QDir base(folder);
    QDirIterator it(folder, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        const QString name = base.relativeFilePath(info.filePath());
        if (name == QLatin1String(MARK))
            continue;
        if (info.isJunction() && !info.isSymLink())
            return {};
        lines.append(info.isSymLink() ? name + QLatin1String("\n->") + info.symLinkTarget()
                     : info.isDir()   ? name + QLatin1Char('/')
                                      : name + QLatin1Char('\n') + QString::number(info.size()) + QLatin1Char('\n') + QString::number(info.lastModified().toSecsSinceEpoch()));
    }
    if (lines.isEmpty())
        return {};
    lines.sort();
    return QString::fromLatin1(QCryptographicHash::hash(lines.join(QLatin1Char('\0')).toUtf8(), QCryptographicHash::Sha1).toHex());
}

qint64 sizeIn(const QString& folder)
{
    qint64 bytes = 0;
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext())
        bytes += it.nextFileInfo().size();
    return bytes;
}

}  // namespace

void Gate::close()
{
    const QMutexLocker locked(&m_lock);
    m_closed = true;
    m_flag = true;
}

bool Gate::closed() const
{
    const QMutexLocker locked(&m_lock);
    return m_closed;
}

bool Gate::through(const std::function<void()>& what)
{
    const QMutexLocker locked(&m_lock);
    if (m_closed)
        return false;
    what();
    return true;
}

QString stampOf(const QString& instanceRoot, const QString& metaFolder)
{
    QFile list(instanceRoot + QLatin1String("/mmc-pack.json"));
    if (!list.open(QIODevice::ReadOnly))
        return {};
    const QByteArray bytes = list.readAll();
    const QJsonDocument doc = QJsonDocument::fromJson(bytes);
    if (!doc.isObject())
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(bytes);
    const auto add = [&hash](const QString& name, const QFileInfo& info) {
        hash.addData(name.toUtf8());
        hash.addData(info.exists() ? QByteArray::number(info.size()) + ' ' + QByteArray::number(info.lastModified().toMSecsSinceEpoch()) : QByteArray("-"));
    };
    for (const QFileInfo& patch : QDir(instanceRoot + QLatin1String("/patches")).entryInfoList({ QStringLiteral("*.json") }, QDir::Files, QDir::Name))
        add(patch.fileName(), patch);
    for (const auto& value : doc.object().value("components").toArray()) {
        const QString uid = plainName(value.toObject().value("uid").toString());
        const QString version = plainName(value.toObject().value("version").toString());
        if (!uid.isEmpty() && !version.isEmpty())
            add(uid, QFileInfo(metaFolder + QLatin1Char('/') + uid + QLatin1Char('/') + version + QLatin1String(".json")));
    }
    return QString::fromLatin1(hash.result().toHex());
}

Freed trim(const QString& folder, int days, qint64 most, Gate& gate, const QStringList& keep)
{
    Freed freed;
    const QFileInfo top(folder);
    if (!top.isDir() || top.isSymLink() || top.isJunction())
        return freed;
    struct One {
        QString path;
        qint64 size;
        QDateTime when;
    };
    QList<One> all;
    qint64 held = 0;
    // QDirIterator does not go into links unless told to; a Windows folder link is one it would.
    QStringList folders{ folder };
    while (!folders.isEmpty()) {
        const QDir dir(folders.takeLast());
        const bool first = dir.path() == QDir(folder).path();
        for (const QFileInfo& info : dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot)) {
            if (info.isSymLink() || info.isJunction())
                continue;
            if (first && std::any_of(keep.cbegin(), keep.cend(), [&info](const QString& start) { return info.fileName().startsWith(start); }))
                continue;
            if (info.isDir()) {
                folders.append(info.filePath());
                continue;
            }
            all.append({ info.filePath(), info.size(), info.lastModified() });
            held += info.size();
        }
        if (gate.closed())
            return freed;
    }
    std::sort(all.begin(), all.end(), [](const One& a, const One& b) { return a.when < b.when; });
    const QDateTime old = QDateTime::currentDateTime().addDays(-days);
    for (const One& one : all) {
        if (one.when >= old && (most <= 0 || held <= most))
            break;
        bool removed = false;
        if (!gate.through([&] { removed = QFile::remove(one.path); }))
            break;
        if (!removed)
            continue;
        held -= one.size;
        freed += { 1, one.size };
        removeEmptied(QFileInfo(one.path).path(), folder);
    }
    return freed;
}

Outcome removeFile(const QString& dataRoot, const GameLedger::Thing& thing, Gate& gate, Freed& freed)
{
    if (thing.sha1.isEmpty() || thing.url.isEmpty() || !thing.path.startsWith(QLatin1String("libraries/")))
        return Outcome::NotOurs;
    if (!QFileInfo::exists(dataRoot + QLatin1Char('/') + thing.path))
        return Outcome::NotThere;
    const QString path = realPath(dataRoot, thing.path);
    if (path.isEmpty() || !QFileInfo(path).isFile())
        return Outcome::NotOurs;
    const qint64 size = QFileInfo(path).size();
    if (sha1Of(path).compare(thing.sha1, Qt::CaseInsensitive) != 0)
        return Outcome::NotOurs;
    bool removed = false;
    if (!gate.through([&] { removed = QFile::remove(path); }))
        return Outcome::Stopped;
    if (!removed)
        return Outcome::Stuck;
    freed += { 1, size };
    removeEmptied(QFileInfo(path).path(), QFileInfo(dataRoot + QLatin1String("/libraries")).canonicalFilePath());
    return Outcome::Removed;
}

Outcome removeAssets(const QString& dataRoot, const GameLedger::Thing& thing, Gate& gate, Freed& freed)
{
    if (thing.sha1.isEmpty() || thing.url.isEmpty() || !thing.path.startsWith(QLatin1String("assets/indexes/")))
        return Outcome::NotOurs;
    if (!QFileInfo::exists(dataRoot + QLatin1Char('/') + thing.path))
        return Outcome::NotThere;
    const QString index = realPath(dataRoot, thing.path);
    if (index.isEmpty() || sha1Of(index).compare(thing.sha1, Qt::CaseInsensitive) != 0)
        return Outcome::NotOurs;
    auto named = namedIn(index);
    if (!named)
        return Outcome::NotOurs;
    // Most sounds are on many lists. Every other list that is there keeps what it names, whether or not Portal knows it.
    for (const QFileInfo& other : QFileInfo(index).dir().entryInfoList(QDir::Files | QDir::Hidden)) {
        if (other.fileName().compare(QFileInfo(index).fileName(), Qt::CaseInsensitive) == 0 || other.suffix().toLower() != QLatin1String("json"))
            continue;
        const auto theirs = namedIn(other.filePath());
        if (!theirs)
            return Outcome::Stuck;
        *named -= *theirs;
    }
    QHash<QString, QString> folders;
    for (const QString& hash : std::as_const(*named)) {
        const QString two = hash.left(2);
        if (!folders.contains(two))
            folders.insert(two, realPath(dataRoot, QLatin1String("assets/objects/") + two));
        if (folders.value(two).isEmpty())
            continue;
        const QFileInfo info(folders.value(two) + QLatin1Char('/') + hash);
        if (!info.isFile() || info.isSymLink())
            continue;
        bool removed = false;
        if (!gate.through([&] { removed = QFile::remove(info.filePath()); }))
            return Outcome::Stopped;
        if (removed)
            freed += { 1, info.size() };
    }
    // The list goes last, so a run that was cut short finds the rest by it next time.
    bool removed = false;
    const qint64 size = QFileInfo(index).size();
    if (!gate.through([&] { removed = QFile::remove(index); }))
        return Outcome::Stopped;
    if (!removed)
        return Outcome::Stuck;
    freed += { 1, size };
    return Outcome::Removed;
}

void markJava(const QString& folder)
{
    const QString print = printOf(folder);
    if (print.isEmpty())
        return;
    QSaveFile file(folder + QLatin1Char('/') + QLatin1String(MARK));
    if (file.open(QIODevice::WriteOnly) && file.write(print.toLatin1()) > 0)
        file.commit();
}

QList<GameLedger::Thing> markedJava(const QString& javaRoot, const QString& below)
{
    QList<GameLedger::Thing> out;
    for (const QFileInfo& info : QDir(javaRoot).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (info.isSymLink() || info.isJunction() || info.fileName().startsWith(QLatin1Char('.')))
            continue;
        QFile mark(info.filePath() + QLatin1Char('/') + QLatin1String(MARK));
        if (!mark.open(QIODevice::ReadOnly))
            continue;
        const QString print = QString::fromLatin1(mark.readAll().trimmed());
        if (print.isEmpty() || print != printOf(info.filePath()))
            continue;
        const int major = JavaCare::releaseIn(info.filePath()).version.major();
        if (major <= 0)
            continue;
        GameLedger::Thing thing;
        thing.kind = GameLedger::Thing::Kind::Java;
        thing.path = below + QLatin1Char('/') + info.fileName();
        thing.name = QStringLiteral("Java %1").arg(major);
        thing.sha1 = print;
        thing.size = sizeIn(info.filePath());
        thing.major = major;
        out.append(thing);
    }
    return out;
}

Outcome removeJava(const QString& dataRoot, const GameLedger::Thing& thing, Gate& gate, Freed& freed)
{
    if (!QFileInfo::exists(dataRoot + QLatin1Char('/') + thing.path))
        return Outcome::NotThere;
    const QString path = realPath(dataRoot, thing.path);
    if (path.isEmpty() || thing.sha1.isEmpty() || printOf(path) != thing.sha1)
        return Outcome::NotOurs;
    // First out of the way in one step: half a Java in its old place would be found and started.
    const QString staging = QFileInfo(JavaCare::stagingFor(path)).path();
    const QString aside = staging + QLatin1String("/gone-") + QString::number(QDateTime::currentMSecsSinceEpoch()) + QLatin1Char('-') + QFileInfo(path).fileName();
    const qint64 size = sizeIn(path);
    QDir().mkpath(staging);
    bool moved = false;
    if (!gate.through([&] { moved = QDir().rename(path, aside); }))
        return Outcome::Stopped;
    if (!moved)
        return Outcome::Stuck;
    // Links in a Java (on Linux and Mac) are removed as links. What is left behind here goes with the next tidying up.
    QDir(aside).removeRecursively();
    freed += { 1, size };
    return Outcome::Removed;
}

void clearGoneJava(const QString& javaRoot)
{
    const QFileInfo staging(QFileInfo(JavaCare::stagingFor(javaRoot + QLatin1String("/any"))).path());
    if (!staging.isDir() || staging.isSymLink() || staging.isJunction())
        return;
    for (const QFileInfo& info : QDir(staging.filePath()).entryInfoList({ QStringLiteral("gone-*") }, QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!info.isSymLink() && !info.isJunction())
            QDir(info.filePath()).removeRecursively();
    }
}

}  // namespace Care
