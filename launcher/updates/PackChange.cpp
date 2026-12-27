// SPDX-License-Identifier: GPL-3.0-only
#include "PackChange.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QThread>

#include <utility>

#include "FileSystem.h"
#include "KeptFile.h"
#include "SafeNames.h"
#include "minecraft/FolderSwap.h"
#include "store/StoreFiles.h"

namespace Updates {

int PackChange::s_stopBefore = -1;
qint64 PackChange::s_room = -1;

namespace {

const QString kWork = QStringLiteral(".portal-updates");
const QString kPack = QStringLiteral("mmc-pack.json");
// What a swap carries along so that taken() knows whose it was.
const QString kMark = QStringLiteral("packChange");
const QString kOff = QStringLiteral(".disabled");

// Folders in the game folder a change may work in. "datapacks" is looked up, it can have another name.
const QStringList kFolders = { QStringLiteral("mods"),          QStringLiteral("coremods"),     QStringLiteral("nilmods"), QStringLiteral("config"),
                               QStringLiteral("defaultconfigs"), QStringLiteral("kubejs"),       QStringLiteral("scripts"), QStringLiteral("resourcepacks"),
                               QStringLiteral("texturepacks"),   QStringLiteral("shaderpacks") };
// And the files in the game folder itself.
const QStringList kFiles = { QStringLiteral("options.txt"), QStringLiteral("optionsof.txt"), QStringLiteral("optionsshaders.txt"), QStringLiteral("servers.dat") };

// The power goes out here, for the tests. From then on nothing is done any more.
bool cut()
{
    if (PackChange::s_stopBefore < 0)
        return false;
    if (PackChange::s_stopBefore == 0)
        return true;
    PackChange::s_stopBefore--;
    return false;
}

// The changes somebody is at in this run of Portal, by their folders, so that clean() leaves them alone.
QMutex s_lock;
QSet<QString>& working()
{
    static QSet<QString> dirs;
    return dirs;
}

class Working {
   public:
    explicit Working(QString dir) : m_dir(std::move(dir))
    {
        QMutexLocker lock(&s_lock);
        working().insert(m_dir);
    }
    ~Working()
    {
        QMutexLocker lock(&s_lock);
        working().remove(m_dir);
    }
    Working(const Working&) = delete;
    Working& operator=(const Working&) = delete;

   private:
    QString m_dir;
};

bool isWorkedOn(const QString& dir)
{
    QMutexLocker lock(&s_lock);
    return working().contains(dir);
}

QString workDir(const QString& root)
{
    return QDir(QDir(root).filePath(kWork)).absolutePath();
}

bool isId(const QString& id)
{
    return SafeNames::isPlain(id) && id.startsWith(QLatin1String("change-"));
}

QString swapFile(const QString& root, const char* name)
{
    return QDir(root).filePath(QLatin1String(FolderSwap::Folder) + QLatin1Char('/') + QLatin1String(name));
}

// Two paths that are one file here.
QString sameName(const QString& path)
{
#ifdef Q_OS_WIN32
    return path.toLower();
#else
    return path;
#endif
}

// Archives nobody writes into. They can have a second name instead of a copy.
bool isArchive(const QString& path)
{
    const QString name = path.endsWith(kOff) ? path.chopped(kOff.size()) : path;
    return name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive) || name.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive);
}

// Looks up where the paths of a change are in this instance, and refuses every one that is not a change's business.
class Places {
   public:
    explicit Places(PackChange::Grounds grounds) : m_grounds(std::move(grounds)), m_saves(QDir(m_grounds.root).filePath(m_grounds.game + QStringLiteral("/saves"))) {}

