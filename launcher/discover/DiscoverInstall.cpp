// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverInstall.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLocale>
#include <QStorageInfo>
#include <QTimer>
#include <QtConcurrentRun>

#include <algorithm>

#include "Application.h"
#include "FileSystem.h"
#include "minecraft/mod/MetadataHandler.h"
#include "minecraft/runtime/ModCheck.h"
#include "modplatform/helpers/HashUtils.h"
#include "minecraft/FolderSwap.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#include "net/ApiRequest.h"
#include "net/ChecksumValidator.h"
#include "net/SizeValidator.h"

#ifdef Q_OS_WIN32
#include <windows.h>
#endif

namespace Discovery {

namespace {

QString say(const char* text)
{
    return QCoreApplication::translate("Discover", text);
}

bool hasHash(const ModPlatform::IndexedVersion& version)
{
    return !version.hashType.isEmpty() && !version.hash.isEmpty();
}

void addValidator(Net::Request* action, const ModPlatform::IndexedVersion& version)
{
    if (version.fileSize > 0)
        action->addValidator(new Net::SizeValidator(version.fileSize));
    if (!hasHash(version))
        return;
    switch (Hashing::algorithmFromString(version.hashType)) {
        case Hashing::Algorithm::Md5:
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Md5, version.hash));
            break;
        case Hashing::Algorithm::Sha1:
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, version.hash));
            break;
        case Hashing::Algorithm::Sha256:
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha256, version.hash));
            break;
        case Hashing::Algorithm::Sha512:
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha512, version.hash));
            break;
        default:
            break;
    }
}

const QString kOff = QStringLiteral(".disabled");

// The name a file gets when it is switched off to make room. An older copy that was switched off before stays as well.
QString freeOffName(const QDir& folder, const QString& name)
{
    QString out = name + kOff;
    const QFileInfo parts(name);
    for (int n = 2; folder.exists(out); n++)
        out = QStringLiteral("%1 (%2).%3").arg(parts.completeBaseName(), QString::number(n), parts.suffix()) + kOff;
    return out;
}

// A file of a folder as the swap names it.
QString relativeTo(const QString& root, const QString& folder, const QString& name)
{
    // A name from a site is a name, never a path.
    if (name.isEmpty() || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')))
        return {};
    return QDir(root).relativeFilePath(QDir(folder).filePath(name));
}

QString entryName(const QString& slug)
{
    return slug.endsWith(QLatin1String(".pw.toml")) ? slug : slug + QLatin1String(".pw.toml");
}

struct Entry {
    Metadata::ModStruct created;
    Metadata::ModStruct previous;
    // The file it takes the place of, and whether that one was switched off.
    QString before;
    bool wasOff = false;
};

// What the .index is going to say about a step's file.
Entry entryFor(const InstallStep& step)
{
    const QDir indexDir(step.indexDir);
    const QDir folder(step.folder);
    ModPlatform::IndexedPack pack = step.pack;
    ModPlatform::IndexedVersion version = step.version;
    Entry out;
    out.previous = Metadata::get(indexDir, pack.addonId);
    if (pack.slug.isEmpty())
        pack.slug = out.previous.isValid() ? out.previous.slug : pack.addonId.toString();
    if (!out.previous.isValid() && !step.previousFile.isEmpty())
        out.previous = Metadata::forFile(indexDir, step.previousFile);
    // Both sites can use one short name. The entry of the other one's file is not this one's to write over.
    if (!out.previous.isValid() && indexDir.exists(entryName(pack.slug))) {
        const auto other = Metadata::get(indexDir, pack.slug);
        const bool another = other.isValid() && (other.provider != pack.provider || other.projectId.toString() != pack.addonId.toString());
        if (another && other.filename != version.fileName && (folder.exists(other.filename) || folder.exists(other.filename + kOff)))
            pack.slug += pack.provider == ModPlatform::ResourceProvider::FLAME ? QStringLiteral("-curseforge") : QStringLiteral("-modrinth");
    }
    out.created = Metadata::create(indexDir, pack, version);
    out.created.packOrigin = out.previous.packOrigin.isEmpty() ? step.packOrigin : out.previous.packOrigin;
    out.created.userUpdated = step.userUpdated || out.previous.userUpdated || (out.previous.isValid() && out.previous.fileId != version.fileId);
    out.before = out.previous.isValid() ? out.previous.filename : step.previousFile;
    out.wasOff = !out.before.isEmpty() && folder.exists(out.before + kOff) && !folder.exists(out.before);
    return out;
}

bool isEntryOf(const Metadata::ModStruct& saved, const Metadata::ModStruct& wanted)
{
    return saved.isValid() && saved.fileId.toString() == wanted.fileId.toString() && saved.filename == wanted.filename;
}

void hideIndex([[maybe_unused]] const QString& path)
{
#ifdef Q_OS_WIN32
    const QDir dir(path);
    if (dir.dirName().startsWith(QLatin1Char('.'))) {
        const std::wstring wide = dir.path().toStdWString();
        SetFileAttributesW(wide.c_str(), FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED);
    }
#endif
}

QString stillHalfWay()
{
    return say(QT_TRANSLATE_NOOP("Discover", "An earlier change to this instance stopped halfway, and a file that has to go back is held by another program. Close the game, then try again."));
}

QString swapProblem(ContentSwap::Trouble trouble, const QString& file)
{
    if (trouble == ContentSwap::Trouble::InUse)
        return say(QT_TRANSLATE_NOOP("Discover", "%1 is in use, most likely by the game. Close the game, then try again. Nothing was changed.")).arg(file);
    if (trouble == ContentSwap::Trouble::Gone)
        return say(QT_TRANSLATE_NOOP("Discover", "%1 was taken away right after it arrived, most likely by a virus scanner. Nothing was changed.")).arg(file);
    return say(QT_TRANSLATE_NOOP("Discover", "The new files could not be put in place. Check that the drive has room, then try again. Nothing was changed."));
}

}  // namespace

