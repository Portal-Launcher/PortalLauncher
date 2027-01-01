// SPDX-License-Identifier: GPL-3.0-only
#include "MoveWork.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QStorageInfo>

#include <algorithm>
#include <filesystem>
#include <utility>

#include "Application.h"
#include "FileSystem.h"
#include "InstanceCopyPrefs.h"
#include "InstanceList.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/InstanceReady.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/WorldBackup.h"
#include "settings/INISettingsObject.h"
#include "tasks/WorkerTask.h"
#include "ui/shell/InstanceGame.h"
#include "discover/DiscoverFetch.h"
#include "updates/PackChangeTask.h"

namespace MoveVersion {

namespace {

constexpr qint64 ROOM = 256LL * 1024 * 1024;
const QString OFF = QStringLiteral(".disabled");

QString noRoom(qint64 needs, qint64 left)
{
    return Remake::tr("This needs %1, and the drive has %2 left. Free some space, then try again. Nothing was changed.").arg(QLocale().formattedDataSize(needs), QLocale().formattedDataSize(left));
}

QString folderFor(const QString& type)
{
    return type == QLatin1String("resourcepack") ? QStringLiteral("resourcepacks")
           : type == QLatin1String("shader")     ? QStringLiteral("shaderpacks")
           : type == QLatin1String("datapack")   ? QString()
                                                 : QStringLiteral("mods");
}

Note::Waiting waits(const Item& item)
{
    QString text;
    if (item.why == QLatin1String("hand"))
        text = Remake::tr("Only you can download it, from its own page.");
    else if (item.why == QLatin1String("needs"))
        text = item.because.isEmpty() ? Remake::tr("It needs a mod that has no version for this yet.") : Remake::tr("It needs %1, which has no version for this yet.").arg(item.because);
    else if (item.why == QLatin1String("clash"))
        text = item.note;
    return { item.have.fileName, item.have.title, item.have.key, item.why, text, item.page };
}

// What the Java picked for the old version and "always the newest" are afterwards, and what they were.
QJsonObject settingsFor(BaseInstance* instance, bool set)
{
    SettingsObject* settings = instance->settings();
    QJsonObject before{ { "OverrideJavaLocation", settings->get("OverrideJavaLocation").toBool() },
                        { "JavaPath", settings->get("JavaPath").toString() },
                        { "UseLatestMinecraftVersion", settings->get("UseLatestMinecraftVersion").toBool() } };
    if (!set)
        return before;
    if (APPLICATION->settings()->get("AutomaticJavaSwitch").toBool() && settings->get("AutomaticJava").toBool()) {
        settings->set("OverrideJavaLocation", false);
        settings->set("JavaPath", QString());
    }
    settings->set("UseLatestMinecraftVersion", false);
    return before;
}

bool sameBytes(const QString& one, const QString& other)
{
    std::error_code trouble;
    if (std::filesystem::equivalent(std::filesystem::path(one.toStdU16String()), std::filesystem::path(other.toStdU16String()), trouble) && !trouble)
        return true;
    QFile a(one);
    QFile b(other);
    if (a.size() != b.size() || !a.open(QIODevice::ReadOnly) || !b.open(QIODevice::ReadOnly))
        return false;
    while (!a.atEnd()) {
        if (a.read(1 << 20) != b.read(1 << 20))
            return false;
    }
    return true;
}

// The same file under a second name where the drive can do that, else a copy. Files are exchanged for others here and never
// written into, so the player's own stays what it is.
bool lay(const QString& from, const QString& to)
{
    std::error_code trouble;
    std::filesystem::create_hard_link(std::filesystem::path(from.toStdU16String()), std::filesystem::path(to.toStdU16String()), trouble);
    return !trouble || QFile::copy(from, to);
}

// The files of one folder of packs, and the notes about them.
QStringList filesIn(const QString& folder)
{
    QStringList out;
    for (const QFileInfo& info : QDir(folder).entryInfoList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot))
        out.append(info.fileName());
    for (const QFileInfo& info : QDir(folder + QStringLiteral("/.index")).entryInfoList({ QStringLiteral("*.toml") }, QDir::Files | QDir::Hidden))
        out.append(QStringLiteral(".index/") + info.fileName());
    return out;
}

}  // namespace

// ---- The change itself

Remake::Remake(QString root, Want want) : m_root(std::move(root)), m_want(std::move(want))
{
    setAbortable(true);
}

