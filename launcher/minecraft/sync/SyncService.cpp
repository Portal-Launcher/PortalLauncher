// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/SyncService.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QUrl>
#include <QDebug>

#include <algorithm>
#include <exception>
#include <mutex>

#include "Application.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "PrivateServers.h"
#include "minecraft/sync/SyncRules.h"
#include "settings/SettingsObject.h"

namespace Sync {

namespace {

// How many copies the page remembers, and how many instance applies the engine keeps backups for.
// A first copy touches every instance at once, so the engine's own limit has to be well above a library's size.
constexpr int kBatchLimit = 60;
constexpr int kHistoryLimit = 400;

const char* const kOn = "SettingsSyncOn";
const char* const kCategories = "SettingsSyncCategories";
const char* const kScope = "SettingsSyncScope";
const char* const kChosen = "SettingsSyncChosen";
const char* const kRule = "SettingsSyncRule";
const char* const kFixed = "SettingsSyncFixedSource";
const char* const kFirst = "SettingsSyncFirstSource";
const char* const kUnseen = "SettingsSyncUnseenCategories";
const char* const kAutomatic = "SettingsSyncAutomatic";
const char* const kOptOuts = "SettingsSyncOptOuts";

// Ids go into one line of the launcher's settings file, so anything that could confuse it is escaped.
QString pack(const QString& text)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(text));
}

QString unpack(const QString& text)
{
    return QUrl::fromPercentEncoding(text.toLatin1());
}

QString packList(const QStringList& list)
{
    QStringList out;
    for (const QString& item : list)
        out.append(pack(item));
    return out.join(QLatin1Char(','));
}

QStringList unpackList(const QString& text)
{
    QStringList out;
    for (const QString& item : text.split(QLatin1Char(','), Qt::SkipEmptyParts))
        out.append(unpack(item));
    return out;
}

QString categoryList(Categories categories)
{
    QStringList ids;
    for (const Category category : categoryOrder()) {
        if (categories.testFlag(category))
            ids.append(categoryId(category));
    }
    return ids.join(QLatin1Char(','));
}

Categories categoriesFrom(const QString& text)
{
    Categories out;
    for (const QString& id : text.split(QLatin1Char(','), Qt::SkipEmptyParts))
        out |= categoryFromId(id.trimmed());
    return out;
}

QString packOptOuts(const QHash<QString, Categories>& optOuts)
{
    QStringList entries;
    for (auto it = optOuts.constBegin(); it != optOuts.constEnd(); ++it) {
        QString ids = categoryList(it.value());
        if (!ids.isEmpty())
            entries.append(pack(it.key()) + QLatin1Char('=') + ids.replace(QLatin1Char(','), QLatin1Char('|')));
    }
    entries.sort();
    return entries.join(QLatin1Char(','));
}

QHash<QString, Categories> unpackOptOuts(const QString& text)
{
    QHash<QString, Categories> out;
    for (const QString& entry : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const qsizetype eq = entry.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const Categories categories = categoriesFrom(QString(entry.mid(eq + 1)).replace(QLatin1Char('|'), QLatin1Char(',')));
        if (categories.toInt() != 0)
            out.insert(unpack(entry.left(eq)), categories);
    }
    return out;
}

QDateTime playedAtOf(const Facts& facts)
{
    return QFileInfo(QDir(facts.gameDir).filePath(Files::Options)).lastModified();
}

void copyTree(const QString& from, const QString& to)
{
    QDir().mkpath(to);
    const QDir source(from);
    for (const QFileInfo& info : source.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot)) {
        const QString target = QDir(to).filePath(info.fileName());
        if (info.isDir())
            copyTree(info.absoluteFilePath(), target);
        else
            QFile::copy(info.absoluteFilePath(), target);
    }
}

QString describeProblem(const Participant& instance, const QString& error)
{
    return QObject::tr("%1: %2").arg(instance.name.isEmpty() ? instance.id : instance.name, error);
}

// Set while the engine writes into the instances.
class Copying {
   public:
    explicit Copying(std::atomic_bool& flag) : m_flag(flag) { m_flag = true; }
    ~Copying() { m_flag = false; }
    Q_DISABLE_COPY_MOVE(Copying)

   private:
    std::atomic_bool& m_flag;
};

#ifdef Q_OS_WIN
constexpr Qt::CaseSensitivity PathCase = Qt::CaseInsensitive;
#else
constexpr Qt::CaseSensitivity PathCase = Qt::CaseSensitive;
#endif

}  // namespace

Categories defaultCategories()
{
    return Category::Controls | Category::Video | Category::Audio | Category::Accessibility | Category::Skin | Category::ServerList;
}

void Options::leaveOut(const QString& instanceId, const QStringList& everybody)
{
    // A list from an earlier choice says nothing about who takes part now.
    if (scope != QLatin1String("chosen"))
        chosen = everybody;
    scope = QStringLiteral("chosen");
    chosen.removeAll(instanceId);
}

void Options::startOver(const QString& instanceId)
{
    chosen.removeAll(instanceId);
    optOuts.remove(instanceId);
    // Nobody picked this one to copy from. While the rule asks for a source it stays gone until one is picked: an empty
    // one would mean the instance played last. firstSource needs nothing, as its list is looked through before a copy.
    if (fixedSource == instanceId)
        fixedSource = rule == QLatin1String("fixed") ? LostSource : QString();
}

Facts factsOf(BaseInstance* instance)
{
    Facts facts;
    if (!instance)
        return facts;
    facts.id = instance->id();
    facts.name = instance->name();
    facts.gameDir = instance->gameRoot();
    facts.busy = instance->isRunning();
    if (auto* minecraft = dynamic_cast<MinecraftInstance*>(instance)) {
        if (PackProfile* profile = minecraft->getPackProfile())
            facts.minecraftVersion = profile->getComponentVersion(QStringLiteral("net.minecraft"));
    }
    return facts;
}