QString downloadProblem(const QString& title, int status, const QString& raw)
{
    if (status == 403 || status == 404)
        return say(QT_TRANSLATE_NOOP("Discover", "%1 is not available for download from here (error %2).")).arg(title, QString::number(status));
    if (status == 429)
        return say(QT_TRANSLATE_NOOP("Discover", "The download of %1 was refused because of too many requests. Try again in a minute.")).arg(title);
    if (status >= 500)
        return say(QT_TRANSLATE_NOOP("Discover", "The server holding %1 had an error (%2). It usually clears up within minutes.")).arg(title, QString::number(status));
    if (raw.contains(QLatin1String("checksum"), Qt::CaseInsensitive) || raw.contains(QLatin1String("hash"), Qt::CaseInsensitive))
        return say(QT_TRANSLATE_NOOP("Discover", "The download of %1 did not match its checksum, so it was thrown away.")).arg(title);
    if (status <= 0)
        return say(QT_TRANSLATE_NOOP("Discover", "%1 could not be downloaded. Check your connection.")).arg(title);
    if (status < 400)
        return say(QT_TRANSLATE_NOOP("Discover", "The download of %1 broke off before all of it was here. Check your connection, then try again.")).arg(title);
    return say(QT_TRANSLATE_NOOP("Discover", "%1 could not be downloaded (error %2).")).arg(title, QString::number(status));
}

QString freeInstanceName(const QString& wanted, const QStringList& taken)
{
    auto used = [&taken](const QString& name) { return taken.contains(name, Qt::CaseInsensitive); };
    if (!used(wanted))
        return wanted;
    for (int n = 2;; n++) {
        const QString next = QStringLiteral("%1 (%2)").arg(wanted, QString::number(n));
        if (!used(next))
            return next;
    }
}

QString updatedInstanceName(const QString& name, const QString& oldVersion, const QString& newVersion)
{
    if (oldVersion.isEmpty() || newVersion.isEmpty())
        return name;
    const auto digitAt = [&name](qsizetype i) { return i >= 0 && i < name.size() && name.at(i).isDigit(); };
    const auto letterAt = [&name](qsizetype i) { return i >= 0 && i < name.size() && name.at(i).isLetter(); };
    const auto dotAt = [&name](qsizetype i) { return i >= 0 && i < name.size() && name.at(i) == QLatin1Char('.'); };
    const auto whole = [&](qsizetype from, qsizetype to) {
        // Only the v of "v1.2" may touch it: the 9 of "ATM9" is part of the name.
        const bool v = from > 0 && name.at(from - 1).toLower() == QLatin1Char('v') && !letterAt(from - 2) && !digitAt(from - 2);
        const bool before = digitAt(from - 1) || (dotAt(from - 1) && digitAt(from - 2)) || (letterAt(from - 1) && !v);
        const bool after = digitAt(to) || letterAt(to) || (dotAt(to) && digitAt(to + 1));
        return !before && !after;
    };
    QString out;
    qsizetype done = 0;
    qsizetype at = name.indexOf(oldVersion);
    while (at >= 0) {
        const qsizetype end = at + oldVersion.size();
        if (whole(at, end)) {
            out += name.mid(done, at - done) + newVersion;
            done = end;
        }
        at = name.indexOf(oldVersion, end);
    }
    return out + name.mid(done);
}