    // Seen from the instance folder; empty when a change may not touch it.
    QString of(const QString& path)
    {
        if (m_grounds.game.isEmpty() || !SafeNames::isPlainPath(path) || path.contains(QLatin1Char(':')) || path.contains(QLatin1Char('\\')))
            return {};
        // FolderSwap takes files of this ending for half a copy.
        if (path.endsWith(QLatin1String(".portal-part"), Qt::CaseInsensitive) || path.split(QLatin1Char('/')).contains(QLatin1String(FolderSwap::Folder), Qt::CaseInsensitive))
            return {};
        const qsizetype slash = path.indexOf(QLatin1Char('/'));
        if (slash < 0) {
            // The player's own, set aside by an undo, lies beside it.
            static const QRegularExpression aside(QStringLiteral("\\.changed\\d*$"));
            const QString bare = QString(path).remove(aside);
            if (bare == kPack)
                return path;
            return kFiles.contains(bare) ? m_grounds.game + QLatin1Char('/') + path : QString();
        }
        const QString first = path.left(slash);
        QString top;
        if (first == QLatin1String("patches"))
            top = first;
        else if (first == QLatin1String("datapacks"))
            top = m_grounds.dataPacks;
        else if (kFolders.contains(first))
            top = m_grounds.game + QLatin1Char('/') + first;
        if (top.isEmpty())
            return {};
        const QString place = top + path.mid(slash);
        return isInside(top, place.left(place.lastIndexOf(QLatin1Char('/')))) ? place : QString();
    }

   private:
    // The folder `top` is the instance's own wherever it is, since a person may have linked it to another drive. A link
    // further in could lead anywhere, and none of them may lead to the worlds.
    bool isInside(const QString& top, const QString& folder)
    {
        const auto known = m_known.constFind(folder);
        if (known != m_known.constEnd())
            return known.value();
        const QDir root(m_grounds.root);
        const bool inside = SafeNames::isInside(root.filePath(top), root.filePath(folder)) && !SafeNames::isInside(m_saves, root.filePath(folder));
        m_known.insert(folder, inside);
        return inside;
    }

    PackChange::Grounds m_grounds;
    QString m_saves;
    QHash<QString, bool> m_known;
};

QJsonArray toJson(const QList<PackChange::File>& files)
{
    QJsonArray out;
    for (const PackChange::File& file : files)
        out.append(QJsonObject{ { "path", file.path }, { "from", file.from }, { "to", file.to } });
    return out;
}

QJsonArray toJson(const QList<PackChange::Kept>& kept)
{
    QJsonArray out;
    for (const PackChange::Kept& one : kept)
        out.append(QJsonObject{ { "path", one.path }, { "as", one.as } });
    return out;
}

PackChange::Answer trouble(PackChange::Trouble what, const QString& file = {}, const QString& why = {})
{
    PackChange::Answer answer;
    answer.trouble = what;
    answer.file = file;
    answer.why = why;
    return answer;
}

// A virus scanner looks at every new file for a moment, and lets nobody else open it for writing.
bool flushed(const QString& path)
{
    for (int tries = 0; tries < 10; tries++) {
        if (tries > 0)
            QThread::msleep(50);
        if (FolderSwap::flushToDisk(path))
            return true;
    }
    return false;
}

// On the disk when it says so. Nobody looks at the folder it goes to before the change is ready.
bool copyFile(const QString& source, const QString& target)
{
    if (!QFile::copy(source, target))
        return false;
    QFile::setPermissions(target, QFile::permissions(target) | QFile::WriteOwner | QFile::WriteUser);
    return flushed(target);
}

// The file an entry in a .index folder stands for.
QString entryFile(const QString& entry)
{
    static const QRegularExpression line(QStringLiteral("^filename\\s*=\\s*['\"](.*)['\"]\\s*$"), QRegularExpression::MultilineOption);
    QFile file(entry);
    return file.open(QIODevice::ReadOnly) ? line.match(QString::fromUtf8(file.readAll())).captured(1) : QString();
}