Service::Service(SettingsObject* settings, const QString& dataDir, QObject* parent) : QObject(parent), m_settings(settings), m_dir(dataDir)
{
    const auto add = [this](const char* id, const QVariant& value) {
        if (!m_settings->contains(QString::fromLatin1(id)))
            m_settings->registerSetting(QString::fromLatin1(id), value);
    };
    add(kOn, false);
    add(kCategories, categoryList(defaultCategories()));
    add(kScope, QStringLiteral("all"));
    add(kChosen, QString());
    add(kRule, QStringLiteral("lastPlayed"));
    add(kFixed, QString());
    add(kFirst, QString());
    add(kUnseen, QString());
    add(kAutomatic, true);
    add(kOptOuts, QString());
    load();

    // The engine keeps its shared values and baselines in the data folder, and the backups of
    // replaced files with the instance they came from, so they go when the instance does.
    m_sync = std::make_unique<SettingsSync>(m_dir, QString());
    m_sync->setMergeHook(&m_merger);
    m_sync->setBackupRootFor([](const Participant& instance) { return backupRootOf(instance); });
    m_pool.setMaxThreadCount(1);
    loadHolds();
    loadBatches();
    refreshBatches();
    publish();
}

Service::~Service() = default;

Service* Service::instance()
{
    static Service* service = nullptr;
    if (!service && APPLICATION_DYN) {
        service = new Service(APPLICATION->settings(), FS::PathCombine(APPLICATION->dataRoot(), "sync"), APPLICATION);
        service->setExists([](const QString& id) {
            const InstanceList* list = APPLICATION->instances();
            // one that is still being loaded may be anywhere
            return !list || !list->isLoaded() || list->getInstanceById(id) != nullptr;
        });
    }
    return service;
}

QString Service::backupRootOf(const Participant& instance)
{
    // the game folder sits directly in the instance folder
    return FS::PathCombine(QFileInfo(instance.gameDir).absoluteDir().absolutePath(), "backups", "settings-sync");
}

QString Service::changeId(const QString& instanceId, const Change& change)
{
    return change.key.isEmpty() ? instanceId + QLatin1Char('/') + change.file : instanceId + QLatin1Char('/') + change.file + QLatin1Char('/') + change.key;
}

// ---- options ------------------------------------------------------------

void Service::load()
{
    Options options;
    options.enabled = m_settings->get(QString::fromLatin1(kOn)).toBool();
    options.categories = categoriesFrom(m_settings->get(QString::fromLatin1(kCategories)).toString());
    const QString scope = m_settings->get(QString::fromLatin1(kScope)).toString();
    options.scope = scope == QLatin1String("chosen") ? scope : QStringLiteral("all");
    options.chosen = unpackList(m_settings->get(QString::fromLatin1(kChosen)).toString());
    options.rule = m_settings->get(QString::fromLatin1(kRule)).toString() == QLatin1String("fixed") ? QStringLiteral("fixed") : QStringLiteral("lastPlayed");
    options.fixedSource = m_settings->get(QString::fromLatin1(kFixed)).toString();
    options.firstSource = m_settings->get(QString::fromLatin1(kFirst)).toString();
    options.unseen = categoriesFrom(m_settings->get(QString::fromLatin1(kUnseen)).toString());
    options.automatic = m_settings->get(QString::fromLatin1(kAutomatic)).toBool();
    options.optOuts = unpackOptOuts(m_settings->get(QString::fromLatin1(kOptOuts)).toString());
    QMutexLocker lock(&m_optionsLock);
    m_options = options;
}

void Service::save() const
{
    const Options options = this->options();
    SettingsObject::Lock lock(m_settings);
    m_settings->set(QString::fromLatin1(kOn), options.enabled);
    m_settings->set(QString::fromLatin1(kCategories), categoryList(options.categories));
    m_settings->set(QString::fromLatin1(kScope), options.scope);
    m_settings->set(QString::fromLatin1(kChosen), packList(options.chosen));
    m_settings->set(QString::fromLatin1(kRule), options.rule);
    m_settings->set(QString::fromLatin1(kFixed), options.fixedSource);
    m_settings->set(QString::fromLatin1(kFirst), options.firstSource);
    m_settings->set(QString::fromLatin1(kUnseen), categoryList(options.unseen));
    m_settings->set(QString::fromLatin1(kAutomatic), options.automatic);
    m_settings->set(QString::fromLatin1(kOptOuts), packOptOuts(options.optOuts));
}

Options Service::options() const
{
    QMutexLocker lock(&m_optionsLock);
    return m_options;
}

void Service::setOptions(const Options& options)
{
    Options clean = options;
    if (clean.scope != QLatin1String("chosen"))
        clean.scope = QStringLiteral("all");
    if (clean.rule != QLatin1String("fixed"))
        clean.rule = QStringLiteral("lastPlayed");
    clean.unseen = clean.unseen & clean.categories;
    {
        QMutexLocker lock(&m_optionsLock);
        if (m_options == clean)
            return;
        m_options = clean;
    }
    save();
    emit optionsChanged();
}

void Service::switchOn(Categories kinds, const Facts& source)
{
    Options options = this->options();
    const Categories fresh = kinds & ~options.categories;
    options.categories |= kinds;
    // The first copy takes in every kind that is on by then, and with sync off there is nothing to start.
    if (fresh.toInt() != 0 && options.enabled && options.firstSource.isEmpty()) {
        options.unseen |= fresh;
        // What was shared before the kind was switched off is older than what the instances have now.
        later([this, fresh] {
            QString error;
            if (m_sync->dropShared(fresh, &error))
                return true;
            qWarning().noquote() << "Settings sync could not start a kind of setting over yet:" << error;
            return false;
        });
        const Categories given = fresh & ~options.optOuts.value(source.id);
        if (!source.id.isEmpty() && given.toInt() != 0) {
            later([this, given, participant = source.participant(), played = playedAtOf(source)] {
                const HarvestResult result = m_sync->share(participant, given, played);
                if (result.outcome != Outcome::Failed)
                    return true;
                qWarning().noquote() << describeProblem(participant, result.error);
                return false;
            });
        }
    }
    setOptions(options);
}

// Which of the kinds switched on lately have the values they start with. None while something still waits for the store.
Categories Service::startedOver(const Options& options)
{
    QMutexLocker lock(&m_waitingLock);
    return m_waiting.isEmpty() ? options.unseen : Categories();
}

Config Service::configFor(const Options& options) const
{
    Config config;
    config.enabled = options.categories;
    // a fixed source that was never picked would leave everything out; the last played rule is the safer reading
    const bool fixed = options.rule == QLatin1String("fixed") && !options.fixedSource.isEmpty();
    config.policy = fixed ? ConflictPolicy::FixedSource : ConflictPolicy::LastPlayedWins;
    config.fixedSourceId = options.fixedSource;
    config.categoryOptOuts = options.optOuts;
    config.historyLimit = kHistoryLimit;
    return config;
}