Remake::~Remake() = default;

bool Remake::abort()
{
    m_stopping = true;
    if (m_part && m_part->isRunning())
        return m_part->abort();
    return true;
}

void Remake::executeTask()
{
    setStatus(tr("Setting it to Minecraft %1").arg(m_want.to.minecraft));
    m_instance = std::make_unique<MinecraftInstance>(APPLICATION->settings(), std::make_unique<INISettingsObject>(m_root + QStringLiteral("/instance.cfg")), m_root);
    settingsFor(m_instance.get(), true);
    PackProfile* profile = m_instance->loadedPackProfile();
    if (!profile) {
        emitFailed(tr("What the instance is made of (mmc-pack.json) cannot be read."));
        return;
    }
    const auto steps = Portal::InstanceGame::plan(Portal::InstanceGame::partsOf(profile), m_want.to.minecraft, m_want.loaderUid, m_want.to.loaderVersion);
    if (const QString edited = Portal::InstanceGame::putIn(profile, steps); !edited.isEmpty()) {
        emitFailed(tr("%1 is edited by hand in this instance, so its version cannot change. Revert it in the component list under Settings first.").arg(edited));
        return;
    }
    profile->resolve(Net::Mode::Online);
    m_part = profile->getCurrentTask();
    if (!m_part || !m_part->isRunning()) {
        files();
        return;
    }
    connect(
        m_part.get(), &Task::finished, this,
        [this] {
            const bool fine = m_part && m_part->wasSuccessful();
            m_part.reset();
            if (m_stopping) {
                emitAborted();
            } else if (!fine) {
                emitFailed(tr("The details of Minecraft %1 could not be fetched. Check your connection, then try again. Nothing was changed.").arg(m_want.to.minecraft));
            } else {
                m_instance->getPackProfile()->saveNow();
                files();
            }
        },
        Qt::QueuedConnection);
}

void Remake::files()
{
    if (m_stopping) {
        emitAborted();
        return;
    }
    if (m_steps.isEmpty()) {
        m_steps = stepsOf(m_want.plan, [this](const QString& type) { return type == QLatin1String("datapack") ? m_instance->dataPacksDir() : QDir(m_instance->gameRoot()).filePath(folderFor(type)); });
        for (const Item& item : std::as_const(m_want.plan.items)) {
            if (item.goesOff)
                m_waiting.append(waits(item));
        }
    }
    if (m_steps.isEmpty()) {
        switchOff();
        return;
    }
    setStatus(tr("Downloading the new versions"));
    auto* files = new Discovery::FilesTask(m_steps, m_want.to.minecraft, m_want.to.loader.toLower());
    m_part.reset(files);
    connect(files, &Task::progress, this, [this](qint64 current, qint64 total) { setProgress(current, total); });
    connect(
        files, &Task::finished, this,
        [this, files] {
            if (m_stopping) {
                emitAborted();
                return;
            }
            if (files->wasSuccessful()) {
                switchOff();
                return;
            }
            // An author can keep a file away from launchers. That is for a person to fetch: the mod waits, and the rest goes on
            // with what is here already.
            const auto failures = files->failures();
            QList<int> refused;
            for (const Discovery::FilesTask::Failure& failure : failures) {
                if (failure.step < 0 || (failure.status != 403 && failure.status != 404)) {
                    emitFailed(files->failReason());
                    return;
                }
                refused.append(failure.step);
            }
            if (refused.isEmpty()) {
                emitFailed(files->failReason());
                return;
            }
            QList<Discovery::InstallStep> left;
            for (int i = 0; i < m_steps.size(); i++) {
                const Discovery::InstallStep& step = m_steps.at(i);
                if (!refused.contains(i)) {
                    left.append(step);
                    continue;
                }
                if (step.previousFile.isEmpty()) {
                    emitFailed(tr("%1 is needed by another mod and its site does not hand it out. Nothing was changed.").arg(step.title));
                    return;
                }
                for (Item& item : m_want.plan.items) {
                    if (item.replaced() && item.build.fileName == step.version.fileName && item.have.fileName == step.previousFile) {
                        item.goesOff = item.mod() && !item.have.disabled;
                        item.why = QStringLiteral("hand");
                        item.page = Updates::filePage(item.build, item.have.type, {}, item.have.slug);
                        if (item.goesOff)
                            m_waiting.append(waits(item));
                        else
                            item.state = MoveVersion::State::None;
                    }
                }
            }
            m_steps = left;
            if (m_steps.isEmpty())
                switchOff();
            else
                this->files();
        },
        Qt::QueuedConnection);
    files->start();
}

