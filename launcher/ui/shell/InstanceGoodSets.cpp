// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceGoodSets.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QtConcurrentRun>

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

#include "BaseInstance.h"
#include "BuildConfig.h"
#include "CrashWatch.h"
#include "FreezeWatch.h"
#include "ShellSandbox.h"
#include "InstanceItem.h"
#include "SafeNames.h"
#include "ShellLibrary.h"
#include "crashfix/CrashCase.h"
#include "crashfix/ModHold.h"
#include "crashfix/RunStage.h"
#include "launch/LaunchTask.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/ModFolderModel.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace GoodSets {

namespace {

std::filesystem::path native(const QString& path)
{
    return std::filesystem::path(path.toStdU16String());
}

bool hardLink(const QString& from, const QString& to)
{
    std::error_code error;
    std::filesystem::create_hard_link(native(from), native(to), error);
    return !error;
}

// The same files in the same state: nothing new to save.
bool sameMods(QList<Mod> a, QList<Mod> b)
{
    if (a.size() != b.size())
        return false;
    auto byFile = [](const Mod& x, const Mod& y) { return x.file < y.file; };
    std::sort(a.begin(), a.end(), byFile);
    std::sort(b.begin(), b.end(), byFile);
    for (qsizetype i = 0; i < a.size(); i++) {
        if (a.at(i).file != b.at(i).file || a.at(i).enabled != b.at(i).enabled || a.at(i).version != b.at(i).version)
            return false;
    }
    return true;
}

bool writeSet(const QString& dir, const Set& set)
{
    QSaveFile file(QDir(dir).filePath(QStringLiteral("set.json")));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(toJson(set));
    return file.commit();
}

}  // namespace

int Set::enabledCount() const
{
    return static_cast<int>(std::count_if(mods.begin(), mods.end(), [](const Mod& mod) { return mod.enabled; }));
}

QString keyOf(const QString& modId, const QString& file)
{
    return modId.isEmpty() ? file : modId;
}

QString indexName(const QString& slug)
{
    const QLatin1String ending(".pw.toml");
    return slug.isEmpty() || slug.endsWith(ending) ? slug : slug + ending;
}

QList<Step> diff(const QList<Mod>& now, const Set& then, const QSet<QString>& pinnedKeys, const QSet<QString>& kept)
{
    QSet<QString> nowFiles;
    for (const Mod& mod : now)
        nowFiles.insert(mod.file);

    QHash<QString, const Mod*> byFile;
    // Only the files that are gone now: one that is still there is matched by its name.
    QHash<QString, const Mod*> byKey;
    for (const Mod& mod : then.mods) {
        byFile.insert(mod.file, &mod);
        if (!nowFiles.contains(mod.file) && !byKey.contains(mod.key))
            byKey.insert(mod.key, &mod);
    }

    QList<Step> out;
    for (const Mod& mod : now) {
        if (pinnedKeys.contains(mod.key))
            continue;
        const Mod* was = byFile.value(mod.file, nullptr);
        if (!was)
            was = byKey.value(mod.key, nullptr);
        if (!was) {
            // Added since: it goes off, and stays in the folder.
            if (mod.enabled)
                out.append({ mod.key, mod.name, QStringLiteral("off"), mod.version, QString(), mod.file, QString(), QString(), false });
            continue;
        }
        if (was->file != mod.file) {
            if (kept.contains(was->file))
                out.append({ mod.key, mod.name, QStringLiteral("version"), mod.version, was->version, mod.file, was->file, was->index, was->enabled });
            continue;
        }
        if (was->enabled != mod.enabled)
            out.append({ mod.key, mod.name, was->enabled ? QStringLiteral("on") : QStringLiteral("off"), mod.version, QString(), mod.file, QString(),
                         QString(), was->enabled });
    }
    return out;
}

std::optional<Set> lastBefore(const QList<Set>& newestFirst, double when)
{
    for (const Set& set : newestFirst) {
        if (set.when < when)
            return set;
    }
    return std::nullopt;
}