Config Service::firstConfig(const Options& options) const
{
    Config config = configFor(options);
    config.policy = ConflictPolicy::FixedSource;
    config.fixedSourceId = options.firstSource;
    return config;
}

// ---- the launch hooks -----------------------------------------------------

namespace {

QString countOf(int count, const QString& one, const QString& many)
{
    return count == 1 ? one : many.arg(count);
}

QString newSyncId()
{
    return QStringLiteral("s-") + QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddHHmmsszzz")) + QLatin1Char('-') +
           QString::number(QRandomGenerator::global()->bounded(0x10000), 16);
}

void logWarnings(const HookReport& report)
{
    for (const HookLine& line : report.lines) {
        if (line.warning)
            qWarning().noquote() << line.text;
    }
}

}  // namespace

// The caller has m_engineLock afterwards when this is true. A look stops at the next instance, which is a matter of
// milliseconds; a copy is not waited for.
bool Service::enterForLaunch()
{
    ++m_launches;
    const bool entered = m_engineLock.tryLock(m_copying ? 0 : 250);
    --m_launches;
    if (entered)
        catchUp();
    return entered;
}

// Everybody who has taken m_engineLock calls this first.
void Service::catchUp()
{
    if (m_sync->storeState() == SyncStore::LoadState::Unreadable && m_sync->storeReady()) {
        refreshBatches();
        emit activity();
    }
    QList<std::function<bool()>> jobs;
    {
        QMutexLocker lock(&m_waitingLock);
        jobs.swap(m_waiting);
    }
    // One that cannot be done yet holds back the ones after it: they may be about the same instance.
    const bool any = !jobs.isEmpty();
    while (!jobs.isEmpty() && jobs.first()())
        jobs.removeFirst();
    if (any)
        publish();
    if (jobs.isEmpty())
        return;
    QMutexLocker lock(&m_waitingLock);
    m_waiting = jobs + m_waiting;
}

void Service::later(std::function<bool()> job)
{
    {
        QMutexLocker lock(&m_waitingLock);
        m_waiting.append(std::move(job));
    }
    m_pool.start([this] {
        std::lock_guard<QMutex> lock(m_engineLock);
        catchUp();
    });
}

void Service::setInUse(const QString& instanceId, bool on)
{
    QMutexLocker lock(&m_useLock);
    if (on)
        m_inUse.insert(instanceId);
    else
        m_inUse.remove(instanceId);
}

bool Service::inUse(const QString& instanceId) const
{
    QMutexLocker lock(&m_useLock);
    return m_inUse.contains(instanceId);
}

bool Service::sourceGone(const Options& options) const
{
    if (options.rule != QLatin1String("fixed") || options.fixedSource.isEmpty())
        return false;
    return options.fixedSource == LostSource || (m_exists && !m_exists(options.fixedSource));
}

void Service::forget(const QString& instanceId)
{
    if (!QDir(m_dir).exists())
        return;
    later([this, instanceId] { return m_sync->forget(instanceId); });
}

void Service::made(const QString& instanceId)
{
    Options options = this->options();
    options.startOver(instanceId);
    if (QDir(m_dir).exists()) {
        later([this, instanceId] {
            QMutexLocker held(&m_holdLock);
            if (m_holds.remove(instanceId))
                saveHolds();
            return true;
        });
    }
    setOptions(options);
}

void Service::renamed(const QString& oldId, const QString& newId, const QString& oldRoot, const QString& newRoot)
{
    if (oldId == newId)
        return;
    Options options = this->options();
    options.startOver(newId);
    for (QString& id : options.chosen) {
        if (id == oldId)
            id = newId;
    }
    if (options.optOuts.contains(oldId))
        options.optOuts.insert(newId, options.optOuts.take(oldId));
    if (options.fixedSource == oldId)
        options.fixedSource = newId;
    if (options.firstSource == oldId)
        options.firstSource = newId;
    if (QDir(m_dir).exists()) {
        const auto moved = [from = QDir::cleanPath(oldRoot), to = QDir::cleanPath(newRoot)](const QString& path) {
            const QString clean = QDir::cleanPath(path);
            return clean.startsWith(from + QLatin1Char('/'), PathCase) ? to + clean.mid(from.size()) : path;
        };
        later([this, oldId, newId, moved] {
            QString error;
            if (!m_sync->renamed(oldId, newId, moved, &error)) {
                qWarning().noquote() << "Settings sync does not know the new name of" << oldId << "yet:" << error;
                return false;
            }
            QMutexLocker held(&m_holdLock);
            const bool left = m_holds.remove(newId);
            const QList<Hold> holds = m_holds.take(oldId);
            if (!holds.isEmpty())
                m_holds.insert(newId, holds);
            if (left || !holds.isEmpty())
                saveHolds();
            return true;
        });
    }
    setOptions(options);
}

void Service::filesReplaced(const Facts& instance)
{
    if (!QDir(m_dir).exists())
        return;
    later([this, participant = instance.participant()] { return m_sync->filesReplaced(participant, false); });
}

void Service::beforeUpdate(const Facts& instance)
{
    setInUse(instance.id, true);
    const Options options = this->options();
    if (!options.enabled || !options.gives(instance.id) || !options.firstSource.isEmpty() || !QDir(m_dir).exists())
        return;
    // What the player changed since the last launch is in the files that are about to go.
    std::lock_guard<QMutex> lock(m_engineLock);
    catchUp();
    m_sync->setConfig(configFor(options));
    const HarvestResult result = m_sync->harvest(instance.participant(), playedAtOf(instance));
    if (result.outcome == Outcome::Failed)
        qWarning().noquote() << describeProblem(instance.participant(), result.error);
}

void Service::afterUpdate(const Facts& instance, bool replaced)
{
    if (replaced && QDir(m_dir).exists()) {
        std::lock_guard<QMutex> lock(m_engineLock);
        catchUp();
        const Participant participant = instance.participant();
        QString error;
        if (!m_sync->filesReplaced(participant, true, &error)) {
            qWarning().noquote() << describeProblem(participant, error);
            QMutexLocker waiting(&m_waitingLock);
            m_waiting.append([this, participant] { return m_sync->filesReplaced(participant, true); });
        }
    }
    setInUse(instance.id, false);
    emit activity();
}