// Room for the new files where they are gathered, for those going to another drive there as well, and for the old ones that
// come from there. A second name for a file on the same drive takes none, but that it gets one is not known before.
PackChange::Answer room(const QString& root, const QList<PackChange::File>& files, const QHash<QString, QString>& at, const QHash<QString, QString>& sources)
{
    QHash<QString, FS::FilesystemInfo> byFolder;
    const auto driveOf = [&byFolder](const QString& folder) -> const FS::FilesystemInfo& {
        auto known = byFolder.find(folder);
        if (known == byFolder.end())
            known = byFolder.insert(folder, FS::statFS(folder));
        return known.value();
    };
    const FS::FilesystemInfo home = driveOf(root);
    QHash<QString, qint64> needs;
    QHash<QString, qint64> left;
    left.insert(home.rootPath, home.bytesAvailable);
    for (const PackChange::File& file : files) {
        const QFileInfo live(QDir(root).filePath(at.value(file.path)));
        const FS::FilesystemInfo drive = driveOf(live.path());
        left.insert(drive.rootPath, drive.bytesAvailable);
        const bool elsewhere = drive.rootPath != home.rootPath;
        if (!file.to.isEmpty()) {
            const QFileInfo source(sources.value(file.path));
            if (!isArchive(file.path) || driveOf(source.path()).rootPath != home.rootPath)
                needs[home.rootPath] += source.size();
            if (elsewhere)
                needs[drive.rootPath] += source.size();
        }
        if (!file.from.isEmpty() && elsewhere)
            needs[home.rootPath] += live.size();
    }
    for (auto one = needs.cbegin(); one != needs.cend(); ++one) {
        const qint64 has = PackChange::s_room >= 0 ? PackChange::s_room : left.value(one.key(), -1);
        // A drive that does not say how much it has is tried.
        if (one.value() > 0 && has >= 0 && has < one.value()) {
            PackChange::Answer answer = trouble(PackChange::Trouble::NoRoom, one.key());
            answer.needs = one.value();
            answer.left = has;
            return answer;
        }
    }
    return {};
}

}  // namespace

PackChange::Grounds PackChange::Grounds::of(const QString& instanceRoot, const QString& gameRoot, const QString& dataPacksDir)
{
    Grounds grounds;
    grounds.root = QDir::cleanPath(QFileInfo(instanceRoot).absoluteFilePath());
    const auto within = [&grounds](const QString& folder) {
        if (folder.isEmpty())
            return QString();
        const QString path = QDir(grounds.root).relativeFilePath(QDir::cleanPath(QFileInfo(folder).absoluteFilePath()));
        return SafeNames::isPlainPath(path) ? path : QString();
    };
    grounds.game = within(gameRoot);
    grounds.dataPacks = within(dataPacksDir);
    return grounds;
}

QString PackChange::newDir() const
{
    return QDir(dir).filePath(QStringLiteral("new"));
}

QString PackChange::keptDir() const
{
    return QDir(dir).filePath(QStringLiteral("kept"));
}

bool PackChange::save() const
{
    const QJsonObject root{ { "formatVersion", 1 },
                            { "state", state },
                            { "title", title },
                            { "about", about },
                            { "after", after },
                            { "before", before },
                            { "undoOf", undoOf },
                            { "made", static_cast<double>(made) },
                            { "ended", static_cast<double>(ended) },
                            { "files", toJson(files) },
                            { "kept", toJson(kept) } };
    const QString path = QDir(dir).filePath(QStringLiteral("change.json"));
    if (const QString why = KeptFile::save(path, QJsonDocument(root).toJson(QJsonDocument::Indented)); !why.isEmpty()) {
        qWarning() << "The note of the change" << id << "could not be written:" << why;
        return false;
    }
    // Whether it is on the disk already changes nothing here: what a cut-off swap goes by is the swap's own note.
    FolderSwap::flushToDisk(path);
    return true;
}