FilesTask::FilesTask(QList<InstallStep> steps, const QString& gameVersion, const QString& loader)
    : m_steps(std::move(steps)), m_gameVersion(gameVersion), m_loader(loader)
{}

void FilesTask::setInstance(const QString& instanceRoot, const QString& gameRoot)
{
    m_instanceRoot = instanceRoot;
    m_gameRoot = gameRoot;
}

bool FilesTask::abort()
{
    if (m_over)
        return true;
    m_over = true;
    const auto end = [this] {
        letGo();
        emitAborted();
    };
    QList<int> here;
    if (m_job) {
        const bool fetching = m_job->isRunning();
        m_job->disconnect(this);
        m_job->abort();
        if (fetching)
            here = arrived({});
    }
    // Something is being copied into the folder that goes, on another thread. The next one may not have the instance
    // before that is over.
    if (m_storing && m_storing->isRunning()) {
        connect(m_storing.get(), &Task::finished, this, end);
        m_storing->abort();
        return true;
    }
    if (here.isEmpty()) {
        end();
        return true;
    }
    // Whoever stops a long download and comes back later only waits for the rest of it.
    m_storing.reset(new ContentCache::KeepTask(wanted(here)));
    connect(m_storing.get(), &Task::finished, this, end);
    m_storing->start();
    return true;
}

// The files that came whole, each under its own hash. A download has its name only once all of it is here and right.
QList<int> FilesTask::arrived(const QSet<int>& missing) const
{
    QList<int> out;
    for (int i = 0; i < m_steps.size() && i < m_places.size(); i++) {
        const InstallStep& step = m_steps.at(i);
        if (!m_pooled.value(i) && !missing.contains(i) && step.local.isEmpty() && hasHash(step.version) && QFile::exists(m_places.at(i).staged))
            out.append(i);
    }
    return out;
}

QList<ContentCache::Wanted> FilesTask::wanted(const QList<int>& steps) const
{
    QList<ContentCache::Wanted> out;
    for (const int i : steps)
        out.append({ m_places.at(i).staged, m_steps.at(i).version.hashType, m_steps.at(i).version.hash });
    return out;
}

void FilesTask::letGo()
{
    for (const auto& swap : std::as_const(m_swaps))
        swap->discard();
    if (!m_instanceRoot.isEmpty())
        ModrinthShared::PackTurn::get()->done(this);
}

void FilesTask::failWith(const QString& reason)
{
    if (m_over)
        return;
    m_over = true;
    letGo();
    emitFailed(reason);
}

void FilesTask::executeTask()
{
    setStatus(tr("Downloading"));
    if (m_instanceRoot.isEmpty()) {
        gather();
        return;
    }
    // A shared pack that is updating right now works on the same files. This comes after it.
    if (ModrinthShared::PackTurn::get()->take(m_instanceRoot, this, [this] { gather(); }))
        setStatus(tr("Waiting for this instance's update"));
}

// A folder kept somewhere else (data packs for every world) is a place of its own.
QString FilesTask::rootOf(const QString& folder) const
{
    const bool inside = !m_gameRoot.isEmpty() && !ContentSwap::clean(QDir(m_gameRoot).relativeFilePath(folder)).isEmpty();
    return QDir::cleanPath(inside ? m_gameRoot : folder);
}

std::shared_ptr<ContentSwap> FilesTask::swapFor(const QString& root)
{
    if (!m_swaps.contains(root))
        m_swaps.insert(root, std::make_shared<ContentSwap>(root));
    return m_swaps.value(root);
}

bool FilesTask::worldsThere() const
{
    return std::all_of(m_steps.cbegin(), m_steps.cend(), [](const InstallStep& step) { return step.world.isEmpty() || QFileInfo::exists(QDir(step.world).filePath(QStringLiteral("level.dat"))); });
}