QByteArray toJson(const Set& set)
{
    QJsonArray mods;
    for (const Mod& mod : set.mods) {
        QJsonObject entry{ { QStringLiteral("key"), mod.key },
                           { QStringLiteral("name"), mod.name },
                           { QStringLiteral("version"), mod.version },
                           { QStringLiteral("file"), mod.file },
                           { QStringLiteral("enabled"), mod.enabled } };
        if (!mod.index.isEmpty())
            entry.insert(QStringLiteral("index"), mod.index);
        mods.append(entry);
    }
    QJsonObject root{ { QStringLiteral("formatVersion"), 1 },
                      { QStringLiteral("id"), set.id },
                      { QStringLiteral("when"), set.when },
                      { QStringLiteral("reason"), set.reason },
                      { QStringLiteral("mods"), mods } };
    if (set.seconds > 0) {
        root.insert(QStringLiteral("seconds"), set.seconds);
        root.insert(QStringLiteral("longest"), std::max(set.longest, set.seconds));
    }
    if (set.setup.known)
        root.insert(QStringLiteral("setup"), PlaySetup::toJson(set.setup));
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

std::optional<Set> fromJson(const QByteArray& json)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject())
        return std::nullopt;
    const QJsonObject root = doc.object();
    Set set;
    set.id = root.value(QLatin1String("id")).toString();
    set.when = root.value(QLatin1String("when")).toDouble();
    set.reason = root.value(QLatin1String("reason")).toString();
    set.seconds = std::max(0, root.value(QLatin1String("seconds")).toInt());
    set.longest = std::max(set.seconds, root.value(QLatin1String("longest")).toInt());
    set.setup = PlaySetup::fromJson(root.value(QLatin1String("setup")).toObject());
    if (set.id.isEmpty() || set.when <= 0)
        return std::nullopt;
    const QJsonArray mods = root.value(QLatin1String("mods")).toArray();
    set.mods.reserve(mods.size());
    for (const QJsonValue& value : mods) {
        const QJsonObject entry = value.toObject();
        Mod mod;
        mod.file = entry.value(QLatin1String("file")).toString();
        // Files and index entries are put back by these names, so each is a name in the mods folder and nothing else.
        if (!SafeNames::isPlain(mod.file))
            continue;
        mod.key = entry.value(QLatin1String("key")).toString(mod.file);
        mod.name = entry.value(QLatin1String("name")).toString(mod.file);
        mod.version = entry.value(QLatin1String("version")).toString();
        mod.enabled = entry.value(QLatin1String("enabled")).toBool(true);
        mod.index = entry.value(QLatin1String("index")).toString();
        if (!SafeNames::isPlain(mod.index) || !mod.index.endsWith(QLatin1String(".pw.toml")))
            mod.index.clear();
        set.mods.append(mod);
    }
    return set;
}

QString rootFor(const QString& instanceRoot)
{
    // Next to the launcher's other backups of the instance (worlds, mod updates).
    return QDir(instanceRoot).filePath(QStringLiteral("backups/good-sets"));
}

QString storedFile(const QString& instanceRoot, const QString& setId, const QString& file)
{
    return QDir(rootFor(instanceRoot)).filePath(setId + QStringLiteral("/files/") + file);
}

QString storedIndex(const QString& instanceRoot, const QString& setId, const QString& index)
{
    return QDir(rootFor(instanceRoot)).filePath(setId + QStringLiteral("/index/") + index);
}

QString storedConfig(const QString& instanceRoot, const QString& setId)
{
    return QDir(rootFor(instanceRoot)).filePath(setId + QStringLiteral("/game"));
}

QStringList tooMany(const QList<Set>& newestFirst, int keep)
{
    QStringList out;
    QList<Set> left = newestFirst;
    const auto proven = [](const Set& set) { return set.longest >= kProvenSeconds; };
    while (left.size() > std::max(1, keep)) {
        qsizetype go = -1;
        for (qsizetype i = left.size() - 1; i > 0 && go < 0; i--) {
            if (!proven(left.at(i)))
                go = i;
        }
        if (go < 0 && !proven(left.first()) && left.size() == std::max(1, keep) + 1)
            break;
        out.append(left.takeAt(go < 0 ? left.size() - 1 : go).id);
    }
    return out;
}

QSet<QString> keptFiles(const QString& instanceRoot, const QString& setId)
{
    const QStringList names = QDir(QDir(rootFor(instanceRoot)).filePath(setId + QStringLiteral("/files"))).entryList(QDir::Files);
    return QSet<QString>(names.begin(), names.end());
}

QList<Set> list(const QString& instanceRoot)
{
    QList<Set> out;
    const QDir root(rootFor(instanceRoot));
    for (const QString& name : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile file(root.filePath(name + QStringLiteral("/set.json")));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        if (auto set = fromJson(file.readAll())) {
            // The folder is the id, whatever the file says.
            set->id = name;
            out.append(*set);
        }
    }
    std::sort(out.begin(), out.end(), [](const Set& a, const Set& b) { return a.when > b.when; });
    return out;
}