std::optional<PackChange> PackChange::read(const QString& instanceRoot, const QString& which, bool* leave)
{
    if (leave)
        *leave = false;
    if (!isId(which))
        return std::nullopt;
    PackChange change;
    change.id = which;
    change.dir = QDir(workDir(instanceRoot)).filePath(which);
    KeptFile::State found = KeptFile::State::NotRead;
    const auto data = KeptFile::bytesOf(QDir(change.dir).filePath(QStringLiteral("change.json")), &found);
    // Held by another program, damaged or from a newer Portal: the old files beside it may be the only ones.
    if (leave)
        *leave = found != KeptFile::State::Missing;
    if (!data)
        return std::nullopt;
    const QJsonObject root = QJsonDocument::fromJson(*data).object();
    if (root.value(QLatin1String("formatVersion")).toInt() != 1)
        return std::nullopt;
    if (leave)
        *leave = false;
    change.state = root.value(QLatin1String("state")).toString();
    change.title = root.value(QLatin1String("title")).toString();
    change.about = root.value(QLatin1String("about")).toObject();
    change.after = root.value(QLatin1String("after")).toObject();
    change.before = root.value(QLatin1String("before")).toObject();
    change.undoOf = root.value(QLatin1String("undoOf")).toString();
    change.made = static_cast<qint64>(root.value(QLatin1String("made")).toDouble());
    change.ended = static_cast<qint64>(root.value(QLatin1String("ended")).toDouble());
    for (const QJsonValue& value : root.value(QLatin1String("files")).toArray()) {
        const QJsonObject file = value.toObject();
        change.files.append({ file.value(QLatin1String("path")).toString(), file.value(QLatin1String("from")).toString(), file.value(QLatin1String("to")).toString() });
    }
    for (const QJsonValue& value : root.value(QLatin1String("kept")).toArray()) {
        const QJsonObject one = value.toObject();
        change.kept.append({ one.value(QLatin1String("path")).toString(), one.value(QLatin1String("as")).toString() });
    }
    // Cut off in the middle and put back since: the instance is the old version, and the new files are still here.
    if (change.state == QLatin1String("swapping") && !QFileInfo::exists(swapFile(instanceRoot, "swap.json")) && !QFileInfo::exists(swapFile(instanceRoot, "done.json")))
        change.state = QStringLiteral("ready");
    return change;
}

std::optional<QString> PackChange::sumOf(const QString& file, const QString& path)
{
    const QFileInfo info(file);
    if (!info.exists())
        return info.isSymLink() ? std::nullopt : std::optional<QString>(QString());
    if (!info.isFile())
        return std::nullopt;
    if (path == kPack) {
        KeptFile::State found = KeptFile::State::NotRead;
        const auto data = KeptFile::bytesOf(file, &found);
        if (!data)
            return std::nullopt;
        const QJsonObject pack = QJsonDocument::fromJson(*data).object();
        if (pack.value(QLatin1String("components")).isArray()) {
            QStringList parts;
            for (const QJsonValue& value : pack.value(QLatin1String("components")).toArray()) {
                const QJsonObject part = value.toObject();
                // Picked by Portal for the others, again whenever they change.
                if (part.value(QLatin1String("dependencyOnly")).toBool())
                    continue;
                parts.append(part.value(QLatin1String("uid")).toString() + QLatin1Char('\t') + part.value(QLatin1String("version")).toString() +
                             (part.value(QLatin1String("disabled")).toBool() ? QStringLiteral("\toff") : QString()));
            }
            return QString::fromLatin1(QCryptographicHash::hash(parts.join(QLatin1Char('\n')).toUtf8(), QCryptographicHash::Sha1).toHex());
        }
    }
    const QString sum = StoreFiles::sha1Of(file);
    return sum.isEmpty() ? std::nullopt : std::optional<QString>(sum);
}

PackChange::Answer PackChange::prepare(const Grounds& grounds, const Want& want, const std::function<bool()>& stopped)
{
    return gather(grounds, want, {}, {}, stopped);
}