void FilesTask::gather()
{
    if (m_over)
        return;
    setStatus(tr("Downloading"));
    // Deleted meanwhile: its folder must not come back with one mod in it, or the bin could not give it back.
    if (!m_instanceRoot.isEmpty() && !QDir(m_instanceRoot).exists()) {
        failWith(tr("The instance this was going into is no longer in the library."));
        return;
    }
    if (!worldsThere()) {
        failWith(tr("The world this was going into is no longer there."));
        return;
    }
    for (int i = 0; i < m_steps.size(); i++) {
        const InstallStep& step = m_steps.at(i);
        if (!FS::ensureFolderPathExists(step.folder)) {
            failWith(tr("The folder %1 could not be created.").arg(step.folder));
            return;
        }
        Place place;
        place.root = rootOf(step.folder);
        place.swap = swapFor(place.root);
        if (place.swap->blocked()) {
            failWith(stillHalfWay());
            return;
        }
        place.staged = place.swap->incoming(relativeTo(place.root, step.folder, step.version.fileName));
        m_places.append(place);
        m_pooled.append(false);
        if (place.staged.isEmpty()) {
            failWith(tr("%1 could not be saved in %2.").arg(step.version.fileName, step.folder));
            return;
        }
    }

    QList<int> toGet;
    QList<ContentCache::Wanted> wanted;
    for (int i = 0; i < m_steps.size(); i++) {
        const InstallStep& step = m_steps.at(i);
        const QString path = m_places.at(i).staged;
        if (!step.local.isEmpty()) {
            QFile::remove(path);
            if (!QFile::copy(step.local, path)) {
                failWith(tr("%1 could not be copied into the instance.").arg(step.version.fileName));
                return;
            }
            continue;
        }
        toGet.append(i);
        if (hasHash(step.version))
            wanted.append({ path, step.version.hashType, step.version.hash });
    }
    if (wanted.isEmpty()) {
        download(toGet);
        return;
    }
    // Another instance may already hold these exact files. Each is read whole on its way, so not on this thread.
    auto* taking = new ContentCache::TakeTask(wanted);
    m_storing.reset(taking);
    connect(taking, &Task::finished, this, [this, taking, toGet] {
        if (m_over)
            return;
        QList<int> left;
        for (const int i : toGet) {
            if (taking->taken().contains(m_places.at(i).staged))
                m_pooled[i] = true;
            else
                left.append(i);
        }
        download(left);
    });
    taking->start();
}

void FilesTask::download(const QList<int>& steps)
{
    if (steps.isEmpty()) {
        finishFiles();
        return;
    }
    // Said before anything is fetched, and not after most of it is here.
    QHash<QString, qint64> needs;
    for (const int i : steps)
        needs[QStorageInfo(QFileInfo(m_places.at(i).staged).path()).rootPath()] += m_steps.at(i).version.fileSize;
    for (auto one = needs.cbegin(); one != needs.cend(); ++one) {
        const QStorageInfo drive(one.key());
        if (one.value() > 0 && drive.isValid() && drive.isReady() && drive.bytesAvailable() >= 0 && drive.bytesAvailable() < one.value()) {
            failWith(tr("This needs %1, and %2 has only %3 left. Free some space, then try again. Nothing was changed.")
                         .arg(QLocale().formattedDataSize(one.value()), QDir::toNativeSeparators(one.key()), QLocale().formattedDataSize(drive.bytesAvailable())));
            return;
        }
    }
    m_job.reset(new NetJob(QStringLiteral("Discover files"), APPLICATION->network()));
    // The page reports a failure itself; the older retry window must not open.
    m_job->setAskRetry(false);
    for (const int i : steps) {
        const InstallStep& step = m_steps.at(i);
        Net::ModrinthDownloadMeta meta{ .reason = step.dependency ? QStringLiteral("dependency") : QStringLiteral("standalone"),
                                        .gameVersion = m_gameVersion,
                                        .loader = m_loader,
                                        .dependentOn = step.dependentOn };
        auto action = Net::ApiRequest::makeFile(step.version.downloadUrl, m_places.at(i).staged, Net::Request::Option::NoOptions, meta);
        addValidator(action.get(), step.version);
        m_stepOf.insert(action.get(), i);
        m_job->addNetAction(action);
    }
    connect(m_job.get(), &NetJob::progress, this, [this](qint64 current, qint64 total) { setProgress(current, total); });
    connect(m_job.get(), &NetJob::succeeded, this, &FilesTask::finishFiles);
    connect(m_job.get(), &NetJob::failed, this, &FilesTask::failDownload);
    m_job->start();
}