bool capture(const QString& instanceRoot, const QString& modsDir, const QString& indexDir, Set set, int keep, const QString& gameRoot, double launched)
{
    if (set.mods.isEmpty() || set.when <= 0)
        return false;
    const QDir root(rootFor(instanceRoot));
    const QList<Set> sets = list(instanceRoot);
    set.longest = std::max(set.longest, set.seconds);
    if (!gameRoot.isEmpty()) {
        const PlaySetup::Setup last = sets.isEmpty() ? PlaySetup::Setup() : sets.first().setup;
        PlaySetup::readFiles(gameRoot, set.setup, last);
        PlaySetup::learnRestless(set.setup, last, launched);
    }
    if (!sets.isEmpty() && sameMods(sets.first().mods, set.mods)) {
        // The same mods as the last time it went well: the set that is there is simply newer now.
        Set newest = sets.first();
        newest.when = set.when;
        newest.reason = set.reason;
        newest.seconds = set.seconds;
        newest.longest = std::max(newest.longest, set.longest);
        if (set.setup.known) {
            PlaySetup::keepFiles(gameRoot, storedConfig(instanceRoot, newest.id), set.setup, newest.setup);
            newest.setup = set.setup;
        }
        return writeSet(root.filePath(newest.id), newest);
    }

    set.id = QString::number(static_cast<qint64>(set.when));
    const QString dir = root.filePath(set.id);
    if (!QDir().mkpath(dir + QStringLiteral("/files")) || !QDir().mkpath(dir + QStringLiteral("/index")))
        return false;
    for (const Mod& mod : std::as_const(set.mods)) {
        QString source = QDir(modsDir).filePath(mod.file);
        if (!QFileInfo(source).isFile())
            source += QStringLiteral(".disabled");
        // A drive that cannot link keeps the list only: such a set can switch mods on and off, not swap files.
        if (QFileInfo(source).isFile())
            hardLink(source, dir + QStringLiteral("/files/") + mod.file);
        if (!mod.index.isEmpty())
            QFile::copy(QDir(indexDir).filePath(mod.index), dir + QStringLiteral("/index/") + mod.index);
    }
    if (set.setup.known)
        PlaySetup::keepFiles(gameRoot, storedConfig(instanceRoot, set.id), set.setup, {});
    // Written last: a folder without it is not a set.
    if (!writeSet(dir, set)) {
        QDir(dir).removeRecursively();
        return false;
    }

    for (const QString& id : tooMany(list(instanceRoot), keep))
        QDir(root.filePath(id)).removeRecursively();
    return true;
}

bool deploy(const QString& stored, const QString& target)
{
    if (!QFileInfo(stored).isFile() || QFileInfo::exists(target))
        return false;
    return hardLink(stored, target) || QFile::copy(stored, target);
}

}  // namespace GoodSets

GoodSetRecorder* GoodSetRecorder::s_current = nullptr;

GoodSetRecorder::GoodSetRecorder(Library* library, QObject* parent) : QObject(parent), m_library(library)
{
    s_current = this;
    connect(m_library, &Library::changed, this, &GoodSetRecorder::watchAll);
    watchAll();
}

GoodSetRecorder::~GoodSetRecorder()
{
    if (s_current == this)
        s_current = nullptr;
}

void GoodSetRecorder::watchAll()
{
    for (InstanceItem* item : m_library->instances()) {
        if (item->instance())
            watch(item->instance());
    }
}

void GoodSetRecorder::watch(BaseInstance* instance)
{
    if (m_watched.contains(instance))
        return;
    m_watched.insert(instance);
    connect(instance, &QObject::destroyed, this, [this, instance] {
        m_watched.remove(instance);
        m_upSince.remove(instance);
    });
    connect(instance, &BaseInstance::minecraftRunningChanged, this, [this, instance](bool up) {
        if (!up)
            return;
        m_upSince.insert(instance, static_cast<double>(QDateTime::currentMSecsSinceEpoch()));
        FreezeWatch::get()->watch(instance);
        GameSandbox::get()->watch(instance);
    });
    connect(instance, &BaseInstance::launchTaskChanged, this, [this, instance](LaunchTask* task) { attach(instance, task); });
    attach(instance, instance->getLaunchTask());
}

void GoodSetRecorder::attach(BaseInstance* instance, LaunchTask* task)
{
    if (!task)
        return;
    const auto over = [this, instance] {
        if (!m_watched.contains(instance))
            return;
        const double since = m_upSince.take(instance);
        if (since > 0)
            save(instance, static_cast<double>(QDateTime::currentMSecsSinceEpoch()) - since);
    };
    connect(task, &Task::succeeded, this, over);
    // Some games leave with an odd exit code after they said goodbye. The log tells the two apart.
    connect(task, &Task::failed, this, over);
    connect(task, &Task::aborted, this, [this, instance] { m_upSince.remove(instance); });
}