PackChange::Answer PackChange::gather(const Grounds& grounds, const Want& want, const QString& undoes, const QList<Kept>& setAside, const std::function<bool()>& stopped)
{
    const QDir root(grounds.root);
    const QString work = workDir(grounds.root);
    // What is gathered gets in by being renamed, and what is kept is put back from there, so it is no link out of here.
    if (!SafeNames::isInside(grounds.root, work))
        return trouble(Trouble::NotOurs, kWork);

    // Named by the time, and later than the one before even when the clock was set back: they are undone in this order.
    PackChange change;
    QDateTime now = QDateTime::currentDateTimeUtc();
    if (const QList<PackChange> earlier = all(grounds.root); !earlier.isEmpty() && earlier.first().made >= now.toMSecsSinceEpoch())
        now = now.addMSecs(earlier.first().made + 1 - now.toMSecsSinceEpoch());
    for (int tries = 0; tries == 0 || QFileInfo::exists(change.dir); tries++) {
        if (tries > 0)
            now = now.addMSecs(1);
        change.id = QStringLiteral("change-") + now.toString(QStringLiteral("yyyyMMdd-hhmmsszzz"));
        change.dir = QDir(work).filePath(change.id);
    }
    const Working here(change.dir);
    change.state = QStringLiteral("preparing");
    change.title = want.title;
    change.about = want.about;
    change.after = want.after;
    change.before = want.before;
    change.undoOf = undoes;
    change.kept = setAside;
    change.made = now.toMSecsSinceEpoch();

    // ---- what is there, and what will be
    QList<Incoming> asked;
    QHash<QString, int> byName;
    for (const Incoming& file : want.files) {
        const auto twice = byName.constFind(sameName(file.path));
        if (twice == byName.constEnd()) {
            byName.insert(sameName(file.path), static_cast<int>(asked.size()));
            asked.append(file);
            continue;
        }
        // A file that goes and one that comes under the same name, or under one that differs in capitals only: one takes
        // the place of the other.
        Incoming& other = asked[twice.value()];
        if (file.source.isEmpty() == other.source.isEmpty())
            return trouble(Trouble::NotOurs, file.path);
        const std::optional<QString> was = file.source.isEmpty() ? file.was : other.was;
        if (other.source.isEmpty())
            other = file;
        other.was = was;
    }
    Places places(grounds);
    QHash<QString, QString> at;
    QHash<QString, QString> sources;
    for (const Incoming& file : std::as_const(asked)) {
        if (stopped && stopped())
            return trouble(Trouble::Stopped);
        const QString place = places.of(file.path);
        if (place.isEmpty())
            return trouble(Trouble::NotOurs, file.path);
        const std::optional<QString> is = sumOf(root.filePath(place), file.path);
        if (!is)
            return trouble(Trouble::InUse, file.path);
        if (file.was && *file.was != *is)
            return trouble(Trouble::Changed, file.path);
        QString to;
        if (!file.source.isEmpty()) {
            const std::optional<QString> comes = sumOf(file.source, file.path);
            if (!comes)
                return trouble(Trouble::InUse, file.path);
            if (comes->isEmpty() || (!file.sum.isEmpty() && *comes != file.sum))
                return trouble(Trouble::Missing, file.path);
            to = *comes;
        }
        if (to == *is)
            continue;
        change.files.append({ file.path, *is, to });
        at.insert(file.path, place);
        sources.insert(file.path, file.source);
    }
    if (change.files.isEmpty())
        return trouble(Trouble::Nothing);
    if (const Answer answer = room(grounds.root, change.files, at, sources); !answer.ok())
        return answer;

    // ---- the files, beside the instance
    if (cut())
        return trouble(Trouble::Stopped);
    const auto letGo = [&change](Answer answer) {
        QDir(change.dir).removeRecursively();
        return answer;
    };
    if (!change.save())
        return letGo(trouble(Trouble::CannotWrite));
    for (const File& file : std::as_const(change.files)) {
        if (file.to.isEmpty())
            continue;
        if (cut())
            return trouble(Trouble::Stopped);
        if (stopped && stopped())
            return letGo(trouble(Trouble::Stopped));
        const QString source = sources.value(file.path);
        const QString target = QDir(change.newDir()).filePath(at.value(file.path));
        if (!QDir().mkpath(QFileInfo(target).absolutePath()))
            return letGo(trouble(Trouble::CannotWrite, file.path));
        if (isArchive(file.path) && StoreFiles::link(source, target) == StoreFiles::Link::Made) {
            // On the disk before the old file goes. One from the shared store refuses to be opened for that, and has been
            // there for longer.
            FolderSwap::flushToDisk(target);
        } else if (!copyFile(source, target)) {
            return letGo(trouble(QFileInfo::exists(source) ? Trouble::CannotWrite : Trouble::Missing, file.path));
        }
        if (sumOf(target, file.path) != std::optional<QString>(file.to))
            return letGo(trouble(Trouble::Missing, file.path));
    }
    if (cut())
        return trouble(Trouble::Stopped);
    change.state = QStringLiteral("ready");
    if (!change.save())
        return letGo(trouble(Trouble::CannotWrite));
    Answer answer;
    answer.id = change.id;
    answer.kept = change.kept;
    return answer;
}