void FilesTask::keepInStore(const QList<int>& steps, std::function<void()> then)
{
    if (steps.isEmpty()) {
        then();
        return;
    }
    m_storing.reset(new ContentCache::KeepTask(wanted(steps)));
    connect(m_storing.get(), &Task::finished, this, [this, then = std::move(then)] {
        if (!m_over)
            then();
    });
    m_storing->start();
}

void FilesTask::failDownload(const QString& reason)
{
    if (m_over)
        return;
    QSet<int> missing;
    for (Net::Request* request : m_job->getFailedActions()) {
        Failure failure;
        failure.step = m_stepOf.value(request, -1);
        failure.status = request ? request->replyStatusCode() : 0;
        failure.problem = request ? request->sinkProblem() : QString();
        missing.insert(failure.step);
        m_failures.append(failure);
    }
    // Said by whatever would not take the file, which is what the player can do something about.
    const auto here = std::find_if(m_failures.cbegin(), m_failures.cend(), [](const Failure& failure) { return !failure.problem.isEmpty(); });
    QString why;
    if (here != m_failures.cend()) {
        why = here->problem;
    } else {
        const int first = m_failures.isEmpty() ? -1 : m_failures.constFirst().step;
        const QString title = first >= 0 ? m_steps.at(first).title : tr("A file");
        why = downloadProblem(title, m_failures.isEmpty() ? 0 : m_failures.constFirst().status, reason);
    }
    // What did arrive is kept for the next try, in the store and not in the instance.
    keepInStore(arrived(missing), [this, why] { failWith(why); });
}

void FilesTask::finishFiles()
{
    if (m_over)
        return;
    QList<int> fresh;
    for (int i = 0; i < m_steps.size(); i++) {
        if (!m_pooled.value(i) && hasHash(m_steps.at(i).version))
            fresh.append(i);
    }
    checkLocal([this, fresh] { keepInStore(fresh, [this] { lookForTwins(); }); });
}

void FilesTask::checkLocal(std::function<void()> then)
{
    struct One {
        QString path;
        QString hashType;
        QString hash;
        QString title;
    };
    QList<One> all;
    for (int i = 0; i < m_steps.size(); i++) {
        const InstallStep& step = m_steps.at(i);
        if (!step.local.isEmpty() && hasHash(step.version) && Hashing::algorithmFromString(step.version.hashType) != Hashing::Algorithm::Unknown)
            all.append({ m_places.at(i).staged, step.version.hashType, step.version.hash, step.title });
    }
    if (all.isEmpty()) {
        then();
        return;
    }
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, then = std::move(then)] {
        watcher->deleteLater();
        if (m_over)
            return;
        if (const QString wrong = watcher->result(); !wrong.isEmpty())
            failWith(tr("The file you downloaded for %1 is not the one that was asked for. Download it again from its page. Nothing was changed.").arg(wrong));
        else
            then();
    });
    watcher->setFuture(QtConcurrent::run([all]() -> QString {
        for (const One& one : all) {
            if (Hashing::hash(one.path, Hashing::algorithmFromString(one.hashType)).compare(one.hash, Qt::CaseInsensitive) != 0)
                return one.title;
        }
        return {};
    }));
}