QList<GoodSets::Mod> GoodSetRecorder::modsOf(BaseInstance* instance)
{
    QList<GoodSets::Mod> out;
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    ModFolderModel* model = minecraft ? minecraft->loaderModList() : nullptr;
    if (!model)
        return out;
    // The metadata files as they are spelled on disk.
    QHash<QString, QString> indexNames;
    for (const QString& name : model->indexDir().entryList(QDir::Files))
        indexNames.insert(name.toLower(), name);
    const QList<Resource*> resources = model->allResources();
    out.reserve(resources.size());
    for (Resource* resource : resources) {
        const auto* mod = dynamic_cast<const ::Mod*>(resource);
        if (!mod || !mod->fileinfo().isFile())
            continue;
        GoodSets::Mod entry;
        entry.file = mod->internalId();
        if (entry.file.endsWith(QLatin1String(".disabled")))
            entry.file.chop(9);
        entry.key = GoodSets::keyOf(mod->modId(), entry.file);
        entry.name = mod->name();
        entry.version = mod->version();
        entry.enabled = mod->enabled();
        if (mod->metadata())
            entry.index = indexNames.value(GoodSets::indexName(mod->metadata()->slug).toLower());
        out.append(entry);
    }
    return out;
}

PlaySetup::Setup GoodSetRecorder::setupOf(BaseInstance* instance)
{
    PlaySetup::Setup out;
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    PackProfile* profile = minecraft ? minecraft->getPackProfile() : nullptr;
    if (!profile)
        return out;
    out.known = true;
    out.minecraft = profile->getComponentVersion(QStringLiteral("net.minecraft"));
    static const QList<std::pair<QString, QString>> loaders{
        { QStringLiteral("net.fabricmc.fabric-loader"), QStringLiteral("Fabric") },   { QStringLiteral("org.quiltmc.quilt-loader"), QStringLiteral("Quilt") },
        { QStringLiteral("net.neoforged"), QStringLiteral("NeoForge") },              { QStringLiteral("net.minecraftforge"), QStringLiteral("Forge") },
        { QStringLiteral("com.mumfrey.liteloader"), QStringLiteral("LiteLoader") },
    };
    for (const auto& [uid, name] : loaders) {
        if (const QString version = profile->getComponentVersion(uid); !version.isEmpty()) {
            out.loader = uid;
            out.loaderName = name;
            out.loaderVersion = version;
            break;
        }
    }
    SettingsObject* settings = instance->settings();
    out.javaManaged = settings->get(QStringLiteral("AutomaticJava")).toBool();
    out.javaPath = settings->get(QStringLiteral("JavaPath")).toString();
    out.javaVersion = settings->get(QStringLiteral("JavaVersion")).toString();
    out.memory = settings->get(QStringLiteral("MaxMemAlloc")).toInt();
    out.args = settings->get(QStringLiteral("JvmArgs")).toString().simplified();
    out.boost = ::RuntimeSwitches::read(settings).boost;
    out.portal = BuildConfig.printableVersionString();
    return out;
}

void GoodSetRecorder::save(BaseInstance* instance, double playedMs)
{
    // A test of the search for a broken mod runs with half the mods off on purpose; that is nobody's working set.
    if (ModHold::live(instance->instanceRoot()) || ModHold::held(instance->instanceRoot()))
        return;
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    ModFolderModel* model = minecraft ? minecraft->loaderModList() : nullptr;
    if (!model)
        return;
    GoodSets::Set set;
    set.when = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    set.mods = modsOf(instance);
    if (set.mods.isEmpty())
        return;
    set.setup = setupOf(instance);
    const CrashWatch::Ask ask = CrashWatch::askFor(instance);
    const QString root = instance->instanceRoot();
    const QString mods = model->dir().absolutePath();
    const QString index = model->indexDir().absolutePath();
    const QString id = instance->id();
    QPointer<GoodSetRecorder> self(this);
    (void)QtConcurrent::run([self, root, mods, index, id, ask, playedMs, set] {
        const CrashCase::Run run = CrashCase::lastRun(ask.game, ask.launched, ask.quietFrom, ask.quietTo);
        if (run.found || !(run.how.stopping || CrashCase::closedCleanly(run.log)))
            return;
        // A log without times says that a world was reached but not for how long. Half of the time the game ran has to do
        // then, for all it takes to load and to sit in menus.
        const bool timeless = run.how.stage == RunStage::World && run.how.worldSeconds == 0;
        const int inWorld = timeless ? static_cast<int>(playedMs / 1000) / 2 : run.how.worldSeconds;
        if (inWorld < RunStage::kGoodWorldSeconds)
            return;
        GoodSets::Set good = set;
        good.seconds = inWorld;
        const int minutes = inWorld / 60;
        good.reason = minutes >= 60 ? tr("Ran well for %1 h %2 min in a world").arg(minutes / 60).arg(minutes % 60) : tr("Ran well for %1 min in a world").arg(minutes);
        if (!GoodSets::capture(root, mods, index, good, 3, ask.game, ask.launched))
            return;
        QMetaObject::invokeMethod(
            qApp,
            [self, id] {
                if (self)
                    emit self->captured(id);
            },
            Qt::QueuedConnection);
    });
}

}  // namespace Portal