void Remake::switchOff()
{
    const QDir mods(m_instance->modsRoot());
    for (const Note::Waiting& one : std::as_const(m_waiting)) {
        const QString path = mods.filePath(one.file);
        if (QFileInfo(path).isFile() && !QFile::rename(path, path + OFF)) {
            emitFailed(tr("%1 could not be switched off: another program has it open. Nothing was changed.").arg(one.title));
            return;
        }
    }
    m_instance->saveNow();
    m_instance.reset();
    emitSucceeded();
}

// ---- A copy

MoveCopy::MoveCopy(MinecraftInstance* from, Want want)
    : InstanceCopyTask(from, [&want] {
        InstanceCopyPrefs prefs;
        prefs.copySaves = want.worlds;
        prefs.keepPlaytime = false;
        return prefs;
    }())
    , m_want(std::move(want))
    , m_from(from->instanceRoot())
    , m_fromName(from->name())
    , m_game(QDir(from->instanceRoot()).relativeFilePath(from->gameRoot()))
{
    // The backups are of the original, and so is what can be undone there.
    QStringList out{ QStringLiteral("backups"), QStringLiteral(".portal-updates"), m_game + QStringLiteral("/logs"), m_game + QStringLiteral("/crash-reports"), m_game + QStringLiteral("/backups") };
    for (const QString& world : std::as_const(m_want.worldsLeft))
        out.append(m_game + QStringLiteral("/saves/") + world);
    leaveOut(out);
}