HookReport Service::beforeLaunch(const Facts& instance)
{
    HookReport report;
    const Options options = this->options();
    // Sync off, an instance that sits out, copying on request only, or a first copy still waiting for its
    // review: in none of these is anything done by itself.
    if (!options.enabled || !options.gives(instance.id) || !options.automatic || !options.firstSource.isEmpty())
        return report;
    // Everything may be copied from one that is left out itself. It gives what it has and keeps its own settings.
    const bool receives = options.takesPart(instance.id);
    if (sourceGone(options)) {
        // Its old values would go over whatever is changed anywhere, launch after launch.
        report.lines.append({ QObject::tr("Settings sync did nothing: the instance it copies from is no longer there. Choose another one in Settings."), true });
        logWarnings(report);
        return report;
    }

    // a copy from the settings page may be writing; the launch must not wait for it
    if (!enterForLaunch()) {
        report.lines.append({ QObject::tr("Settings sync is busy copying from the settings page, so it skipped this launch."), true });
        logWarnings(report);
        return report;
    }
    std::unique_lock<QMutex> lock(m_engineLock, std::adopt_lock);

    const Participant participant = instance.participant();
    Config config = configFor(options);
    config.heldBack = options.unseen;
    m_sync->setConfig(config);
    report.ran = true;
    try {
        LaunchStepResult step;
        bool holds = false;
        bool unknown = false;
        {
            QMutexLocker held(&m_holdLock);
            // Without the list a value somebody turned down would be put in after all.
            unknown = !m_holdFile.tryAgain([this](const QByteArray& data) { return takeInHolds(data); });
            holds = m_holds.contains(instance.id);
        }
        if (unknown) {
            step.apply.outcome = Outcome::Failed;
            step.apply.error = QObject::tr("the list of settings you kept out of it cannot be read right now");
        } else if (receives && !holds) {
            step = m_sync->beforeLaunch(participant);
        } else {
            // the same two steps the engine takes, with the changes the person declined taken out of the plan
            step.harvest = m_sync->harvest(participant, playedAtOf(instance));
            if (step.harvest.outcome == Outcome::Failed) {
                step.apply.outcome = Outcome::Failed;
                step.apply.error = step.harvest.error;
            } else if (receives) {
                Plan plan = m_sync->plan(participant);
                if (plan.outcome == Outcome::Ok)
                    settle(instance.id, plan.changes, {}, true);
                step.apply = m_sync->apply(plan);
            }
        }

        if (step.apply.outcome == Outcome::Failed || step.apply.outcome == Outcome::Conflict) {
            report.lines.append({ QObject::tr("Settings sync did not change this instance: %1").arg(step.apply.error), true });
        } else if (!step.apply.applied.isEmpty()) {
            report.changed = int(step.apply.applied.size());
            const QString source = sourceNameOf(step.apply.applied);
            const QString what = countOf(report.changed, QObject::tr("1 setting"), QObject::tr("%1 settings"));
            report.lines.append({ source.isEmpty() ? QObject::tr("Settings sync: %1 copied into this instance.").arg(what)
                                                   : QObject::tr("Settings sync: %1 copied into this instance from %2.").arg(what, source),
                                  false });
            Batch batch;
            batch.syncId = newSyncId();
            batch.at = QDateTime::currentDateTimeUtc();
            batch.source = source;
            batch.changes = report.changed;
            batch.instances = 1;
            batch.automatic = true;
            batch.entryIds.append(step.apply.historyId);
            recordBatch(batch);
        }
    } catch (const std::exception& error) {
        report.lines.append({ QObject::tr("Settings sync stopped on an error: %1").arg(QString::fromUtf8(error.what())), true });
    } catch (...) {
        report.lines.append({ QObject::tr("Settings sync stopped on an unknown error."), true });
    }
    publish();
    lock.unlock();
    logWarnings(report);
    emit activity();
    return report;
}

HookReport Service::afterExit(const Facts& instance)
{
    HookReport report;
    const Options options = this->options();
    const bool gives = options.enabled && options.gives(instance.id);
    if (gives && (!options.automatic || !options.firstSource.isEmpty() || sourceGone(options)))
        return report;
    // With sync off, or with this instance left out, the engine forgets what it knew of the instance, so that
    // what the person changes meanwhile is not taken for a change when it joins again. It writes no game file.
    if (!gives && !QDir(m_dir).exists())
        return report;

    if (!enterForLaunch()) {
        if (gives) {
            report.lines.append({ QObject::tr("Settings sync is busy copying from the settings page, so it did not collect this session's changes."), true });
            logWarnings(report);
        }
        return report;
    }
    std::unique_lock<QMutex> lock(m_engineLock, std::adopt_lock);

    Config config = configFor(options);
    if (!gives)
        config.optedOut.insert(instance.id);
    m_sync->setConfig(config);
    report.ran = true;
    try {
        const HarvestResult result = m_sync->afterExit(instance.participant());
        if (result.outcome == Outcome::Failed) {
            report.lines.append({ QObject::tr("Settings sync could not collect this session's changes: %1").arg(result.error), true });
        } else if (gives && !result.stored.isEmpty()) {
            report.changed = int(result.stored.size());
            report.lines.append({ QObject::tr("Settings sync: %1 changed in this session, shared with your other instances.")
                                      .arg(countOf(report.changed, QObject::tr("1 setting"), QObject::tr("%1 settings"))),
                                  false });
        }
    } catch (const std::exception& error) {
        report.lines.append({ QObject::tr("Settings sync stopped on an error: %1").arg(QString::fromUtf8(error.what())), true });
    } catch (...) {
        report.lines.append({ QObject::tr("Settings sync stopped on an unknown error."), true });
    }
    publish();
    lock.unlock();
    logWarnings(report);
    emit activity();
    return report;
}

// ---- looking, copying, undoing ----------------------------------------------