PackChange::Answer PackChange::prepareUndo(const Grounds& grounds, const QString& which, const std::function<bool()>& stopped)
{
    if (!canUndo(all(grounds.root), which))
        return trouble(Trouble::NotLast);
    const std::optional<PackChange> change = read(grounds.root, which);
    if (!change)
        return trouble(Trouble::NotLast);
    const Working here(change->dir);

    const QDir root(grounds.root);
    Places places(grounds);
    QSet<QString> mine;
    for (const File& file : change->files)
        mine.insert(sameName(file.path));

    Want want;
    want.title = change->title;
    want.about = change->about;
    want.after = change->before;
    want.before = change->after;
    QList<Kept> setAside;
    // Names given away here, besides the ones that are taken on the disk.
    QSet<QString> given;
    const auto freeName = [&](const QString& path) {
        const auto isTaken = [&](const QString& name) {
            const QString place = places.of(name);
            return given.contains(sameName(name)) || mine.contains(sameName(name)) || (!place.isEmpty() && QFileInfo::exists(root.filePath(place)));
        };
        QString name = path + QStringLiteral(".changed");
        for (int i = 2; isTaken(name); i++)
            name = path + QStringLiteral(".changed%1").arg(i);
        given.insert(sameName(name));
        return name;
    };
    const auto live = [&](const QString& path) { return root.filePath(places.of(path)); };

    for (const File& file : change->files) {
        if (stopped && stopped())
            return trouble(Trouble::Stopped);
        const QString place = places.of(file.path);
        if (place.isEmpty())
            return trouble(Trouble::NotOurs, file.path);
        const std::optional<QString> is = sumOf(root.filePath(place), file.path);
        if (!is)
            return trouble(Trouble::InUse, file.path);
        const QString old = file.from.isEmpty() ? QString() : QDir(change->keptDir()).filePath(place);
        if (*is == file.from && (!is->isEmpty() || file.to.isEmpty()))
            continue;  // put back by hand already
        if (*is != file.to && !is->isEmpty()) {
            // The player, or the game, has written into it since. The old one goes back, and this one stays beside it.
            const QString aside = freeName(file.path);
            want.files.append({ aside, root.filePath(place), QString(), QString() });
            setAside.append({ file.path, aside });
        }
        if (is->isEmpty() && !file.to.isEmpty()) {
            // Switched off or on since, which is the same file under its other name.
            const QString other = file.path.endsWith(kOff) ? file.path.chopped(kOff.size()) : file.path + kOff;
            if (!mine.contains(sameName(other)) && !places.of(other).isEmpty() && sumOf(live(other), other) == std::optional<QString>(file.to))
                want.files.append({ other, QString(), QString(), file.to });
        }
        if (!old.isEmpty() || !is->isEmpty())
            want.files.append({ file.path, old, file.from, *is });

        // A mod that was brought to yet another version since has another file and the same entry. With the old one back it
        // would be there twice, and the game would not start: the newer one is switched off.
        if (*is == file.to || is->isEmpty() || !file.path.contains(QLatin1String("/.index/")) || !file.path.endsWith(QLatin1String(".pw.toml")))
            continue;
        const QString name = entryFile(root.filePath(place));
        const QString newer = file.path.left(file.path.indexOf(QLatin1String("/.index/")) + 1) + name;
        if (!SafeNames::isPlain(name) || mine.contains(sameName(newer)) || given.contains(sameName(newer)) || places.of(newer).isEmpty() || !QFileInfo(live(newer)).isFile())
            continue;
        given.insert(sameName(newer));
        const QString off = QFileInfo::exists(live(newer + kOff)) || mine.contains(sameName(newer + kOff)) ? freeName(newer) : newer + kOff;
        given.insert(sameName(off));
        want.files.append({ newer, QString(), QString(), std::nullopt });
        want.files.append({ off, live(newer), QString(), QString() });
        setAside.append({ newer, off });
    }
    return gather(grounds, want, which, setAside, stopped);
}

