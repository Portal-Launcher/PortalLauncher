// SPDX-License-Identifier: GPL-3.0-only
#include "UpdateSwap.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>

#include "SafeNames.h"
#include "Version.h"

#ifdef Q_OS_WIN32
#include <windows.h>
#endif

namespace Updates {

namespace {

QString plainName(const QString& name)
{
    return name.endsWith(QLatin1String(".disabled")) ? name.chopped(9) : name;
}

// The number of the folder a step keeps its old file in. A run that did not note it used the step's place in the list,
// and steps before it may have been let go since: then it is the folder that has the file.
int slotOf(const Journal& journal, int at)
{
    const SwapStep& step = journal.steps.at(at);
    if (step.slot >= 0)
        return step.slot;
    const QDir kept(journal.keptDir());
    if (step.oldName.isEmpty() || QFileInfo::exists(kept.filePath(QString::number(at) + QLatin1Char('/') + step.oldName)))
        return at;
    for (const QString& name : kept.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        bool number = false;
        const int slot = name.toInt(&number);
        if (number && QFileInfo::exists(kept.filePath(name + QLatin1Char('/') + step.oldName)))
            return slot;
    }
    return at;
}

// Each step keeps what it set aside in a folder of its own, so two steps never collide.
QString keptFor(const Journal& journal, int at)
{
    return QDir(journal.keptDir()).filePath(QString::number(slotOf(journal, at)));
}

// Where the copy of one of its index entries lies.
QString indexFor(const Journal& journal, int at, const QString& name)
{
    return QDir(journal.indexDir()).filePath(QString::number(slotOf(journal, at)) + QLatin1Char('-') + name);
}

#ifdef Q_OS_WIN32
FileProblem fromWindows(DWORD error)
{
    switch (error) {
        case ERROR_SUCCESS:
            return FileProblem::None;
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
        case ERROR_USER_MAPPED_FILE:
            return FileProblem::InUse;
        case ERROR_ACCESS_DENIED:
        case ERROR_WRITE_PROTECT:
            return FileProblem::NoPermission;
        case ERROR_DISK_FULL:
        case ERROR_HANDLE_DISK_FULL:
            return FileProblem::DiskFull;
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
            return FileProblem::Missing;
        default:
            return FileProblem::Other;
    }
}
#endif

FileProblem realMove(const QString& from, const QString& to)
{
    if (!QFileInfo::exists(from))
        return FileProblem::Missing;
    if (QFileInfo::exists(to))
        return FileProblem::Other;
    if (!QDir().mkpath(QFileInfo(to).absolutePath()))
        return FileProblem::NoPermission;
#ifdef Q_OS_WIN32
    const std::wstring a = QDir::toNativeSeparators(from).toStdWString();
    const std::wstring b = QDir::toNativeSeparators(to).toStdWString();
    if (MoveFileExW(a.c_str(), b.c_str(), MOVEFILE_WRITE_THROUGH))
        return FileProblem::None;
    return fromWindows(GetLastError());
#else
    QFile file(from);
    if (file.rename(to))
        return FileProblem::None;
    return file.error() == QFileDevice::PermissionsError ? FileProblem::NoPermission : FileProblem::Other;
#endif
}

FileProblem realCopy(const QString& from, const QString& to)
{
    if (!QFileInfo::exists(from))
        return FileProblem::Missing;
    if (!QDir().mkpath(QFileInfo(to).absolutePath()))
        return FileProblem::NoPermission;
#ifdef Q_OS_WIN32
    const std::wstring a = QDir::toNativeSeparators(from).toStdWString();
    const std::wstring b = QDir::toNativeSeparators(to).toStdWString();
    if (CopyFileW(a.c_str(), b.c_str(), FALSE))
        return FileProblem::None;
    return fromWindows(GetLastError());
#else
    QFile::remove(to);
    QFile file(from);
    if (file.copy(to))
        return FileProblem::None;
    return file.error() == QFileDevice::PermissionsError ? FileProblem::NoPermission : FileProblem::Other;
#endif
}

QJsonObject saveStep(const SwapStep& step)
{
    return { { "key", step.key },
             { "title", step.title },
             { "folder", step.folder },
             { "indexDir", step.indexDir },
             { "oldName", step.oldName },
             { "newName", step.newName },
             { "staged", step.staged },
             { "fromVersion", step.fromVersion },
             { "toVersion", step.toVersion },
             { "state", step.state },
             { "problem", step.problem },
             { "indexBefore", QJsonArray::fromStringList(step.indexBefore) },
             { "indexAfter", QJsonArray::fromStringList(step.indexAfter) },
             { "install", step.install },
             { "slot", step.slot } };
}

QStringList listOf(const QJsonValue& value)
{
    QStringList out;
    for (const QJsonValue& entry : value.toArray())
        out.append(entry.toString());
    return out;
}

SwapStep loadStep(const QJsonObject& object)
{
    SwapStep step;
    step.key = object.value(QStringLiteral("key")).toString();
    step.title = object.value(QStringLiteral("title")).toString();
    step.folder = object.value(QStringLiteral("folder")).toString();
    step.indexDir = object.value(QStringLiteral("indexDir")).toString();
    step.oldName = object.value(QStringLiteral("oldName")).toString();
    step.newName = object.value(QStringLiteral("newName")).toString();
    step.staged = object.value(QStringLiteral("staged")).toString();
    step.fromVersion = object.value(QStringLiteral("fromVersion")).toString();
    step.toVersion = object.value(QStringLiteral("toVersion")).toString();
    step.state = object.value(QStringLiteral("state")).toString();
    step.problem = object.value(QStringLiteral("problem")).toString();
    step.indexBefore = listOf(object.value(QStringLiteral("indexBefore")));
    step.indexAfter = listOf(object.value(QStringLiteral("indexAfter")));
    step.install = object.value(QStringLiteral("install")).toObject();
    step.slot = std::max(-1, object.value(QStringLiteral("slot")).toInt(-1));
    return step;
}

// The last part of a path, whichever way its slashes go.
QString lastName(const QString& path)
{
    return path.mid(std::max(path.lastIndexOf(QLatin1Char('/')), path.lastIndexOf(QLatin1Char('\\'))) + 1);
}

bool entryNames(const QStringList& names)
{
    return std::all_of(names.cbegin(), names.cend(), [](const QString& name) { return SafeNames::isPlain(name) && name.endsWith(QLatin1String(".pw.toml")); });
}

// The folder a step works in, as this instance has it; empty when it is none of this instance's.
QString folderIn(const Home& home, const QString& written, const QString& oldRoot)
{
    for (const QString& folder : home.folders) {
        if (SafeNames::sameFolder(folder, written))
            return folder;
    }
    // Written before the instance was moved, renamed or copied: the same place in the folder it has now.
    if (oldRoot.isEmpty() || !QDir::cleanPath(written).startsWith(oldRoot + QLatin1Char('/')))
        return {};
    const QString here = QDir::cleanPath(QDir(home.root).filePath(QDir::cleanPath(written).mid(oldRoot.size() + 1)));
    for (const QString& folder : home.folders) {
        if (SafeNames::sameFolder(folder, here))
            return folder;
    }
    return {};
}

// Brings what a journal says back to the instance it lies in; false when it speaks of anything else.
bool settle(Journal& journal, const Home& home)
{
    // The kept files are put back from here, so it has to be the instance's own folder, not a link out of it.
    if (!SafeNames::isInside(home.root, journal.dir))
        return false;
    // The instance's folder when this was written, from where the run kept its own files.
    QString oldRoot;
    for (const SwapStep& step : std::as_const(journal.steps)) {
        const qsizetype at = step.staged.lastIndexOf(QLatin1String("/.portal-updates/"));
        if (at > 0)
            oldRoot = QDir::cleanPath(step.staged.left(at));
    }
    for (SwapStep& step : journal.steps) {
        if (!SafeNames::isPlain(step.newName) || (!step.oldName.isEmpty() && !SafeNames::isPlain(step.oldName)) || !entryNames(step.indexBefore) ||
            !entryNames(step.indexAfter))
            return false;
        step.folder = folderIn(home, step.folder, oldRoot);
        if (step.folder.isEmpty())
            return false;
        step.indexDir = QDir(step.folder).filePath(QStringLiteral(".index"));
        if (!step.staged.isEmpty()) {
            const QString name = lastName(step.staged);
            if (!SafeNames::isPlain(name))
                return false;
            step.staged = QDir(journal.newDir()).filePath(name);
        }
    }
    return true;
}

// Puts the saved index entries of a step back, and takes away any that name the new file.
void restoreIndex(const Journal& journal, int at, const SwapStep& step, const FileOps& ops)
{
    for (const QString& name : entriesNaming(step.indexDir, plainName(step.newName))) {
        if (!step.indexBefore.contains(name))
            ops.remove(QDir(step.indexDir).filePath(name));
    }
    for (const QString& name : step.indexBefore) {
        const QString target = QDir(step.indexDir).filePath(name);
        ops.remove(target);
        ops.copy(indexFor(journal, at, name), target);
    }
}

// The same file, switched the other way.
QString otherWay(const QString& name)
{
    return name.endsWith(QLatin1String(".disabled")) ? name.chopped(9) : name + QStringLiteral(".disabled");
}

// Whether the mod of a step is there as another file by now, going by the notes beside the mods.
bool replacedSince(const SwapStep& step)
{
    static const QRegularExpression file(QStringLiteral("^filename\\s*=\\s*['\"](.*)['\"]\\s*$"), QRegularExpression::MultilineOption);
    static const QRegularExpression project(QStringLiteral("^\\s*(mod-id|project-id)\\s*=\\s*['\"]?([^'\"\\s]+)['\"]?\\s*$"), QRegularExpression::MultilineOption);
    const QDir folder(step.folder);
    const QDir notes(step.indexDir);
    for (const QString& name : notes.entryList({ QStringLiteral("*.pw.toml") }, QDir::Files)) {
        QFile note(notes.filePath(name));
        if (!note.open(QIODevice::ReadOnly))
            continue;
        const QString text = QString::fromUtf8(note.readAll());
        const QRegularExpressionMatch from = project.match(text);
        const QString key = from.captured(1) == QLatin1String("project-id") ? QStringLiteral("cf:") + from.captured(2) : from.captured(2);
        if (!step.indexAfter.contains(name) && (key.isEmpty() || key != step.key))
            continue;
        const QString now = file.match(text).captured(1);
        if (SafeNames::isPlain(now) && plainName(now) != plainName(step.newName) && plainName(now) != plainName(step.oldName) &&
            (QFileInfo::exists(folder.filePath(now)) || QFileInfo::exists(folder.filePath(otherWay(now)))))
            return true;
    }
    return false;
}

}  // namespace

QString problemWord(FileProblem problem)
{
    switch (problem) {
        case FileProblem::None:
            return {};
        case FileProblem::InUse:
            return QStringLiteral("inUse");
        case FileProblem::NoPermission:
            return QStringLiteral("noPermission");
        case FileProblem::DiskFull:
            return QStringLiteral("diskFull");
        case FileProblem::Missing:
            return QStringLiteral("missing");
        case FileProblem::Other:
            break;
    }
    return QStringLiteral("other");
}

FileProblem problemFromWord(const QString& word)
{
    if (word.isEmpty())
        return FileProblem::None;
    if (word == QLatin1String("inUse"))
        return FileProblem::InUse;
    if (word == QLatin1String("noPermission"))
        return FileProblem::NoPermission;
    if (word == QLatin1String("diskFull"))
        return FileProblem::DiskFull;
    if (word == QLatin1String("missing"))
        return FileProblem::Missing;
    return FileProblem::Other;
}

QString Journal::keptDir() const
{
    return QDir(dir).filePath(QStringLiteral("kept"));
}

QString Journal::indexDir() const
{
    return QDir(dir).filePath(QStringLiteral("index"));
}

QString Journal::newDir() const
{
    return QDir(dir).filePath(QStringLiteral("new"));
}

bool Journal::save() const
{
    QJsonArray list;
    for (const SwapStep& step : steps)
        list.append(saveStep(step));
    const QJsonObject root{ { "formatVersion", 1 },
                            { "id", id },
                            { "instanceId", instanceId },
                            { "started", static_cast<double>(started) },
                            { "ended", static_cast<double>(ended) },
                            { "state", state },
                            { "steps", list } };
    if (!QDir().mkpath(dir))
        return false;
    QSaveFile file(QDir(dir).filePath(QStringLiteral("run.json")));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return file.commit();
}

std::optional<Journal> Journal::load(const QString& dir, const Home& home, bool* leave)
{
    // From here on there is a note: one that cannot be read or understood is no reason to throw the old files away.
    const bool noted = QFile::exists(QDir(dir).filePath(QStringLiteral("run.json")));
    if (leave)
        *leave = noted;
    QFile file(QDir(dir).filePath(QStringLiteral("run.json")));
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    if (root.value(QStringLiteral("formatVersion")).toInt() != 1)
        return std::nullopt;
    Journal journal;
    journal.dir = dir;
    // The folder is the run, and the instance is the one it lies in, whatever the file says.
    journal.id = QDir(dir).dirName();
    journal.instanceId = home.instanceId;
    journal.started = static_cast<qint64>(root.value(QStringLiteral("started")).toDouble());
    journal.ended = static_cast<qint64>(root.value(QStringLiteral("ended")).toDouble());
    journal.state = root.value(QStringLiteral("state")).toString();
    for (const QJsonValue& value : root.value(QStringLiteral("steps")).toArray())
        journal.steps.append(loadStep(value.toObject()));
    if (!settle(journal, home))
        return std::nullopt;
    if (leave)
        *leave = false;
    return journal;
}

int Journal::doneCount() const
{
    return static_cast<int>(std::count_if(steps.cbegin(), steps.cend(), [](const SwapStep& step) { return step.finished(); }));
}

int Journal::unfinishedCount() const
{
    return static_cast<int>(std::count_if(steps.cbegin(), steps.cend(), [](const SwapStep& step) {
        return step.state == QLatin1String("pending") || step.state == QLatin1String("staged") || step.state == QLatin1String("failed");
    }));
}

FileOps FileOps::real(std::function<bool(const SwapStep&)> index)
{
    FileOps ops;
    ops.move = realMove;
    ops.copy = realCopy;
    ops.remove = [](const QString& path) { return !QFileInfo::exists(path) || QFile::remove(path); };
    ops.index = std::move(index);
    return ops;
}

QString nameUntilKnown(const QString& key)
{
    return SafeNames::plain(key) + QStringLiteral(".jar");
}

QStringList entriesNaming(const QString& indexDir, const QString& fileName)
{
    static const QRegularExpression line(QStringLiteral("^filename\\s*=\\s*['\"](.*)['\"]\\s*$"), QRegularExpression::MultilineOption);
    QStringList out;
    if (fileName.isEmpty())
        return out;
    const QDir dir(indexDir);
    for (const QString& name : dir.entryList({ QStringLiteral("*.pw.toml") }, QDir::Files)) {
        QFile file(dir.filePath(name));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        if (line.match(QString::fromUtf8(file.readAll())).captured(1) == fileName)
            out.append(name);
    }
    return out;
}

FileProblem swapOne(Journal& journal, int at, const FileOps& ops)
{
    SwapStep& step = journal.steps[at];
    if (step.state != QLatin1String("staged"))
        return FileProblem::Other;
    // Every name was made plain on its way here; one that is not names a file somewhere else, and is not touched.
    if (!SafeNames::isPlain(step.newName) || (!step.oldName.isEmpty() && !SafeNames::isPlain(step.oldName))) {
        step.problem = problemWord(FileProblem::Other);
        return FileProblem::Other;
    }
    const QDir folder(step.folder);
    if (!step.oldName.isEmpty() && !QFileInfo::exists(folder.filePath(step.oldName)) && QFileInfo::exists(folder.filePath(otherWay(step.oldName)))) {
        step.oldName = otherWay(step.oldName);
        step.newName = step.oldName.endsWith(QLatin1String(".disabled")) ? plainName(step.newName) + QStringLiteral(".disabled") : plainName(step.newName);
    }
    if (step.slot < 0) {
        int slot = at;
        while (std::any_of(journal.steps.cbegin(), journal.steps.cend(), [slot](const SwapStep& other) { return other.slot == slot; }))
            slot++;
        step.slot = slot;
    }
    const QString kept = QDir(keptFor(journal, at)).filePath(step.oldName);
    auto fail = [&](FileProblem problem) {
        step.problem = problemWord(problem);
        journal.save();
        return problem;
    };

    // The old index entries are copied first: copying changes nothing that is in use.
    step.indexBefore = step.oldName.isEmpty() ? QStringList() : entriesNaming(step.indexDir, plainName(step.oldName));
    for (const QString& name : std::as_const(step.indexBefore)) {
        const FileProblem copied = ops.copy(QDir(step.indexDir).filePath(name), indexFor(journal, at, name));
        if (copied != FileProblem::None)
            return fail(copied);
    }
    step.problem.clear();
    journal.save();

    if (!step.oldName.isEmpty()) {
        const FileProblem out = ops.move(folder.filePath(step.oldName), kept);
        if (out != FileProblem::None)
            return fail(out);
        step.state = QStringLiteral("out");
        journal.save();
    }

    const FileProblem in = ops.move(step.staged, folder.filePath(step.newName));
    if (in != FileProblem::None) {
        if (!step.oldName.isEmpty() && ops.move(kept, folder.filePath(step.oldName)) == FileProblem::None)
            step.state = QStringLiteral("staged");
        return fail(in);
    }
    step.state = QStringLiteral("in");
    journal.save();

    if (!ops.index(step)) {
        // Back the way it came: the new file to where it was staged, the old one home, its entries as they were.
        ops.move(folder.filePath(step.newName), step.staged);
        if (!step.oldName.isEmpty())
            ops.move(kept, folder.filePath(step.oldName));
        restoreIndex(journal, at, step, ops);
        step.state = QStringLiteral("staged");
        return fail(FileProblem::Other);
    }
    step.indexAfter = entriesNaming(step.indexDir, plainName(step.newName));
    step.state = QStringLiteral("done");
    step.problem.clear();
    journal.save();
    return FileProblem::None;
}

QStringList SwapStep::needs() const
{
    QStringList out;
    for (const QJsonValue& key : install.value(QStringLiteral("needs")).toArray())
        out.append(key.toString());
    return out;
}

QList<int> placeable(const Journal& journal, const QList<int>& staged, const QStringList& letGo)
{
    QHash<QString, int> places;
    for (int at = 0; at < journal.steps.size(); at++)
        places.insert(journal.steps.at(at).key, at);
    // What a step still waits for: nothing that is in, let go, or no part of this run any more.
    const auto waitsFor = [&](int at) {
        QList<int> out;
        for (const QString& key : journal.steps.at(at).needs()) {
            const int place = places.value(key, -1);
            if (place >= 0 && place != at && !journal.steps.at(place).finished() && !letGo.contains(key))
                out.append(place);
        }
        return out;
    };
    QList<int> left = staged;
    for (bool fewer = true; fewer;) {
        const QList<int> before = left;
        left.clear();
        for (const int at : before) {
            const QList<int> waits = waitsFor(at);
            if (std::all_of(waits.cbegin(), waits.cend(), [&before](int one) { return before.contains(one); }))
                left.append(at);
        }
        fewer = left.size() < before.size();
    }
    // What is added comes after what is replaced, where nothing else decides: it may be the twin of one of those.
    std::stable_partition(left.begin(), left.end(), [&journal](int at) { return !journal.steps.at(at).oldName.isEmpty(); });
    QList<int> out;
    while (!left.isEmpty()) {
        qsizetype next = 0;
        for (qsizetype i = 0; i < left.size(); i++) {
            const QList<int> waits = waitsFor(left.at(i));
            if (std::none_of(waits.cbegin(), waits.cend(), [&left](int one) { return left.contains(one); })) {
                next = i;
                break;
            }
        }
        out.append(left.takeAt(next));
    }
    return out;
}

std::optional<Twin> twinOf(const QList<Runtime::ModFile>& there,
                           const QString& addedName,
                           const Runtime::JarSays& added,
                           const QList<Runtime::JarSays>& askers,
                           const QString& loader)
{
    const bool maven = loader == QLatin1String("forge") || loader == QLatin1String("neoforge");
    const auto modsOf = [&loader, maven](const Runtime::JarSays& jar) {
        const QString neo = QStringLiteral("META-INF/neoforge.mods.toml");
        if (!maven)
            return jar.mods.value(QStringLiteral("fabric.mod.json"));
        return jar.mods.value(loader == QLatin1String("neoforge") && jar.mods.contains(neo) ? neo : QStringLiteral("META-INF/mods.toml"));
    };
    std::optional<Twin> off;
    for (const Runtime::ModFile& file : there) {
        const bool same = Runtime::sameMod(file.says, added, loader);
        if (!same && file.fileName != plainName(addedName))
            continue;
        Twin twin;
        twin.fileName = file.on ? file.fileName : file.fileName + QStringLiteral(".disabled");
        twin.enough = true;
        for (const Runtime::ModSays& mod : modsOf(file.says)) {
            for (const Runtime::ModSays& mine : modsOf(added)) {
                if (mod.id != mine.id)
                    continue;
                twin.version = mod.version;
                // One that is as new as what would come in is never the worse of the two.
                if (Version(mod.version) >= Version(mine.version))
                    continue;
                for (const Runtime::JarSays& asker : askers) {
                    for (const Runtime::ModSays& asking : modsOf(asker)) {
                        for (const Runtime::LoaderNeeds::Need& need : asking.needs)
                            twin.enough = twin.enough && (need.id != mod.id || Runtime::allows(maven, need.anyOf, mod.version));
                    }
                }
            }
        }
        if (file.on)
            return twin;
        twin.enough = false;
        if (!off)
            off = twin;
    }
    return off;
}

bool alreadyThere(Journal& journal, int at, const QString& loader)
{
    SwapStep& step = journal.steps[at];
    if (!step.oldName.isEmpty() || loader.isEmpty())
        return false;
    // Only what comes along for others is asked about; what a person chose goes in.
    QList<Runtime::JarSays> askers;
    for (const SwapStep& other : std::as_const(journal.steps)) {
        if (other.needs().contains(step.key))
            askers.append(Runtime::readJar(other.finished() ? QDir(other.folder).filePath(other.newName) : other.staged));
    }
    if (askers.isEmpty())
        return false;
    const std::optional<Twin> twin = twinOf(Runtime::readModFolder(step.folder), step.newName, Runtime::readJar(step.staged), askers, loader);
    if (!twin)
        return false;
    if (twin->enough)
        return true;
    step.oldName = twin->fileName;
    step.fromVersion = twin->version;
    return false;
}

int repair(Journal& journal, const FileOps& ops)
{
    int fixed = 0;
    for (int at = 0; at < journal.steps.size(); at++) {
        SwapStep& step = journal.steps[at];
        if (step.state != QLatin1String("out") && step.state != QLatin1String("in"))
            continue;
        // Found by the file it keeps, so before that is moved.
        step.slot = slotOf(journal, at);
        const QDir folder(step.folder);
        const QString kept = QDir(keptFor(journal, at)).filePath(step.oldName);
        if (step.state == QLatin1String("in"))
            ops.move(folder.filePath(step.newName), step.staged);
        if (!step.oldName.isEmpty() && !QFileInfo::exists(folder.filePath(step.oldName)))
            ops.move(kept, folder.filePath(step.oldName));
        restoreIndex(journal, at, step, ops);
        step.state = QFileInfo::exists(step.staged) ? QStringLiteral("staged") : QStringLiteral("pending");
        fixed++;
    }
    if (fixed > 0)
        journal.save();
    return fixed;
}

Journal carryUnfinished(Journal& journal)
{
    // Only what it did not get to; the steps it finished stay finished and in its undo.
    Journal next = journal;
    next.steps.clear();
    for (const SwapStep& step : std::as_const(journal.steps)) {
        if (!step.finished())
            next.steps.append(step);
    }
    if (next.steps.isEmpty())
        return next;
    next.id = journal.id + QStringLiteral("-b");
    next.dir = journal.dir + QStringLiteral("-b");
    next.state = QStringLiteral("running");
    // The files it had already fetched move with it, before the old run's folder can be let go.
    QDir().mkpath(next.newDir());
    for (SwapStep& step : next.steps) {
        if (!step.staged.isEmpty() && QFileInfo::exists(step.staged)) {
            const QString moved = QDir(next.newDir()).filePath(QFileInfo(step.staged).fileName());
            if (QFile::rename(step.staged, moved))
                step.staged = moved;
        }
        if (step.state != QLatin1String("staged") || !QFileInfo::exists(step.staged))
            step.state = QStringLiteral("pending");
        // It keeps its old files in the new run's own folder.
        step.slot = -1;
    }
    next.save();
    journal.steps.erase(std::remove_if(journal.steps.begin(), journal.steps.end(), [](const SwapStep& step) { return !step.finished(); }),
                        journal.steps.end());
    journal.state = journal.steps.isEmpty() ? QStringLiteral("empty") : QStringLiteral("done");
    if (journal.steps.isEmpty())
        QDir(journal.dir).removeRecursively();
    else
        journal.save();
    return next;
}

bool undo(Journal& journal, const FileOps& ops, QStringList* problems)
{
    bool all = true;
    for (int at = static_cast<int>(journal.steps.size()) - 1; at >= 0; at--) {
        SwapStep& step = journal.steps[at];
        if (!step.finished())
            continue;
        // Found by the file it keeps, so before that is moved: its index entries lie under the same number.
        step.slot = slotOf(journal, at);
        const QDir folder(step.folder);
        const QString kept = QDir(keptFor(journal, at)).filePath(step.oldName);
        // The new file may have been switched on or off since; it goes whichever way it is now.
        QString current = step.newName;
        if (!QFileInfo::exists(folder.filePath(current)) && QFileInfo::exists(folder.filePath(otherWay(current))))
            current = otherWay(current);
        const QString setAside = QDir(keptFor(journal, at)).filePath(QStringLiteral("undone-") + current);
        const bool newThere = QFileInfo::exists(folder.filePath(current));
        if (!newThere && replacedSince(step)) {
            all = false;
            if (problems)
                problems->append(step.title + QStringLiteral(":newer"));
            continue;
        }
        if (newThere) {
            const FileProblem away = ops.move(folder.filePath(current), setAside);
            if (away != FileProblem::None) {
                all = false;
                if (problems)
                    problems->append(step.title + QLatin1Char(':') + problemWord(away));
                continue;
            }
        }
        if (!step.oldName.isEmpty()) {
            const FileProblem back = ops.move(kept, folder.filePath(step.oldName));
            if (back != FileProblem::None) {
                if (newThere)
                    ops.move(setAside, folder.filePath(current));
                all = false;
                if (problems)
                    problems->append(step.title + QLatin1Char(':') + problemWord(back));
                continue;
            }
        }
        for (const QString& name : std::as_const(step.indexAfter)) {
            if (!step.indexBefore.contains(name))
                ops.remove(QDir(step.indexDir).filePath(name));
        }
        restoreIndex(journal, at, step, ops);
        step.state = QStringLiteral("undone");
        journal.save();
    }
    if (all)
        journal.state = QStringLiteral("undone");
    journal.save();
    return all;
}

}  // namespace Updates