// Splits a plan in two. What stays in `planned` is written now. The rest is declined: either the
// person unticked it just now (`declined`), or an earlier decline still stands (`honourHolds`).
// Declines are remembered by value, so they lapse by themselves when the shared value moves on.
void Service::settle(const QString& instanceId, QList<Change>& planned, const QSet<QString>& declined, bool honourHolds)
{
    QMutexLocker lock(&m_holdLock);
    const QList<Hold> before = m_holds.value(instanceId);
    QList<Change> keep;
    QList<Hold> after;
    for (const Change& change : std::as_const(planned)) {
        const Hold hold{ change.file, change.key, change.to };
        if (declined.contains(changeId(instanceId, change)) || (honourHolds && before.contains(hold)))
            after.append(hold);
        else
            keep.append(change);
    }
    planned = keep;
    if (after == before)
        return;
    if (after.isEmpty())
        m_holds.remove(instanceId);
    else
        m_holds.insert(instanceId, after);
    saveHolds();
}

bool Service::isHeld(const QString& instanceId, const Change& change) const
{
    QMutexLocker lock(&m_holdLock);
    return m_holds.value(instanceId).contains(Hold{ change.file, change.key, change.to });
}

namespace {

void collect(Review& review, const Plan& plan, const Service& service)
{
    if (plan.outcome == Outcome::Failed) {
        review.problems.append(describeProblem(plan.instance, plan.error));
        review.unseen.append(plan.instance.id);
        return;
    }
    // not started yet, left out, or the source itself: nothing to say about it
    if (plan.outcome != Outcome::Ok || plan.changes.isEmpty())
        return;
    ReviewGroup group;
    group.instance = plan.instance;
    group.changes = plan.changes;
    group.skipped = plan.skipped;
    review.groups.append(group);
    for (const Change& change : plan.changes) {
        if (service.isHeld(plan.instance.id, change))
            review.held.insert(Service::changeId(plan.instance.id, change));
    }
}

}  // namespace

Review Service::check(const QList<Facts>& instances)
{
    const Options options = this->options();
    if (!options.firstSource.isEmpty())
        return checkFirst(options, instances);

    Review review;
    std::lock_guard<QMutex> lock(m_engineLock);
    catchUp();
    review.seen = startedOver(options);
    m_sync->setConfig(configFor(options));
    const bool fixed = m_sync->config().policy == ConflictPolicy::FixedSource;
    if (fixed && std::none_of(instances.cbegin(), instances.cend(), [&](const Facts& facts) { return facts.id == options.fixedSource; })) {
        review.problems.append(QObject::tr("The instance to copy from is no longer there."));
        review.sourceFailed = true;
        return review;
    }

    // A kind switched on lately has been looked at only when it was in every instance that takes part: the next
    // launch of one that was left out would change settings nobody has seen in the list.
    const auto leftOut = [&](const QString& id) {
        if (!fixed || id != options.fixedSource)
            review.seen = Categories();
    };
    QList<Facts> members;
    for (const Facts& facts : instances) {
        if (!options.gives(facts.id))
            continue;
        if (facts.busy)
            leftOut(facts.id);
        else
            members.append(facts);
    }
    // whether a game is starting, asked before every instance: it does not wait for all of them
    const auto stop = [&] {
        review.stopped = m_launches > 0;
        return review.stopped;
    };
    // what the game saved since the last launch, which nobody collected (a crash, a killed launcher)
    for (const Facts& facts : std::as_const(members)) {
        if (stop())
            return review;
        if (fixed && facts.id != options.fixedSource)
            continue;
        if (inUse(facts.id)) {
            leftOut(facts.id);
            continue;
        }
        const HarvestResult result = m_sync->harvest(facts.participant(), playedAtOf(facts));
        if (result.outcome == Outcome::Failed) {
            review.problems.append(describeProblem(facts.participant(), result.error));
            leftOut(facts.id);
        }
    }
    publish();
    for (const Facts& facts : std::as_const(members)) {
        if (stop())
            return review;
        // one that only gives is not written to
        if (!options.takesPart(facts.id))
            continue;
        if (inUse(facts.id)) {
            leftOut(facts.id);
            continue;
        }
        collect(review, m_sync->plan(facts.participant()), *this);
        if (review.unseen.contains(facts.id))
            leftOut(facts.id);
    }
    return review;
}

Review Service::checkFirst(const Options& options, const QList<Facts>& instances)
{
    Review review;
    review.first = true;
    review.sourceId = options.firstSource;
    review.sourceFailed = true;  // until it has been read

    const bool fromAccount = options.firstSource == AccountSource;
    QList<SharedValue> offer;
    bool alone = false;
    if (fromAccount) {
        QMutexLocker shared(&m_sharedLock);
        offer = m_offer;
        alone = m_offerAlone;
    }
    if (fromAccount && offer.isEmpty()) {
        review.problems.append(QObject::tr("There is nothing from your other PC to copy."));
        return review;
    }
    const auto source = std::find_if(instances.cbegin(), instances.cend(), [&](const Facts& facts) { return facts.id == options.firstSource; });
    if (!fromAccount && source == instances.cend()) {
        review.problems.append(QObject::tr("The instance to start from is no longer there."));
        return review;
    }

    // The first copy is worked out on a copy of the store: looking at it, or turning sync off
    // again, must not leave the source's values behind as if they had been agreed to.
    QTemporaryDir scratch;
    if (!scratch.isValid()) {
        review.problems.append(QObject::tr("There is no room to work out the first copy."));
        return review;
    }
    std::lock_guard<QMutex> lock(m_engineLock);
    catchUp();
    const QString store = scratch.filePath(QStringLiteral("store"));
    if (QDir(m_dir).exists())
        copyTree(m_dir, store);
    SettingsSync trial(store, scratch.filePath(QStringLiteral("backups")));
    trial.setMergeHook(&m_merger);
    trial.setConfig(firstConfig(options));

    HarvestResult taken;
    if (!fromAccount)
        taken = trial.startFrom(source->participant());
    else if (QString error; !trial.takeFrom(offer, alone, &error)) {
        review.problems.append(error);
        return review;
    }
    if (taken.outcome == Outcome::Failed) {
        review.problems.append(describeProblem(source->participant(), taken.error));
        return review;
    }
    if (taken.outcome == Outcome::NotStartedYet) {
        review.problems.append(QObject::tr("%1 has not been played yet, so it has no settings to copy. Pick another instance to start from.").arg(source->name));
        return review;
    }
    review.sourceFailed = false;
    for (const Facts& facts : instances) {
        // a game that starts while this is only a look goes first
        if (m_launches > 0 && fromAccount) {
            review.stopped = true;
            return review;
        }
        if (facts.id == options.firstSource || !options.takesPart(facts.id) || facts.busy || inUse(facts.id))
            continue;
        collect(review, trial.plan(facts.participant()), *this);
    }
    return review;
}