PackChange::Answer PackChange::putIn(const Grounds& grounds, const QString& which, const std::function<void(int done, int total)>& progress)
{
    std::optional<PackChange> change = read(grounds.root, which);
    if (!change || change->state != QLatin1String("ready"))
        return trouble(Trouble::Missing, which);
    const Working here(change->dir);
    const QDir root(grounds.root);
    Places places(grounds);

    // Looked at once more: it may have been ready for days, and the player was at their files meanwhile.
    FolderSwap::Plan plan;
    QSet<QString> comes;
    for (const File& file : std::as_const(change->files)) {
        const QString place = places.of(file.path);
        if (place.isEmpty())
            return trouble(Trouble::NotOurs, file.path);
        const std::optional<QString> is = sumOf(root.filePath(place), file.path);
        if (!is)
            return trouble(Trouble::InUse, file.path);
        if (*is != file.from)
            return trouble(Trouble::Changed, file.path);
        if (file.to.isEmpty()) {
            plan.gone.append(place);
            continue;
        }
        if (sumOf(QDir(change->newDir()).filePath(place), file.path) != std::optional<QString>(file.to))
            return trouble(Trouble::Missing, file.path);
        comes.insert(sameName(place));
    }
    if (cut())
        return trouble(Trouble::Stopped);
    change->state = QStringLiteral("swapping");
    if (!change->save())
        return trouble(Trouble::CannotWrite);

    plan.live = grounds.root;
    plan.staged = change->newDir();
    plan.leaveOut = [&comes](const QString& path) { return !comes.contains(sameName(path)); };
    plan.after = change->after;
    plan.after.insert(kMark, change->id);
    plan.progress = progress;
    plan.stopBefore = s_stopBefore;
    // There may be nothing to bring, only something to take away.
    QDir().mkpath(plan.staged);
    const QString why = FolderSwap::swap(plan);
    if (!why.isEmpty()) {
        if (s_stopBefore >= 0 && why == QLatin1String("stopped")) {
            s_stopBefore = 0;
            return trouble(Trouble::Stopped);
        }
        // swap() has put everything back, unless something holds one of the old files.
        if (FolderSwap::unfinished(grounds.root))
            return trouble(Trouble::HalfWay, {}, why);
        change->state = QStringLiteral("ready");
        change->save();
        return trouble(Trouble::NotPlaced, {}, why);
    }
    // The steps swap() counted, so that the tests go on behind them.
    if (s_stopBefore >= 0)
        s_stopBefore -= static_cast<int>(comes.size() * 2 + plan.gone.size() + 2);

    // The change is in. When its old files cannot be moved right now, InstanceReady asks again.
    if (!taken(grounds.root, plan.after) && s_stopBefore == 0)
        return trouble(Trouble::Stopped);
    Answer answer;
    answer.id = change->id;
    answer.kept = change->kept;
    return answer;
}

void PackChange::drop(const QString& instanceRoot, const QString& which)
{
    const std::optional<PackChange> change = read(instanceRoot, which);
    if (change && !isWorkedOn(change->dir) && (change->state == QLatin1String("ready") || change->state == QLatin1String("preparing")))
        QDir(change->dir).removeRecursively();
}