// One mod can be there from the other site, under another file name, or put in by hand, and two favorites can need
// the same one from two sites. Only the mod's own id says that it is the same, and that is known now that the file
// is here. Something needed is left as it is there; the one that was asked for takes the place of what is there.
void FilesTask::lookForTwins()
{
    struct Asked {
        int step;
        QString file;
        QString folder;
        bool dependency;
        bool known;
        QString name;
        QString before;
        bool switchOff;
        QStringList portalPut;
    };
    QList<Asked> asked;
    for (int i = 0; i < m_steps.size(); i++) {
        const InstallStep& step = m_steps.at(i);
        if (step.version.fileName.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive))
            asked.append({ i, m_places.at(i).staged, step.folder, step.dependency, !step.previousFile.isEmpty(), step.version.fileName, step.previousFile, step.switchOff, step.portalPut });
    }
    if (asked.isEmpty()) {
        putIn({});
        return;
    }
    // What was asked for comes first, so of two in one install it is the one that stays.
    std::stable_sort(asked.begin(), asked.end(), [](const Asked& a, const Asked& b) { return !a.dependency && b.dependency; });
    auto* watcher = new QFutureWatcher<Twins>(this);
    connect(watcher, &QFutureWatcher<Twins>::finished, this, [this, watcher] {
        watcher->deleteLater();
        putIn(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([asked, loader = m_loader] {
        Twins out;
        QHash<QString, QList<Runtime::ModFile>> folders;
        QList<QPair<QString, Runtime::JarSays>> coming;
        for (const Asked& one : asked) {
            const Runtime::JarSays says = Runtime::readJar(one.file);
            const bool twice = std::any_of(coming.cbegin(), coming.cend(), [&](const auto& earlier) { return earlier.first == one.folder && Runtime::sameMod(earlier.second, says, loader); });
            if (twice) {
                out.doubles.insert(one.step);
                continue;
            }
            coming.append({ one.folder, says });
            if (!one.known) {
                if (!folders.contains(one.folder))
                    folders.insert(one.folder, Runtime::readModFolder(one.folder));
                // One that is on says more than one that is off.
                for (const Runtime::ModFile& file : folders.value(one.folder)) {
                    if (Runtime::sameMod(file.says, says, loader) && (file.on || !out.there.contains(one.step)))
                        out.there.insert(one.step, { file.fileName, !file.on });
                }
            }
            if (one.switchOff && !one.portalPut.isEmpty()) {
                for (const QString& name : QStringList{ one.name, one.before, out.there.value(one.step).fileName }) {
                    const QString path = QDir(one.folder).filePath(name);
                    if (!name.isEmpty() && QFileInfo(path).isFile() && one.portalPut.contains(Hashing::hash(path, Hashing::Algorithm::Sha1), Qt::CaseInsensitive))
                        out.ours.insert(path);
                }
            }
        }
        return out;
    }));
}

void FilesTask::putIn(const Twins& twins)
{
    if (m_over)
        return;
    QStringList indexDirs;
    for (int i = 0; i < m_steps.size(); i++) {
        InstallStep& step = m_steps[i];
        const Place& place = m_places.at(i);
        const auto rel = [&](const QString& name) { return relativeTo(place.root, step.folder, name); };
        const auto entryRel = [&](const QString& name) { return relativeTo(place.root, step.indexDir, name); };
        const QString name = step.version.fileName;
        const auto twin = twins.there.constFind(i);
        if (twins.doubles.contains(i) || (step.dependency && twin != twins.there.cend())) {
            place.swap->drop(rel(name));
            m_alreadyThere.append(step.title);
            if (twin != twins.there.cend() && twin->off)
                m_wake.append({ step.folder, twin->fileName, step.title });
            continue;
        }
        if (twin != twins.there.cend())
            step.previousFile = twin->fileName;
        Entry entry = entryFor(step);
        const QString staged = entry.created.isValid() ? place.swap->incoming(entryRel(entryName(entry.created.slug))) : QString();
        bool written = false;
        if (!staged.isEmpty()) {
            const QDir dir(QFileInfo(staged).path());
            Metadata::update(dir, entry.created);
            written = QFile::exists(staged) && isEntryOf(Metadata::get(dir, entry.created.slug), entry.created);
        }
        if (!written) {
            failWith(tr("Portal could not write down where %1 came from, so nothing was changed. Check that the drive has room, then try again.").arg(step.title));
            return;
        }
        if (entry.previous.isValid() && entryName(entry.previous.slug) != entryName(entry.created.slug))
            place.swap->remove(entryRel(entryName(entry.previous.slug)));
        if (step.switchOff) {
            const QDir folder(step.folder);
            QStringList making{ name, entry.before };
            making.removeDuplicates();
            for (const QString& old : std::as_const(making)) {
                if (old.isEmpty() || !folder.exists(old))
                    continue;
                if (!twins.ours.contains(folder.filePath(old)))
                    place.swap->rename(rel(old), rel(freeOffName(folder, old)));
                else if (old != name)
                    place.swap->remove(rel(old));
            }
        } else if (!entry.before.isEmpty() && entry.before != name) {
            place.swap->remove(rel(entry.before));
            place.swap->remove(rel(entry.before + kOff));
        }
        // Switched off stays switched off, unless it was asked for as something the instance did not have.
        if (entry.wasOff && !step.switchOff && twin == twins.there.cend() && !place.swap->landAs(rel(name), rel(name + kOff))) {
            failWith(tr("%1 could not be saved in %2.").arg(name, step.folder));
            return;
        }
        if (!indexDirs.contains(step.indexDir))
            indexDirs.append(step.indexDir);
    }

    for (const Wake& wake : std::as_const(m_wake)) {
        const QDir folder(wake.folder);
        if (folder.exists(wake.fileName) || !folder.exists(wake.fileName + kOff))
            continue;
        const QString root = rootOf(wake.folder);
        if (swapFor(root)->blocked()) {
            failWith(stillHalfWay());
            return;
        }
        swapFor(root)->rename(relativeTo(root, wake.folder, wake.fileName + kOff), relativeTo(root, wake.folder, wake.fileName));
        if (!m_woken.contains(wake.title))
            m_woken.append(wake.title);
    }
    for (const Wake& rest : std::as_const(m_rest)) {
        const QDir folder(rest.folder);
        if (!folder.exists(rest.fileName) || folder.exists(rest.fileName + kOff))
            continue;
        const QString root = rootOf(rest.folder);
        if (swapFor(root)->blocked()) {
            failWith(stillHalfWay());
            return;
        }
        swapFor(root)->rename(relativeTo(root, rest.folder, rest.fileName), relativeTo(root, rest.folder, rest.fileName + kOff));
    }

    change(indexDirs);
}

void FilesTask::change(const QStringList& indexDirs)
{
    if (m_over)
        return;
    // Whoever copies or packs this instance right now gets it as it was when they began.
    if (!m_instanceRoot.isEmpty() && FolderSwap::beingRead(m_instanceRoot)) {
        setStatus(tr("Waiting for a copy of the instance to finish"));
        QTimer::singleShot(1000, this, [this, indexDirs] { change(indexDirs); });
        return;
    }
    // A long download, or a file fetched by hand, leaves time to delete a world.
    if (!worldsThere()) {
        failWith(tr("The world this was going into is no longer there."));
        return;
    }
    for (const auto& swap : std::as_const(m_swaps)) {
        QString file;
        const ContentSwap::Trouble trouble = swap->isEmpty() ? ContentSwap::Trouble::None : swap->apply(&file);
        if (trouble == ContentSwap::Trouble::None)
            continue;
        // Those that went in before this one go back as well.
        bool back = trouble != ContentSwap::Trouble::HalfWay;
        for (auto it = m_swaps.cbegin(); it != m_swaps.cend(); ++it)
            back = ContentSwap::recover(it.key()) != ContentSwap::Recovered::Stuck && back;
        failWith(back ? swapProblem(trouble, QFileInfo(file).fileName()) : stillHalfWay());
        return;
    }
    for (const auto& swap : std::as_const(m_swaps)) {
        if (!swap->isEmpty() && !swap->keep()) {
            failWith(swap->blocked() ? stillHalfWay() : swapProblem(ContentSwap::Trouble::CannotWrite, {}));
            return;
        }
    }
    for (const QString& dir : std::as_const(indexDirs))
        hideIndex(dir);
    m_over = true;
    letGo();
    emitSucceeded();
}

bool writeIndexEntry(const InstallStep& step)
{
    const QDir indexDir(step.indexDir);
    if (!FS::ensureFolderPathExists(indexDir.path()))
        return false;
    hideIndex(step.indexDir);
    Entry entry = entryFor(step);
    if (!entry.created.isValid())
        return false;
    Metadata::update(indexDir, entry.created);
    if (!isEntryOf(Metadata::get(indexDir, entry.created.slug), entry.created))
        return false;
    bool gone = true;
    const QString name = step.version.fileName;
    const QDir folder(step.folder);
    if (!entry.before.isEmpty() && entry.before != name) {
        for (const QString& old : QStringList{ entry.before, entry.before + kOff })
            gone = (!folder.exists(old) || QFile::remove(folder.filePath(old))) && gone;
    }
    if (entry.wasOff)
        QFile::rename(folder.filePath(name), folder.filePath(name + kOff));
    if (entry.previous.isValid() && entryName(entry.previous.slug) != entryName(entry.created.slug))
        Metadata::remove(indexDir, entry.previous.slug);
    return gone;
}

}  // namespace Discovery