SyncOutcome Service::syncNow(const QList<Facts>& instances, const QSet<QString>& skipped, const std::function<void(double)>& progress)
{
    const Options options = this->options();
    const bool first = !options.firstSource.isEmpty();
    SyncOutcome outcome;

    std::lock_guard<QMutex> lock(m_engineLock);
    const Copying copying(m_copying);
    catchUp();
    m_sync->setConfig(first ? firstConfig(options) : configFor(options));
    const bool fixed = m_sync->config().policy == ConflictPolicy::FixedSource;
    const QString sourceId = first ? options.firstSource : options.fixedSource;
    const bool hasSource = first || fixed;

    QList<Facts> members;
    QString sourceName;
    // one that takes part and is left out: the kinds switched on lately have to wait for it, as in check()
    bool leftOut = false;
    for (const Facts& facts : instances) {
        if (facts.id == sourceId)
            sourceName = facts.name;
        if (!options.takesPart(facts.id) || (hasSource && facts.id == sourceId))
            continue;
        if (facts.busy)
            leftOut = true;
        else
            members.append(facts);
    }

    // Take in what the game saved that nobody collected. With a source, that is the source's file only: its
    // values become the shared ones, which for the first copy is the moment they really do.
    const bool fromAccount = first && options.firstSource == AccountSource;
    if (fromAccount) {
        QList<SharedValue> offer;
        bool alone = false;
        {
            QMutexLocker shared(&m_sharedLock);
            offer = m_offer;
            alone = m_offerAlone;
        }
        if (QString error; offer.isEmpty() || !m_sync->takeFrom(offer, alone, &error)) {
            outcome.problems.append(offer.isEmpty() ? QObject::tr("There is nothing from your other PC to copy.") : error);
            return outcome;
        }
        sourceName = offer.first().value.sourceName;
    } else if (hasSource) {
        const auto source = std::find_if(instances.cbegin(), instances.cend(), [&](const Facts& facts) { return facts.id == sourceId; });
        if (source == instances.cend()) {
            outcome.problems.append(QObject::tr("The instance to copy from is no longer there."));
            return outcome;
        }
        const HarvestResult taken = first ? m_sync->startFrom(source->participant()) : m_sync->harvest(source->participant(), playedAtOf(*source));
        if (taken.outcome == Outcome::Failed) {
            outcome.problems.append(describeProblem(source->participant(), taken.error));
            return outcome;
        }
        if (first && taken.outcome == Outcome::NotStartedYet) {
            outcome.problems.append(QObject::tr("%1 has not been played yet, so it has no settings to copy. Pick another instance to start from.").arg(source->name));
            return outcome;
        }
        // After an update of its pack it gets its own values back as well.
        if (!first && options.takesPart(sourceId) && !source->busy && !inUse(sourceId))
            members.append(*source);
    } else {
        for (const Facts& facts : std::as_const(members)) {
            if (inUse(facts.id)) {
                leftOut = true;
                continue;
            }
            const HarvestResult result = m_sync->harvest(facts.participant(), playedAtOf(facts));
            if (result.outcome == Outcome::Failed) {
                outcome.problems.append(describeProblem(facts.participant(), result.error));
                leftOut = true;
            }
        }
    }

    QStringList entries;
    QList<Change> applied;
    int done = 0;
    for (const Facts& facts : std::as_const(members)) {
        const bool isSource = hasSource && facts.id == sourceId;
        Plan plan;
        // asked again for each: the game may have been started since this began
        if (inUse(facts.id)) {
            plan.outcome = Outcome::Failed;
            plan.instance = facts.participant();
            plan.error = QObject::tr("Close the game first, then sync again.");
        } else {
            plan = m_sync->plan(facts.participant());
        }
        if (plan.outcome == Outcome::Failed) {
            outcome.problems.append(describeProblem(plan.instance, plan.error));
            leftOut = leftOut || !isSource;
        } else if (plan.outcome == Outcome::Ok) {
            settle(facts.id, plan.changes, skipped, false);
            // An empty plan is still applied: for an instance seen the first time that leaves its baseline.
            const ApplyResult result = m_sync->apply(plan);
            if (result.outcome != Outcome::Ok) {
                outcome.problems.append(describeProblem(plan.instance, result.error));
                leftOut = leftOut || !isSource;
            } else if (!result.historyId.isEmpty()) {
                entries.append(result.historyId);
                applied.append(result.applied);
                outcome.changes += int(result.applied.size());
                outcome.instances += 1;
            }
        }
        ++done;
        if (progress)
            progress(double(done) / double(members.size()));
    }

    outcome.firstDone = first;
    outcome.seen = leftOut ? Categories() : startedOver(options);
    outcome.source = first ? sourceName : sourceNameOf(applied);
    if (!entries.isEmpty()) {
        Batch batch;
        batch.syncId = newSyncId();
        batch.at = QDateTime::currentDateTimeUtc();
        batch.source = outcome.source;
        batch.changes = outcome.changes;
        batch.instances = outcome.instances;
        batch.first = first;
        batch.entryIds = entries;
        recordBatch(batch);
        outcome.syncId = batch.syncId;
    }
    publish();
    emit activity();
    if (fromAccount)
        emit offerTaken();
    return outcome;
}

// ---- the player's other PCs -------------------------------------------------

