// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverInstall.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QtConcurrentRun>

#include <algorithm>

#include "Application.h"
#include "FileSystem.h"
#include "minecraft/mod/MetadataHandler.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/tasks/LocalModParseTask.h"
#include "modplatform/helpers/HashUtils.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"
#include "net/ApiRequest.h"
#include "net/ChecksumValidator.h"
#include "net/ContentCache.h"

#ifdef Q_OS_WIN32
#include <windows.h>
#endif

namespace Discovery {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("Discover", text);
}

bool hasHash(const ModPlatform::IndexedVersion& version)
{
    return !version.hashType.isEmpty() && !version.hash.isEmpty();
}

void addValidator(Net::Request* action, const ModPlatform::IndexedVersion& version)
{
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

// The id the loader knows a mod by, from inside the jar.
QString modIdOf(const QString& path)
{
    Mod mod{ QFileInfo(path) };
    return ModUtils::process(mod) ? mod.modId() : QString();
}

QString stillHalfWay()
{
    return tr("An earlier change to this instance stopped half way, and a file that has to go back is held by another program. Close the game, then try again.");
}

QString swapProblem(ContentSwap::Trouble trouble, const QString& file)
{
    if (trouble == ContentSwap::Trouble::InUse)
        return tr("%1 is in use, most likely by the game. Close the game, then try again. Nothing was changed.").arg(file);
    if (trouble == ContentSwap::Trouble::Gone)
        return tr("%1 was taken away right after it arrived, most likely by a virus scanner. Nothing was changed.").arg(file);
    return tr("The new files could not be put in place. Check that the drive has room, then try again. Nothing was changed.");
}

}  // namespace

QString downloadProblem(const QString& title, int status, const QString& raw)
{
    if (status == 403 || status == 404)
        return tr("%1 is not available for download from here (error %2).").arg(title).arg(status);
    if (status == 429)
        return tr("The download of %1 was refused because of too many requests. Try again in a minute.").arg(title);
    if (status >= 500)
        return tr("The server holding %1 had an error (%2). It usually clears up within minutes.").arg(title).arg(status);
    if (raw.contains(QLatin1String("checksum"), Qt::CaseInsensitive) || raw.contains(QLatin1String("hash"), Qt::CaseInsensitive))
        return tr("The download of %1 did not match its checksum, so it was thrown away.").arg(title);
    if (status == 0)
        return tr("%1 could not be downloaded. Check your connection.").arg(title);
    return tr("%1 could not be downloaded (error %2).").arg(title).arg(status);
}

QString freeInstanceName(const QString& wanted, const QStringList& taken)
{
    auto used = [&taken](const QString& name) { return taken.contains(name, Qt::CaseInsensitive); };
    if (!used(wanted))
        return wanted;
    for (int n = 2;; n++) {
        const QString next = QStringLiteral("%1 (%2)").arg(wanted).arg(n);
        if (!used(next))
            return next;
    }
}