void MoveCopy::executeTask()
{
    // Said before anything is copied, and not when the drive is full.
    setStatus(tr("Checking that there is room"));
    QStringList without{ m_from + QStringLiteral("/backups"), m_from + QStringLiteral("/.portal-updates"), m_from + QLatin1Char('/') + m_game + QStringLiteral("/backups") };
    const QString saves = m_from + QLatin1Char('/') + m_game + QStringLiteral("/saves");
    if (!m_want.worlds)
        without.append(saves);
    for (const QString& world : std::as_const(m_want.worldsLeft))
        without.append(saves + QLatin1Char('/') + world);
    m_step.reset(new WorkerTask([from = m_from, to = m_stagingPath, more = m_want.plan.bytes, without](WorkerTask::Job& job) -> Result<> {
        qint64 bytes = more + ROOM;
        QDirIterator it(from, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
        while (it.hasNext() && !job.stopped()) {
            const QString path = it.next();
            if (std::none_of(without.cbegin(), without.cend(), [&path](const QString& folder) { return path.startsWith(folder + QLatin1Char('/')); }))
                bytes += it.fileInfo().size();
        }
        const QStorageInfo drive(to);
        if (!job.stopped() && drive.isValid() && drive.isReady() && drive.bytesAvailable() < bytes)
            return std::unexpected(noRoom(bytes, drive.bytesAvailable()));
        return {};
    }));
    setAbortable(true);
    connect(m_step.get(), &Task::aborted, this, [this] { emitAborted(); }, Qt::QueuedConnection);
    connect(m_step.get(), &Task::failed, this, [this](const QString& why) { emitFailed(why); }, Qt::QueuedConnection);
    connect(
        m_step.get(), &Task::succeeded, this,
        [this] {
            m_step.reset();
            m_copying = true;
            InstanceCopyTask::executeTask();
        },
        Qt::QueuedConnection);
    m_step->start();
}

bool MoveCopy::abort()
{
    if (m_step)
        return m_step->abort();
    return m_copying && InstanceCopyTask::abort();
}

void MoveCopy::afterCopy()
{
    m_copying = false;
    // A folder that is a link to somewhere else would be the original's as well. Worlds above all: the new version would open
    // the very ones the old one is played with.
    const QString game = QDir(m_stagingPath).filePath(m_game);
    m_step.reset(new WorkerTask([game](WorkerTask::Job& job) -> Result<> {
        for (const QString& link : InstanceCopyTask::linkedFolders(game)) {
            const QString path = QDir(game).filePath(link);
            const QString real = QFileInfo(path).canonicalFilePath();
            const bool gone = QFile::remove(path) || QDir().rmdir(path);
            if (!gone || (!real.isEmpty() && !FS::copy(real, path)()))
                return std::unexpected(MoveCopy::tr("The folder %1 is a link to somewhere else, and what is in it could not be copied.").arg(link));
            if (job.stopped())
                break;
        }
        return {};
    }));
    connect(m_step.get(), &Task::aborted, this, [this] { emitAborted(); }, Qt::QueuedConnection);
    connect(m_step.get(), &Task::failed, this, [this](const QString& why) { emitFailed(why); }, Qt::QueuedConnection);
    connect(m_step.get(), &Task::succeeded, this, &MoveCopy::remake, Qt::QueuedConnection);
    m_step->start();
}

void MoveCopy::remake()
{
    {
        // The pack set the versions of its files. This one has others, and goes its own way.
        MinecraftInstance made(APPLICATION->settings(), std::make_unique<INISettingsObject>(QDir(m_stagingPath).filePath(QStringLiteral("instance.cfg"))), m_stagingPath);
        if (made.isManagedPack())
            made.unlinkManagedPack();
        made.setLastLaunch(0);
    }
    auto* remake = new Remake(m_stagingPath, m_want);
    m_step.reset(remake);
    connect(remake, &Task::status, this, &MoveCopy::setStatus);
    connect(remake, &Task::progress, this, &MoveCopy::setProgress);
    connect(remake, &Task::aborted, this, [this] { emitAborted(); }, Qt::QueuedConnection);
    connect(remake, &Task::failed, this, [this](const QString& why) { emitFailed(why); }, Qt::QueuedConnection);
    connect(
        remake, &Task::succeeded, this,
        [this, remake] {
            Note note;
            note.from = m_want.from;
            note.to = m_want.to;
            note.at = QDateTime::currentMSecsSinceEpoch();
            note.copyOf = m_fromName;
            note.waiting = remake->waiting();
            note.left = m_want.worldNamesLeft;
            if (!note.write(m_stagingPath))
                emitFailed(tr("Portal could not write to the new instance. Check that the drive has room, then try again."));
            else
                emitSucceeded();
        },
        Qt::QueuedConnection);
    remake->start();
}

// ---- The instance itself

MoveHere::MoveHere(MinecraftInstance* instance, Want want) : m_instance(instance), m_want(std::move(want))
{
    setAbortable(true);
}

MoveHere::~MoveHere()
{
    if (!m_side.isEmpty())
        FS::deletePath(m_side);
}

bool MoveHere::canAbort() const
{
    return !m_part || m_part->canAbort();
}

bool MoveHere::abort()
{
    if (!canAbort())
        return false;
    m_stopping = true;
    return !m_part || m_part->abort();
}

void MoveHere::stop(const QString& problem)
{
    m_part.reset();
    FS::deletePath(m_side);
    m_side.clear();
    if (problem.isEmpty())
        emitAborted();
    else
        emitFailed(problem);
}

void MoveHere::executeTask()
{
    if (!m_instance) {
        emitAborted();
        return;
    }
    if (const QString held = InstanceReady::unsettled(m_instance); !held.isEmpty()) {
        emitFailed(held);
        return;
    }
    m_side = APPLICATION->instances()->getStagedInstancePath({});
    if (m_side.isEmpty()) {
        emitFailed(tr("Nothing can be written beside the instance. Check that the drive has room, then try again."));
        return;
    }
    m_instance->saveNow();
    setStatus(tr("Backing up the worlds"));
    const QString root = m_instance->instanceRoot();
    m_part.reset(new WorkerTask([root, saves = m_instance->worldDir()](WorkerTask::Job& job) -> Result<> {
        QFileInfoList worlds = QDir(saves).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        worlds.removeIf([](const QFileInfo& world) { return !QFileInfo::exists(QDir(world.filePath()).filePath(QStringLiteral("level.dat"))); });
        int done = 0;
        for (const QFileInfo& world : std::as_const(worlds)) {
            if (job.stopped())
                break;
            job.progress(done++, worlds.size());
            QString why;
            if (!WorldBackup::backupOnce(root, world.filePath(), QStringLiteral("update"), &why))
                return std::unexpected(MoveHere::tr("%1 could not be backed up, so nothing was changed. %2").arg(world.fileName(), why));
        }
        return {};
    }));
    connect(m_part.get(), &Task::progress, this, &MoveHere::setProgress);
    connect(m_part.get(), &Task::aborted, this, [this] { stop({}); }, Qt::QueuedConnection);
    connect(m_part.get(), &Task::failed, this, [this](const QString& why) { stop(why); }, Qt::QueuedConnection);
    connect(m_part.get(), &Task::succeeded, this, &MoveHere::layOut, Qt::QueuedConnection);
    m_part->start();
}

// The parts of the instance that change, laid out a second time.
void MoveHere::layOut()
{
    if (!m_instance || m_stopping) {
        stop({});
        return;
    }
    setProgress(0, 0);
    const Updates::PackChange::Grounds grounds = Updates::PackChangeTask::groundsOf(m_instance);
    m_part.reset(new WorkerTask([grounds, side = m_side](WorkerTask::Job& job) -> Result<> {
        const QString failed = MoveHere::tr("Nothing can be written beside the instance. Check that the drive has room, then try again.");
        for (const char* file : { "instance.cfg", "mmc-pack.json" }) {
            if (!QFile::copy(grounds.root + QLatin1Char('/') + QLatin1String(file), side + QLatin1Char('/') + QLatin1String(file)))
                return std::unexpected(failed);
        }
        QStringList folders;
        for (const char* name : { "mods", "resourcepacks", "shaderpacks" })
            folders.append(grounds.game + QLatin1Char('/') + QLatin1String(name));
        if (!grounds.dataPacks.isEmpty())
            folders.append(grounds.dataPacks);
        folders.append(QStringLiteral("patches"));
        for (const QString& folder : std::as_const(folders)) {
            const QString to = side + QLatin1Char('/') + folder;
            if (!QDir().mkpath(to + QStringLiteral("/.index")))
                return std::unexpected(failed);
            for (const QString& name : filesIn(grounds.root + QLatin1Char('/') + folder)) {
                if (job.stopped())
                    return {};
                const QString from = grounds.root + QLatin1Char('/') + folder + QLatin1Char('/') + name;
                // The notes are written anew, so those are copies.
                if (!(name.startsWith(QLatin1String(".index/")) ? QFile::copy(from, to + QLatin1Char('/') + name) : lay(from, to + QLatin1Char('/') + name)))
                    return std::unexpected(failed);
            }
        }
        return {};
    }));
    connect(m_part.get(), &Task::aborted, this, [this] { stop({}); }, Qt::QueuedConnection);
    connect(m_part.get(), &Task::failed, this, [this](const QString& why) { stop(why); }, Qt::QueuedConnection);
    connect(m_part.get(), &Task::succeeded, this, &MoveHere::remake, Qt::QueuedConnection);
    m_part->start();
}

void MoveHere::remake()
{
    auto* remake = new Remake(m_side, m_want);
    m_part.reset(remake);
    connect(remake, &Task::status, this, &MoveHere::setStatus);
    connect(remake, &Task::progress, this, &MoveHere::setProgress);
    connect(remake, &Task::aborted, this, [this] { stop({}); }, Qt::QueuedConnection);
    connect(remake, &Task::failed, this, [this](const QString& why) { stop(why); }, Qt::QueuedConnection);
    connect(
        remake, &Task::succeeded, this,
        [this, remake] {
            m_waiting = remake->waiting();
            if (!m_instance || m_stopping) {
                stop({});
                return;
            }
            const Updates::PackChange::Grounds grounds = Updates::PackChangeTask::groundsOf(m_instance);
            Discovery::offThread<Updates::PackChange::Want>(
                this,
                [grounds, side = m_side, to = m_want.to, from = m_want.from] {
                    Updates::PackChange::Want out;
                    out.title = MoveHere::tr("Minecraft %1 to %2").arg(from.minecraft, to.minecraft);
                    out.about = { { "kind", "move" }, { "from", from.minecraft }, { "to", to.minecraft } };
                    // How a change calls a file, and the folder it is in here and there.
                    const auto compare = [&](const QString& prefix, const QString& folder, const QStringList& now, const QStringList& old) {
                        for (const QString& file : now) {
                            const QString fresh = side + QLatin1Char('/') + folder + file;
                            const QString stale = grounds.root + QLatin1Char('/') + folder + file;
                            if (!QFileInfo::exists(stale) || !sameBytes(fresh, stale))
                                out.files.append({ .path = prefix + file, .source = fresh, .sum = {}, .was = {} });
                        }
                        for (const QString& file : old) {
                            if (!now.contains(file))
                                out.files.append({ .path = prefix + file, .source = {}, .sum = {}, .was = {} });
                        }
                    };
                    const auto folder = [&](const QString& name, const QString& where) {
                        compare(name + QLatin1Char('/'), where + QLatin1Char('/'), filesIn(side + QLatin1Char('/') + where), filesIn(grounds.root + QLatin1Char('/') + where));
                    };
                    compare({}, {}, { QStringLiteral("mmc-pack.json") }, {});
                    folder(QStringLiteral("patches"), QStringLiteral("patches"));
                    for (const char* name : { "mods", "resourcepacks", "shaderpacks" })
                        folder(QLatin1String(name), grounds.game + QLatin1Char('/') + QLatin1String(name));
                    if (!grounds.dataPacks.isEmpty())
                        folder(QStringLiteral("datapacks"), grounds.dataPacks);
                    return out;
                },
                [this](const Updates::PackChange::Want& change) { putIn(change); });
        },
        Qt::QueuedConnection);
    remake->start();
}

void MoveHere::putIn(const Updates::PackChange::Want& change)
{
    if (!m_instance || m_stopping) {
        stop({});
        return;
    }
    auto* task = new Updates::PackChangeTask(m_instance, change);
    m_part.reset(task);
    connect(task, &Task::status, this, &MoveHere::setStatus);
    connect(task, &Task::progress, this, &MoveHere::setProgress);
    connect(task, &Task::aborted, this, [this] { stop({}); }, Qt::QueuedConnection);
    connect(task, &Task::failed, this, [this](const QString& why) { stop(why); }, Qt::QueuedConnection);
    connect(
        task, &Task::succeeded, this,
        [this, task] {
            if (!m_instance) {
                stop({});
                return;
            }
            Note note;
            note.from = m_want.from;
            note.to = m_want.to;
            note.at = QDateTime::currentMSecsSinceEpoch();
            note.change = task->changeId();
            note.settings = settingsFor(m_instance, true);
            note.waiting = m_waiting;
            if (!note.write(m_instance->instanceRoot()))
                qWarning() << "The note about the move of" << m_instance->id() << "could not be written";
            done();
        },
        Qt::QueuedConnection);
    task->start();
}

void MoveHere::done()
{
    m_part.reset();
    FS::deletePath(m_side);
    m_side.clear();
    emitSucceeded();
}

// ---- And back

MoveBack::MoveBack(MinecraftInstance* instance) : m_instance(instance)
{
    setAbortable(true);
}

bool MoveBack::can(const QString& instanceRoot, const Note& note)
{
    return !note.change.isEmpty() && Updates::PackChange::canUndo(Updates::PackChange::all(instanceRoot), note.change);
}

bool MoveBack::canAbort() const
{
    return m_part && m_part->canAbort();
}

bool MoveBack::abort()
{
    return m_part && m_part->abort();
}

void MoveBack::executeTask()
{
    if (!m_instance) {
        emitAborted();
        return;
    }
    const Note note = Note::read(m_instance->instanceRoot());
    if (!note.takeOut(m_instance->modsRoot())) {
        emitFailed(tr("A mod could not be taken out again: another program has it open. Close it, then try again."));
        return;
    }
    auto* task = new Updates::PackChangeTask(m_instance, Updates::PackChangeTask::Do::Undo, note.change);
    m_part.reset(task);
    connect(task, &Task::status, this, &MoveBack::setStatus);
    connect(task, &Task::progress, this, &MoveBack::setProgress);
    connect(task, &Task::aborted, this, [this] { emitAborted(); }, Qt::QueuedConnection);
    connect(task, &Task::failed, this, [this](const QString& why) { emitFailed(why); }, Qt::QueuedConnection);
    connect(
        task, &Task::succeeded, this,
        [this, note] {
            if (m_instance) {
                for (auto it = note.settings.begin(); it != note.settings.end(); ++it)
                    m_instance->settings()->set(it.key(), it.value().toVariant());
                Note::remove(m_instance->instanceRoot());
            }
            emitSucceeded();
        },
        Qt::QueuedConnection);
    task->start();
}

}  // namespace MoveVersion