// The caller has m_engineLock (or is the only one there is). What the pages and the account read never waits for a job.
void Service::publish()
{
    if (m_taking > 0 || m_sync->storeState() == SyncStore::LoadState::Unreadable)
        return;
    QList<SharedValue> travelling;
    for (const QString& file : { Files::Options, Files::OptiFine }) {
        const QHash<QString, StoredValue>& values = m_sync->store().valuesFor(file);
        for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
            if (followsPlayer(file, it.key()))
                travelling.append(SharedValue{ file, it.key(), it.value() });
        }
    }
    std::sort(travelling.begin(), travelling.end(), [](const SharedValue& a, const SharedValue& b) { return a.file != b.file ? a.file < b.file : a.key < b.key; });
    std::optional<QList<ServersDat::Entry>> servers;
    if (m_followServers) {
        ServersDat::File file(m_sync->store().blobPath(Files::Servers));
        if (file.read(1) == ServersDat::File::State::Read) {
            file.servers.removeIf([](const ServersDat::Entry& one) { return one.hidden; });
            servers = PrivateServers::without(file.servers);
        }
    }
    const auto sameValues = [](const SharedValue& a, const SharedValue& b) { return a.file == b.file && a.key == b.key && a.value.value == b.value.value; };
    const auto sameServers = [](const ServersDat::Entry& a, const ServersDat::Entry& b) { return a.address == b.address && a.name == b.name; };
    {
        QMutexLocker lock(&m_sharedLock);
        const bool serversSame = servers.has_value() == m_servers.has_value() &&
                                 (!servers || std::equal(servers->cbegin(), servers->cend(), m_servers->cbegin(), m_servers->cend(), sameServers));
        if (serversSame && std::equal(travelling.cbegin(), travelling.cend(), m_travelling.cbegin(), m_travelling.cend(), sameValues))
            return;
        m_travelling = travelling;
        m_servers = servers;
    }
    emit sharedChanged();
}

QList<SharedValue> Service::travelling() const
{
    QMutexLocker lock(&m_sharedLock);
    return m_travelling;
}

void Service::takeIn(const QList<SharedValue>& values)
{
    if (values.isEmpty())
        return;
    ++m_taking;
    {
        QMutexLocker lock(&m_sharedLock);
        for (const SharedValue& one : values) {
            const auto known = std::find_if(m_travelling.begin(), m_travelling.end(), [&](const SharedValue& has) { return has.file == one.file && has.key == one.key; });
            if (known == m_travelling.end())
                m_travelling.append(one);
            else
                *known = one;
        }
    }
    later([this, values] {
        if (QString error; !m_sync->takeFrom(values, false, &error)) {
            qWarning().noquote() << "What another PC changed could not be saved yet:" << error;
            return false;
        }
        --m_taking;
        emit activity();
        return true;
    });
}

void Service::setOffer(const QList<SharedValue>& values, bool alone)
{
    QMutexLocker lock(&m_sharedLock);
    m_offer = values;
    m_offerAlone = alone;
}

bool Service::offerAlone() const
{
    QMutexLocker lock(&m_sharedLock);
    return m_offerAlone;
}

Review Service::lookAtOffer(const QList<Facts>& instances)
{
    Options options = this->options();
    options.enabled = true;
    options.firstSource = AccountSource;
    return checkFirst(options, instances);
}

void Service::followServers(bool on)
{
    if (m_followServers.exchange(on) != on)
        later([] { return true; });  // publish() comes after every job
}

std::optional<QList<ServersDat::Entry>> Service::sharedServers() const
{
    QMutexLocker lock(&m_sharedLock);
    return m_servers;
}

void Service::takeServers(const QList<ServersDat::Entry>& servers, const QString& from)
{
    if (servers.isEmpty())
        return;
    StoredValue value;
    value.sourceId = AccountSource;
    value.sourceName = from;
    value.updatedAt = QDateTime::currentDateTimeUtc();
    later([this, servers, value] {
        if (QString error; !m_sync->takeServers(servers, value, &error)) {
            qWarning().noquote() << "The servers of another PC could not be added yet:" << error;
            return false;
        }
        emit activity();
        return true;
    });
}

UndoOutcome Service::undo(const QString& syncId, bool force)
{
    UndoOutcome outcome;
    std::lock_guard<QMutex> lock(m_engineLock);
    const Copying copying(m_copying);
    catchUp();
    if (QString error; !m_sync->storeReady(&error)) {
        outcome.problems.append(error);
        return outcome;
    }

    Batch batch;
    bool found = false;
    {
        QMutexLocker batches(&m_batchLock);
        for (const Batch& candidate : std::as_const(m_batches)) {
            if (candidate.syncId == syncId) {
                batch = candidate;
                found = true;
            }
        }
    }
    if (!found) {
        outcome.problems.append(QObject::tr("That sync is no longer in the history."));
        return outcome;
    }

    QHash<QString, HistoryEntry> history;
    for (const HistoryEntry& entry : m_sync->history())
        history.insert(entry.id, entry);

    // the other way round from how they were written
    for (auto it = batch.entryIds.crbegin(); it != batch.entryIds.crend(); ++it) {
        const auto entry = history.constFind(*it);
        if (entry == history.constEnd() || entry->undone)
            continue;
        if (inUse(entry->instance.id)) {
            // The game would write its own settings over the old ones when it closes.
            outcome.problems.append(describeProblem(entry->instance, QObject::tr("Close the game first, then undo.")));
            continue;
        }
        const UndoResult result = m_sync->undo(*it, force);
        if (result.outcome == Outcome::Ok) {
            if (!result.undone.isEmpty())
                ++outcome.restored;
            const auto lists = std::count_if(result.kept.cbegin(), result.kept.cend(), [](const Change& change) { return change.key.isEmpty(); });
            if (const int settings = int(result.kept.size() - lists); settings > 0) {
                outcome.problems.append(describeProblem(
                    entry->instance, countOf(settings, QObject::tr("1 setting was changed again since and stays as it is."),
                                             QObject::tr("%1 settings were changed again since and stay as they are."))));
            }
            if (lists > 0)
                outcome.problems.append(describeProblem(entry->instance, QObject::tr("The server list was changed since and stays as it is.")));
            // The shared values are still what they were, so the next launch would copy them again.
            // The person has just said they do not want them here, so they are held back.
            QMutexLocker held(&m_holdLock);
            QList<Hold> holds = m_holds.value(entry->instance.id);
            for (const Change& change : result.undone) {
                const Hold hold{ change.file, change.key, change.to };
                if (!holds.contains(hold))
                    holds.append(hold);
            }
            if (!holds.isEmpty())
                m_holds.insert(entry->instance.id, holds);
        } else {
            if (result.outcome == Outcome::Conflict)
                outcome.conflict = true;
            outcome.problems.append(describeProblem(entry->instance, result.error));
        }
    }
    {
        QMutexLocker held(&m_holdLock);
        saveHolds();
    }
    refreshBatches();
    emit activity();
    return outcome;
}