QList<PackChange> PackChange::all(const QString& instanceRoot)
{
    QList<PackChange> out;
    const QStringList names = QDir(workDir(instanceRoot)).entryList({ QStringLiteral("change-*") }, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
    for (const QString& name : names) {
        if (const std::optional<PackChange> change = read(instanceRoot, name))
            out.append(*change);
    }
    return out;
}

bool PackChange::canUndo(const QList<PackChange>& changes, const QString& which)
{
    // Two changes can be about the same mod, so they go back in the order they came.
    for (const PackChange& change : changes) {
        const bool in = change.state == QLatin1String("done") || change.state == QLatin1String("swapping");
        if (change.id == which)
            return change.state == QLatin1String("done") && change.undoOf.isEmpty();
        if (in && change.undoOf.isEmpty())
            return false;
    }
    return false;
}

bool PackChange::taken(const QString& instanceRoot, const QJsonObject& said)
{
    const QString which = said.value(kMark).toString();
    if (which.isEmpty())
        return true;
    bool leave = false;
    std::optional<PackChange> change = read(instanceRoot, which, &leave);
    if (!change) {
        // Held for a moment is worth asking again. Without its note the change is in all the same, and cannot be undone.
        KeptFile::State found = KeptFile::State::Missing;
        if (leave)
            (void)KeptFile::bytesOf(QDir(workDir(instanceRoot)).filePath(which + QStringLiteral("/change.json")), &found, 1);
        if (found == KeptFile::State::Unreadable)
            return false;
        qWarning() << "The note of the change" << which << "is gone, so it cannot be undone.";
        return true;
    }
    const QString old = swapFile(instanceRoot, "kept");
    if (QFileInfo::exists(old)) {
        if (cut())
            return false;
        // One rename, so the old files are in the one place or the other.
        QDir(change->keptDir()).removeRecursively();
        if (!FS::replaceFile(old, change->keptDir())) {
            qWarning() << "The old files of the change" << which << "are held by another program. They are taken later.";
            return false;
        }
    }
    if (cut())
        return false;
    if (change->state != QLatin1String("done")) {
        change->state = QStringLiteral("done");
        change->ended = QDateTime::currentMSecsSinceEpoch();
        if (!change->save())
            return false;
    }
    if (cut())
        return false;
    QDir(change->newDir()).removeRecursively();
    if (change->undoOf.isEmpty())
        return true;

    // What it took back is over, and with it both sets of files. What the player had changed lies beside its place.
    if (std::optional<PackChange> undone = read(instanceRoot, change->undoOf)) {
        if (cut())
            return false;
        if (undone->state != QLatin1String("undone")) {
            undone->state = QStringLiteral("undone");
            if (!undone->save())
                return false;
        }
        if (cut())
            return false;
        QDir(undone->keptDir()).removeRecursively();
    }
    if (cut())
        return false;
    QDir(change->keptDir()).removeRecursively();
    return true;
}

void PackChange::clean(const QString& instanceRoot)
{
    // Nothing moves while the files are exchanged, copied, or still have to go back.
    if (FolderSwap::underWay(instanceRoot) || FolderSwap::beingRead(instanceRoot) || QFileInfo::exists(swapFile(instanceRoot, "swap.json")) ||
        QFileInfo::exists(swapFile(instanceRoot, "done.json")))
        return;
    const QDir work(workDir(instanceRoot));
    const qint64 tooOld = QDateTime::currentDateTimeUtc().addDays(-kReadyDays).toMSecsSinceEpoch();
    int ready = 0;
    int undoable = 0;
    int notes = 0;
    for (const QString& name : work.entryList({ QStringLiteral("change-*") }, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed)) {
        const QString folder = work.filePath(name);
        if (isWorkedOn(folder))
            continue;
        bool leave = false;
        const std::optional<PackChange> change = read(instanceRoot, name, &leave);
        if (leave) {
            qWarning() << "The change" << name << "in" << instanceRoot << "cannot be read, so it is left alone";
            continue;
        }
        bool goes = !change;
        if (change) {
            if (change->state == QLatin1String("ready"))
                goes = change->made < tooOld || ++ready > kReady;
            else if (change->state == QLatin1String("done") && change->undoOf.isEmpty())
                goes = ++undoable > kUndoable;
            else if (change->state == QLatin1String("done") || change->state == QLatin1String("undone"))
                goes = ++notes > 2 * kUndoable;
            else
                goes = true;
        }
        if (goes)
            QDir(folder).removeRecursively();
    }
}

}  // namespace Updates