QString updatedInstanceName(const QString& name, const QString& oldVersion, const QString& newVersion)
{
    // QString::replace with an empty needle puts the new text between every letter.
    if (oldVersion.isEmpty() || newVersion.isEmpty() || !name.contains(oldVersion))
        return name;
    return QString(name).replace(oldVersion, newVersion);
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
    if (m_job) {
        m_job->disconnect(this);
        m_job->abort();
    }
    letGo();
    emitAborted();
    return true;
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

void FilesTask::gather()
{
    if (m_over)
        return;
    setStatus(tr("Downloading"));
    for (int i = 0; i < m_steps.size(); i++) {
        const InstallStep& step = m_steps.at(i);
        if (!FS::ensureFolderPathExists(step.folder)) {
            failWith(tr("The folder %1 could not be created.").arg(step.folder));
            return;
        }
        // A folder kept somewhere else (data packs for every world) is a place of its own.
        Place place;
        const bool inside = !m_gameRoot.isEmpty() && !ContentSwap::clean(QDir(m_gameRoot).relativeFilePath(step.folder)).isEmpty();
        place.root = QDir::cleanPath(inside ? m_gameRoot : step.folder);
        if (!m_swaps.contains(place.root))
            m_swaps.insert(place.root, std::make_shared<ContentSwap>(place.root));
        place.swap = m_swaps.value(place.root);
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
        // Another instance may already hold this exact file.
        if (hasHash(step.version)) {
            const QString cached = ContentCache::find(step.version.hashType, step.version.hash);
            if (!cached.isEmpty() && ContentCache::deploy(cached, path, step.version.hashType, step.version.hash)) {
                m_pooled[i] = true;
                continue;
            }
        }
        if (!m_job) {
            m_job.reset(new NetJob(QStringLiteral("Discover files"), APPLICATION->network()));
            // The page reports a failure itself; the older retry window must not open.
            m_job->setAskRetry(false);
        }
        Net::ModrinthDownloadMeta meta{ .reason = step.dependency ? QStringLiteral("dependency") : QStringLiteral("standalone"),
                                        .gameVersion = m_gameVersion,
                                        .loader = m_loader,
                                        .dependentOn = step.dependentOn };
        auto action = Net::ApiRequest::makeFile(step.version.downloadUrl, path, Net::Request::Option::NoOptions, meta);
        addValidator(action.get(), step.version);
        m_stepOf.insert(action.get(), i);
        m_job->addNetAction(action);
    }
    if (!m_job) {
        finishFiles();
        return;
    }

    connect(m_job.get(), &NetJob::progress, this, [this](qint64 current, qint64 total) { setProgress(current, total); });
    connect(m_job.get(), &NetJob::succeeded, this, &FilesTask::finishFiles);
    connect(m_job.get(), &NetJob::failed, this, [this](const QString& reason) {
        QSet<int> missing;
        for (Net::Request* request : m_job->getFailedActions()) {
            Failure failure;
            failure.step = m_stepOf.value(request, -1);
            failure.status = request ? request->replyStatusCode() : 0;
            missing.insert(failure.step);
            m_failures.append(failure);
        }
        // What did arrive is kept for the next try, in the store and not in the instance.
        for (int i = 0; i < m_steps.size(); i++) {
            const InstallStep& step = m_steps.at(i);
            if (!m_pooled.value(i) && !missing.contains(i) && step.local.isEmpty() && hasHash(step.version) && QFile::exists(m_places.at(i).staged))
                ContentCache::store(step.version.hashType, step.version.hash, m_places.at(i).staged);
        }
        const int first = m_failures.isEmpty() ? -1 : m_failures.constFirst().step;
        const QString title = first >= 0 ? m_steps.at(first).title : tr("A file");
        failWith(downloadProblem(title, m_failures.isEmpty() ? 0 : m_failures.constFirst().status, reason));
    });
    m_job->start();
}

void FilesTask::finishFiles()
{
    if (m_over)
        return;
    for (int i = 0; i < m_steps.size(); i++) {
        const InstallStep& step = m_steps.at(i);
        if (!m_pooled.value(i) && hasHash(step.version))
            ContentCache::store(step.version.hashType, step.version.hash, m_places.at(i).staged);
    }
    lookForTwins();
}

// A mod that needs Fabric API names it by one site's number, and the instance may have it from the other site.
// Only the mod's own id says that it is the same one, and that is known now that the file is here.
void FilesTask::lookForTwins()
{
    QHash<int, QString> asked;
    QHash<QString, QStringList> have;
    for (int i = 0; i < m_steps.size(); i++) {
        const InstallStep& step = m_steps.at(i);
        if (!step.dependency || !step.previousFile.isEmpty() || !step.version.fileName.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive))
            continue;
        asked.insert(i, m_places.at(i).staged);
        if (have.contains(step.folder))
            continue;
        // One with a record from the same site was looked for by its number already.
        QSet<QString> known;
        const QDir index(step.indexDir);
        for (const QString& entry : index.entryList({ QStringLiteral("*.pw.toml") }, QDir::Files)) {
            const auto mod = Metadata::get(index, entry);
            if (mod.isValid() && mod.provider == step.pack.provider)
                known.insert(mod.filename);
        }
        QStringList& files = have[step.folder];
        for (const QFileInfo& file : QDir(step.folder).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files)) {
            if (!known.contains(file.fileName()))
                files.append(file.filePath());
        }
    }
    const bool any = std::any_of(have.cbegin(), have.cend(), [](const QStringList& files) { return !files.isEmpty(); });
    if (asked.isEmpty() || !any) {
        putIn({});
        return;
    }
    QHash<int, QString> folders;
    for (auto it = asked.cbegin(); it != asked.cend(); ++it)
        folders.insert(it.key(), m_steps.at(it.key()).folder);
    auto* watcher = new QFutureWatcher<QSet<int>>(this);
    connect(watcher, &QFutureWatcher<QSet<int>>::finished, this, [this, watcher] {
        watcher->deleteLater();
        putIn(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([asked, have, folders] {
        QHash<QString, QSet<QString>> ids;
        for (auto it = have.cbegin(); it != have.cend(); ++it) {
            for (const QString& file : it.value())
                ids[it.key()].insert(modIdOf(file));
        }
        QSet<int> there;
        for (auto it = asked.cbegin(); it != asked.cend(); ++it) {
            const QString id = modIdOf(it.value());
            if (!id.isEmpty() && ids.value(folders.value(it.key())).contains(id))
                there.insert(it.key());
        }
        return there;
    }));
}

void FilesTask::putIn(const QSet<int>& there)
{
    if (m_over)
        return;
    QStringList indexDirs;
    for (int i = 0; i < m_steps.size(); i++) {
        const InstallStep& step = m_steps.at(i);
        const Place& place = m_places.at(i);
        const auto rel = [&](const QString& name) { return relativeTo(place.root, step.folder, name); };
        const auto entryRel = [&](const QString& name) { return relativeTo(place.root, step.indexDir, name); };
        const QString name = step.version.fileName;
        if (there.contains(i)) {
            place.swap->drop(rel(name));
            m_alreadyThere.append(step.title);
            continue;
        }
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
        if (!entry.before.isEmpty() && entry.before != name) {
            place.swap->remove(rel(entry.before));
            place.swap->remove(rel(entry.before + kOff));
        }
        // Switched off stays switched off.
        if (entry.wasOff && !place.swap->landAs(rel(name), rel(name + kOff))) {
            failWith(tr("%1 could not be saved in %2.").arg(name, step.folder));
            return;
        }
        if (!indexDirs.contains(step.indexDir))
            indexDirs.append(step.indexDir);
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