QString Service::sourceNameOf(const QList<Change>& changes) const
{
    // the instance that set the newest of these values
    QString name;
    QDateTime newest;
    for (const Change& change : changes) {
        const StoredValue* shared = m_sync->store().find(change.file, change.key.isEmpty() ? WholeFileKey : change.key);
        if (shared && (!newest.isValid() || shared->updatedAt > newest)) {
            newest = shared->updatedAt;
            name = shared->sourceName.isEmpty() ? shared->sourceId : shared->sourceName;
        }
    }
    return name;
}

// ---- the page's list of copies, and the declined changes ------------------------

QList<Batch> Service::batches() const
{
    QMutexLocker lock(&m_batchLock);
    return m_batches;
}

void Service::recordBatch(const Batch& batch)
{
    {
        QMutexLocker lock(&m_batchLock);
        m_batches.prepend(batch);
        while (m_batches.size() > kBatchLimit)
            m_batches.removeLast();
    }
    saveBatches();
    refreshBatches();
}

// Whether a copy can still be undone depends on the engine's history, which prunes old backups by itself.
void Service::refreshBatches()
{
    QHash<QString, HistoryEntry> history;
    for (const HistoryEntry& entry : m_sync->history())
        history.insert(entry.id, entry);

    QMutexLocker lock(&m_batchLock);
    for (Batch& batch : m_batches) {
        int known = 0;
        int undone = 0;
        bool restorable = false;
        for (const QString& id : std::as_const(batch.entryIds)) {
            const auto entry = history.constFind(id);
            if (entry == history.constEnd())
                continue;
            ++known;
            if (entry->undone)
                ++undone;
            else if (QDir(entry->backupDir).exists())
                restorable = true;
        }
        batch.undone = known > 0 && undone == known;
        batch.canUndo = restorable;
    }
}

void Service::loadBatches()
{
    QMutexLocker lock(&m_batchLock);
    m_batches.clear();
    m_batchFile = KeptFile(QDir(m_dir).filePath(QStringLiteral("batches.json")));
    if (const auto data = m_batchFile.read(); data && !takeInBatches(*data))
        m_batchFile.damaged();
}

// The caller holds m_batchLock.
bool Service::takeInBatches(const QByteArray& data)
{
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isArray())
        return false;
    QList<Batch> found;
    for (const QJsonValue& value : doc.array()) {
        const QJsonObject object = value.toObject();
        Batch batch;
        batch.syncId = object.value(QStringLiteral("id")).toString();
        batch.at = QDateTime::fromString(object.value(QStringLiteral("at")).toString(), Qt::ISODateWithMs);
        batch.source = object.value(QStringLiteral("source")).toString();
        batch.changes = object.value(QStringLiteral("changes")).toInt();
        batch.instances = object.value(QStringLiteral("instances")).toInt();
        batch.automatic = object.value(QStringLiteral("automatic")).toBool();
        batch.first = object.value(QStringLiteral("first")).toBool();
        for (const QJsonValue& id : object.value(QStringLiteral("entries")).toArray())
            batch.entryIds.append(id.toString());
        if (!batch.syncId.isEmpty() && batch.at.isValid())
            found.append(batch);
    }
    // Newest first, and what is in memory is newer than the file.
    m_batches.append(found);
    while (m_batches.size() > kBatchLimit)
        m_batches.removeLast();
    return true;
}

void Service::saveBatches()
{
    QMutexLocker lock(&m_batchLock);
    if (!m_batchFile.ready([this](const QByteArray& data) { return takeInBatches(data); })) {
        qWarning() << "The list of earlier syncs cannot be read yet, so it is not written either.";
        return;
    }
    QJsonArray array;
    {
        for (const Batch& batch : m_batches) {
            QJsonObject object;
            object.insert(QStringLiteral("id"), batch.syncId);
            object.insert(QStringLiteral("at"), batch.at.toUTC().toString(Qt::ISODateWithMs));
            object.insert(QStringLiteral("source"), batch.source);
            object.insert(QStringLiteral("changes"), batch.changes);
            object.insert(QStringLiteral("instances"), batch.instances);
            object.insert(QStringLiteral("automatic"), batch.automatic);
            object.insert(QStringLiteral("first"), batch.first);
            object.insert(QStringLiteral("entries"), QJsonArray::fromStringList(batch.entryIds));
            array.append(object);
        }
    }
    if (const QString why = m_batchFile.write(QJsonDocument(array).toJson(QJsonDocument::Compact)); !why.isEmpty())
        qWarning() << "Could not save the list of earlier syncs:" << why;
}

void Service::loadHolds()
{
    QMutexLocker lock(&m_holdLock);
    m_holds.clear();
    m_holdFile = KeptFile(QDir(m_dir).filePath(QStringLiteral("holds.json")),
                          tr("It could not be read, so settings you kept out of the sync are not kept out anymore."));
    if (const auto data = m_holdFile.read(); data && !takeInHolds(*data))
        m_holdFile.damaged();
}

// The caller holds m_holdLock. Goes under what is here already.
bool Service::takeInHolds(const QByteArray& data)
{
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        QList<Hold> holds;
        for (const QJsonValue& value : it.value().toArray()) {
            const QJsonObject object = value.toObject();
            holds.append(Hold{ object.value(QStringLiteral("file")).toString(), object.value(QStringLiteral("key")).toString(),
                               object.value(QStringLiteral("value")).toString() });
        }
        if (!holds.isEmpty() && !m_holds.contains(it.key()))
            m_holds.insert(it.key(), holds);
    }
    return true;
}

// The caller holds m_holdLock.
void Service::saveHolds()
{
    if (!m_holdFile.ready([this](const QByteArray& data) { return takeInHolds(data); })) {
        qWarning() << "The settings kept out of the sync cannot be read yet, so they are not written either.";
        return;
    }
    QJsonObject root;
    for (auto it = m_holds.constBegin(); it != m_holds.constEnd(); ++it) {
        QJsonArray array;
        for (const Hold& hold : it.value()) {
            QJsonObject object;
            object.insert(QStringLiteral("file"), hold.file);
            object.insert(QStringLiteral("key"), hold.key);
            object.insert(QStringLiteral("value"), hold.value);
            array.append(object);
        }
        root.insert(it.key(), array);
    }
    if (const QString why = m_holdFile.write(QJsonDocument(root).toJson(QJsonDocument::Compact)); !why.isEmpty())
        qWarning() << "Could not save the settings kept out of the sync:" << why;
}

}  // namespace Sync
