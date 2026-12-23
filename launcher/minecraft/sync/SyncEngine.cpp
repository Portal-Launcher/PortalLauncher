// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/SyncEngine.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>

#include <algorithm>
#include <map>

#include "KeptFile.h"
#include "minecraft/GameOptions.h"
#include "minecraft/sync/OptionsDocument.h"
#include "minecraft/sync/SyncRules.h"
#include "minecraft/sync/SyncValues.h"

namespace Sync {

namespace {

#ifdef Q_OS_WIN
constexpr Qt::CaseSensitivity PathCase = Qt::CaseInsensitive;
#else
constexpr Qt::CaseSensitivity PathCase = Qt::CaseSensitive;
#endif

// In a snapshot: an update has replaced the files, and the shared values have not been put back yet.
// It has the shape of a file with one key, so an older Portal passes over it.
const QString ReplacedMark = QStringLiteral("#replaced");

QByteArray hashOf(const QByteArray& bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha1);
}

QString hashText(const QByteArray& hash)
{
    return QString::fromLatin1(hash.toHex());
}

// QSaveFile writes next to the target and renames on commit, so a failure at
// any point leaves the old file exactly as it was.
bool writeAtomic(const QString& path, const QByteArray& bytes, QString* error)
{
    const QString problem = KeptFile::save(path, bytes);
    if (problem.isEmpty())
        return true;
    if (error)
        *error = QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), problem);
    return false;
}

struct LoadedFile {
    bool exists = false;
    QByteArray bytes;
    OptionsDocument doc;

    /** SHA-1 of the bytes, empty when there is no file. Worked out when first asked: most files are only read. */
    const QByteArray& hash() const
    {
        if (!m_hashed) {
            m_hash = exists ? hashOf(bytes) : QByteArray();
            m_hashed = true;
        }
        return m_hash;
    }

   private:
    mutable QByteArray m_hash;
    mutable bool m_hashed = false;
};

/** One instance's files, each read at most once, and the first read error kept. */
class InstanceView {
   public:
    explicit InstanceView(const QString& gameDir) : m_dir(gameDir) {}

    QString pathOf(const QString& file) const { return QDir(m_dir).filePath(file); }
    bool failed() const { return !m_error.isEmpty(); }
    const QString& error() const { return m_error; }

    const LoadedFile& file(const QString& path)
    {
        auto it = m_files.find(path);
        if (it == m_files.end())
            it = m_files.emplace(path, read(path)).first;
        return it->second;
    }

    /** Names in one of the instance's folders, "resourcepacks" for instance. */
    const QSet<QString>& namesIn(const QString& folder)
    {
        auto it = m_folders.find(folder);
        if (it == m_folders.end()) {
            const QStringList names = QDir(pathOf(folder)).entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
            it = m_folders.emplace(folder, QSet<QString>(names.cbegin(), names.cend())).first;
        }
        return it->second;
    }

    /** Whether any key bind carries a modifier: only then do we know the loader reads them. */
    bool writesKeyModifiers()
    {
        if (m_modifiers < 0) {
            m_modifiers = 0;
            const OptionsDocument& doc = file(Files::Options).doc;
            for (const QString& key : doc.keys()) {
                if (!isKeyBind(key))
                    continue;
                const ValueShape shape = shapeOf(key, doc.value(key));
                if (shape == ValueShape::KeyNameWithModifier || shape == ValueShape::KeyCodeWithModifier) {
                    m_modifiers = 1;
                    break;
                }
            }
        }
        return m_modifiers == 1;
    }

   private:
    LoadedFile read(const QString& path)
    {
        LoadedFile loaded;
        const QString full = pathOf(path);
        QFile file(full);
        if (!file.open(QIODevice::ReadOnly)) {
            // not being there is normal (no such mod), being there and not opening is a lock or a permission
            if (file.exists())
                fail(full, file.errorString());
            return loaded;
        }
        loaded.bytes = file.readAll();
        if (file.error() != QFileDevice::NoError) {
            fail(full, file.errorString());
            loaded.bytes.clear();
            return loaded;
        }
        loaded.exists = true;
        const SyncFile* spec = findSyncFile(path);
        if (spec && !spec->wholeFile)
            loaded.doc = OptionsDocument::parse(loaded.bytes, spec->syntax);
        return loaded;
    }

    void fail(const QString& path, const QString& why)
    {
        // a file we cannot read is usually one the game still holds open
        if (m_error.isEmpty())
            m_error = QObject::tr("%1 could not be read: %2").arg(QDir::toNativeSeparators(path), why);
    }

    QString m_dir;
    QString m_error;
    std::map<QString, LoadedFile> m_files;
    std::map<QString, QSet<QString>> m_folders;
    int m_modifiers = -1;
};

QString baselineError()
{
    return QObject::tr("What it had after the last sync could not be read. Another program may have the file open.");
}

bool isStarted(const LoadedFile& options)
{
    return options.exists && !options.doc.isBlank();
}

/** Every synced value an instance has right now, which is what "applied" means for the next harvest. */
Snapshot snapshotOf(InstanceView& view)
{
    Snapshot out;
    for (const SyncFile& spec : syncFiles()) {
        const LoadedFile& file = view.file(spec.path);
        if (!file.exists)
            continue;
        if (spec.wholeFile) {
            out[spec.path].insert(WholeFileKey, hashText(file.hash()));
            continue;
        }
        if (!file.doc.isValid())
            continue;
        QHash<QString, QString>& keys = out[spec.path];
        for (const QString& key : file.doc.keys()) {
            if (categoryFor(spec.path, key) != Category::None)
                keys.insert(key, file.doc.value(key));
        }
    }
    return out;
}

enum class Role {
    Receives,  // plan and apply
    Gives,     // harvest
};

Outcome gate(const Config& config, const Participant& instance, Role role)
{
    if (config.optedOut.contains(instance.id))
        return Outcome::OptedOut;
    if (config.policy == ConflictPolicy::FixedSource) {
        const bool isSource = !config.fixedSourceId.isEmpty() && instance.id == config.fixedSourceId;
        if (role == Role::Receives && isSource)
            return Outcome::FixedSourceOnly;
        if (role == Role::Gives && !isSource)
            return Outcome::FixedSourceOnly;
    }
    return Outcome::Ok;
}

Skip makeSkip(const QString& file,
              const QString& key,
              Category category,
              SkipReason reason,
              const QString& storeValue,
              const QString& currentValue,
              const QString& detail)
{
    Skip skip;
    skip.file = file;
    skip.key = key;
    skip.category = category;
    skip.reason = reason;
    skip.storeValue = storeValue;
    skip.currentValue = currentValue;
    skip.detail = detail;
    return skip;
}

bool isShaderPackKey(const QString& file, const QString& key)
{
    return (file == Files::Iris || file == Files::OptiFineShaders) && key == QLatin1String("shaderPack");
}

// Whether this version of the game puts its default in the place of such a value.
bool resets(const Participant& instance, const QString& file, const QString& key, const QString& value)
{
    return file == Files::Options && !GameOptions::withinReach(key, value) && resetsOutOfRange(instance.minecraftVersion);
}

class Planner {
   public:
    Planner(const SyncStore& store,
            const Config& config,
            const Environment& env,
            const Participant& instance,
            InstanceView& view,
            Plan& plan)
        : m_store(store), m_config(config), m_env(env), m_instance(instance), m_view(view), m_plan(plan)
    {}

    void run()
    {
        const Categories categories = m_config.categoriesFor(m_instance.id) & ~m_config.heldBack;
        if (categories.toInt() == 0)
            return;
        for (const SyncFile& spec : syncFiles()) {
            if (spec.wholeFile)
                planWholeFile(spec, categories);
            else
                planKeyed(spec, categories);
        }
        for (const Change& change : std::as_const(m_plan.changes))
            m_plan.fileHashes.insert(change.file, m_view.file(change.file).hash());
    }

   private:
    // Under a fixed source only that instance's values count, whatever other
    // instances left in the store while the policy was something else.
    bool allowedSource(const StoredValue& shared) const
    {
        if (m_config.policy != ConflictPolicy::FixedSource)
            return true;
        return !m_config.fixedSourceId.isEmpty() && shared.sourceId == m_config.fixedSourceId;
    }

    void skipFile(const QString& path, const QHash<QString, Category>& wanted, SkipReason reason, const QString& detail)
    {
        Categories seen;
        for (const Category category : wanted)
            seen |= category;
        for (const Category category : categoryOrder()) {
            if (seen.testFlag(category))
                m_plan.skipped.append(makeSkip(path, QString(), category, reason, QString(), QString(), detail));
        }
    }

    // The category a shared value would be applied under, or None when it must not be touched here.
    Category categoryOf(const QString& file, const QString& key, const StoredValue& shared, Categories categories) const
    {
        const Category category = categoryFor(file, key);
        if (category == Category::None || !categories.testFlag(category) || !allowedSource(shared))
            return Category::None;
        return category;
    }

    void planKeyed(const SyncFile& spec, Categories categories)
    {
        const QHash<QString, StoredValue>& stored = m_store.valuesFor(spec.path);
        // nothing shared for this file, or nothing in it that is switched on: do not even open it
        if (stored.isEmpty() || (categories & categoriesOfFile(spec.path)).toInt() == 0)
            return;

        const LoadedFile& file = m_view.file(spec.path);
        if (!file.exists || !file.doc.isValid()) {
            QHash<QString, Category> wanted;
            for (auto it = stored.constBegin(); it != stored.constEnd(); ++it) {
                const Category category = categoryOf(spec.path, it.key(), it.value(), categories);
                if (category != Category::None)
                    wanted.insert(it.key(), category);
            }
            if (wanted.isEmpty())
                return;
            if (!file.exists) {
                skipFile(spec.path, wanted, SkipReason::FileNotInTarget,
                         QObject::tr("This instance has no %1, so there is nothing to change there.").arg(spec.path));
            } else {
                skipFile(spec.path, wanted, SkipReason::FileUnparseable,
                         QObject::tr("%1 could not be read as a settings file, so it was left alone.").arg(spec.path));
            }
            return;
        }

        // the target's own order, so the plan reads like its file
        for (const QString& key : file.doc.keys()) {
            const auto shared = stored.constFind(key);
            // most values already match, and then there is nothing to decide, whatever the category
            if (shared == stored.constEnd() || file.doc.hasValue(key, shared->value))
                continue;
            const Category category = categoryOf(spec.path, key, *shared, categories);
            if (category != Category::None)
                consider(spec.path, key, category, *shared, file.doc.value(key));
        }

        QStringList missing;
        for (auto it = stored.constBegin(); it != stored.constEnd(); ++it) {
            if (!file.doc.contains(it.key()) && categoryOf(spec.path, it.key(), it.value(), categories) != Category::None)
                missing.append(it.key());
        }
        missing.sort();
        for (const QString& key : missing) {
            m_plan.skipped.append(makeSkip(spec.path, key, categoryFor(spec.path, key), SkipReason::KeyNotInTarget, stored.value(key).value,
                                           QString(), QObject::tr("This instance does not have this setting, and none is added.")));
        }
    }

    void consider(const QString& file, const QString& key, Category category, const StoredValue& shared, const QString& current)
    {
        if (shared.value == current)
            return;

        const ValueShape sharedShape = shapeOf(key, shared.value);
        const ValueShape currentShape = shapeOf(key, current);
        // only look through the whole file for modifier support when it decides the answer
        const bool needsProof = sharedShape == ValueShape::KeyNameWithModifier || sharedShape == ValueShape::KeyCodeWithModifier;
        const bool threeWords = isSwitchWithThirdWord(key, shared.value, current) &&
                                (shared.value != QLatin1String("fast") || readsFastClouds(m_instance.minecraftVersion));
        if (!threeWords && !shapesCompatible(sharedShape, currentShape, needsProof && m_view.writesKeyModifiers())) {
            m_plan.skipped.append(makeSkip(file, key, category, SkipReason::ShapeMismatch, shared.value, current,
                                           QObject::tr("This instance writes it as %1, the shared value is %2.")
                                               .arg(shapeText(currentShape), shapeText(sharedShape))));
            return;
        }

        // An instance that holds such a value itself has a mod that lets it.
        if (resets(m_instance, file, key, shared.value) && !resets(m_instance, file, key, current)) {
            m_plan.skipped.append(makeSkip(file, key, category, SkipReason::OutOfRange, shared.value, current, QString()));
            return;
        }

        QString wanted = shared.value;
        if (file == Files::Options && key == QLatin1String("resourcePacks")) {
            if (!mergePacks(file, key, category, shared, current, wanted))
                return;
        } else if (isShaderPackKey(file, key)) {
            const QString name = unescapeProperty(shared.value).trimmed();
            // "(internal)" and "OFF" are OptiFine's words for no pack at all
            const bool none = name.isEmpty() || name == QLatin1String("(internal)") || name == QLatin1String("OFF");
            if (!none && !m_view.namesIn(QStringLiteral("shaderpacks")).contains(name)) {
                m_plan.skipped.append(makeSkip(file, key, category, SkipReason::ShaderPackNotInstalled, shared.value, current,
                                               QObject::tr("The shader pack %1 is not in this instance's shaderpacks folder.").arg(name)));
                return;
            }
        }

        if (wanted == current)
            return;
        Change change;
        change.file = file;
        change.key = key;
        change.category = category;
        change.from = current;
        change.to = wanted;
        m_plan.changes.append(change);
    }

    bool mergePacks(const QString& file,
                    const QString& key,
                    Category category,
                    const StoredValue& shared,
                    const QString& current,
                    QString& wanted)
    {
        // up to 1.12 the list holds bare file names, later ones "file/name": not the same thing
        if (!shared.sourceVersion.isEmpty() && isLegacyVersion(shared.sourceVersion) != isLegacyVersion(m_instance.minecraftVersion)) {
            m_plan.skipped.append(
                makeSkip(file, key, category, SkipReason::ShapeMismatch, shared.value, current,
                         QObject::tr("Resource pack lists from Minecraft 1.12 and older are written differently from newer ones.")));
            return false;
        }
        const PackList::Merged merged = PackList::merge(shared.value, current, m_view.namesIn(QStringLiteral("resourcepacks")));
        if (!merged.ok) {
            m_plan.skipped.append(makeSkip(file, key, category, SkipReason::ShapeMismatch, shared.value, current,
                                           QObject::tr("One of the two resource pack lists could not be read.")));
            return false;
        }
        QSet<QString> reported;
        for (const QString& pack : merged.dropped) {
            if (reported.contains(pack))
                continue;
            reported.insert(pack);
            m_plan.skipped.append(makeSkip(file, key, category, SkipReason::PackNotInstalled, pack, QString(),
                                           QObject::tr("The pack %1 is not in this instance's resourcepacks folder.").arg(pack)));
        }
        wanted = merged.value;
        return true;
    }

    void planWholeFile(const SyncFile& spec, Categories categories)
    {
        if (!categories.testFlag(Category::ServerList))
            return;
        const StoredValue* shared = m_store.find(spec.path, WholeFileKey);
        if (!shared || !allowedSource(*shared))
            return;
        const QString blob = m_store.blobPath(spec.path);
        if (!QFile::exists(blob))
            return;
        // The instance that gave us the list has nothing to learn from it, unless an update has replaced its
        // list since, or it is a new one that only has the name of the one that did.
        if (shared->sourceId == m_instance.id) {
            bool unreadable = false;
            const Snapshot baseline = m_store.loadSnapshot(m_instance.id, &unreadable);
            if (unreadable || (baseline.contains(spec.path) && !baseline.contains(ReplacedMark)))
                return;
        }

        if (!m_env.merger) {
            m_plan.skipped.append(
                makeSkip(spec.path, QString(), Category::ServerList, SkipReason::NoMergeHook, shared->value, QString(),
                         QObject::tr("The launcher gave no way to merge server lists, so this instance's list was left alone.")));
            return;
        }
        const LoadedFile& target = m_view.file(spec.path);
        const int missing = m_env.merger->missingCount(blob, m_view.pathOf(spec.path));
        if (missing < 0) {
            m_plan.skipped.append(makeSkip(spec.path, QString(), Category::ServerList, SkipReason::FileUnparseable, shared->value,
                                           QString(),
                                           missing == -1 ? QObject::tr("The saved server list could not be read.")
                                                         : QObject::tr("This instance's server list could not be read, so it was left alone.")));
            return;
        }
        if (missing == 0)
            return;
        Change change;
        change.file = spec.path;
        change.category = Category::ServerList;
        change.from = hashText(target.hash());
        change.to = shared->value;
        change.additions = missing;
        m_plan.changes.append(change);
    }

    const SyncStore& m_store;
    const Config& m_config;
    const Environment& m_env;
    const Participant& m_instance;
    InstanceView& m_view;
    Plan& m_plan;
};

// Backup folders are named after the time and the instance, so a person
// looking at them can tell which is which.
QString backupFolderName(const QDateTime& when, const QString& instanceId, const QDir& root)
{
    QString safe = instanceId;
    for (QChar& c : safe) {
        if (!(c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_') || c == QLatin1Char('.') || c == QLatin1Char(' ')))
            c = QLatin1Char('_');
    }
    safe = safe.left(60);
    while (safe.endsWith(QLatin1Char('.')) || safe.endsWith(QLatin1Char(' ')))
        safe.chop(1);

    const QString base = when.toLocalTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss-zzz")) + QLatin1Char('_') + safe;
    QString name = base;
    for (int n = 2; root.exists(name); ++n)
        name = base + QLatin1Char('-') + QString::number(n);
    return name;
}

void patchSnapshot(Snapshot& snapshot, const Change& change, const QString& value)
{
    snapshot[change.file].insert(change.key.isEmpty() ? WholeFileKey : change.key, value);
}

}  // namespace

SyncEngine::SyncEngine(SyncStore& store, const Config& config, const Environment& environment)
    : m_store(store), m_config(config), m_env(environment)
{}

// Under a fixed source that one instance takes nothing, except its own values after an update has replaced its files.
Outcome SyncEngine::receives(const Participant& instance) const
{
    const Outcome blocked = gate(m_config, instance, Role::Receives);
    if (blocked == Outcome::FixedSourceOnly && m_store.loadSnapshot(instance.id).contains(ReplacedMark))
        return Outcome::Ok;
    return blocked;
}

Plan SyncEngine::plan(const Participant& instance) const
{
    Plan plan;
    plan.instance = instance;

    if (const Outcome blocked = receives(instance); blocked != Outcome::Ok) {
        plan.outcome = blocked;
        return plan;
    }
    if (!m_store.ready(&plan.error)) {
        plan.outcome = Outcome::Failed;
        return plan;
    }
    if (instance.gameDir.isEmpty()) {
        plan.outcome = Outcome::Failed;
        plan.error = QObject::tr("This instance has no game folder.");
        return plan;
    }

    InstanceView view(instance.gameDir);
    const bool started = isStarted(view.file(Files::Options));
    if (!view.failed() && !started) {
        // the game has never run here: it will write its own file, and we have nothing to edit yet
        plan.outcome = Outcome::NotStartedYet;
        return plan;
    }
    if (!view.failed())
        Planner(m_store, m_config, m_env, instance, view, plan).run();
    if (view.failed()) {
        plan = Plan();
        plan.instance = instance;
        plan.outcome = Outcome::Failed;
        plan.error = view.error();
    }
    return plan;
}

HarvestResult SyncEngine::harvest(const Participant& instance, const QDateTime& playedAt)
{
    HarvestResult result;
    const auto fail = [&result](const QString& error) {
        result.outcome = Outcome::Failed;
        result.error = error;
        result.stored.clear();
        result.notStored.clear();
        return result;
    };

    if (const Outcome blocked = gate(m_config, instance, Role::Gives); blocked != Outcome::Ok) {
        // What a player does while an instance sits out is not a change when it rejoins, so it starts over then.
        m_store.removeSnapshot(instance.id);
        result.outcome = blocked;
        return result;
    }
    if (instance.gameDir.isEmpty())
        return fail(QObject::tr("This instance has no game folder."));
    if (QString error; !m_store.ready(&error))
        return fail(error);

    // read everything first: a file we cannot read must not leave a half done harvest
    InstanceView view(instance.gameDir);
    for (const SyncFile& spec : syncFiles())
        view.file(spec.path);
    if (view.failed())
        return fail(view.error());
    if (!isStarted(view.file(Files::Options))) {
        // A baseline from before is of an instance that had this name, or of settings that are gone.
        // Against it, everything the game writes on its first start would count as the player's choice.
        m_store.removeSnapshot(instance.id);
        result.outcome = Outcome::NotStartedYet;
        return result;
    }

    const QDateTime now = m_env.now().toUTC();
    // a stamp from the future would make every later session look older than this one
    const QDateTime played = playedAt.isValid() ? std::min(playedAt.toUTC(), now) : now;
    const Categories categories = m_config.categoriesFor(instance.id);
    const bool isSource = m_config.policy == ConflictPolicy::FixedSource;  // the gate let only the source through
    bool unreadable = false;
    const Snapshot before = m_store.loadSnapshot(instance.id, &unreadable);
    if (unreadable)
        return fail(baselineError());
    Snapshot after = snapshotOf(view);
    // stays until the shared values are back in
    const bool replaced = before.contains(ReplacedMark);
    if (replaced)
        after.insert(ReplacedMark, before.value(ReplacedMark));

    if (before.isEmpty() && !isSource) {
        // First time we see this instance. What it has now is where we start from, none of it is a change.
        for (const SyncFile& spec : syncFiles()) {
            if (view.file(spec.path).exists) {
                result.notStored.append(
                    makeSkip(spec.path, QString(), Category::None, SkipReason::NoBaseline, QString(), QString(),
                             QObject::tr("First time this instance is seen: its current values are the starting point.")));
                if (spec.wholeFile && m_env.merger && !m_env.merger->readable(view.pathOf(spec.path)))
                    after.remove(spec.path);
            }
        }
        QString error;
        if (!m_store.saveSnapshot(instance.id, after, &error))
            return fail(error);
        return result;
    }

    const auto baselineOf = [&before](const QString& file, const QString& key, QString* value) {
        const auto files = before.constFind(file);
        if (files == before.constEnd())
            return false;
        const auto hit = files->constFind(key);
        if (hit == files->constEnd())
            return false;
        *value = *hit;
        return true;
    };

    const SyncStore::Values valuesBefore = m_store.values();
    // Values that stayed in memory only would be taken for shared, and the player's change lost with the next start.
    const auto failSaving = [&](const QString& error) {
        m_store.setValues(valuesBefore);
        return fail(error);
    };
    bool touched = false;
    QString blobError;
    // `blob` is the file itself for a whole-file item, which the store keeps a copy of
    const auto consider = [&](const QString& file, const QString& key, Category category, const QString& current, const QByteArray* blob) {
        const StoredValue* shared = m_store.find(file, key);
        bool changed = false;
        if (isSource && shared && shared->value == current && shared->sourceId != instance.id) {
            // The same value from somebody else. Only the chosen instance's own are copied, so it becomes that,
            // and is as old as it was.
            StoredValue taken = *shared;
            taken.sourceId = instance.id;
            taken.sourceName = instance.name;
            taken.sourceVersion = instance.minecraftVersion;
            m_store.put(file, key, taken);
            touched = true;
            return true;
        }
        if (isSource && !replaced) {
            // the chosen instance is the truth, whatever the store says
            changed = !shared || shared->value != current;
        } else {
            QString baseline;
            changed = baselineOf(file, key, &baseline) && baseline != current;
            // The game did not take the value it was given and wrote its default. Nobody has chosen that.
            if (changed && resets(instance, file, key, baseline) && !resets(instance, file, key, current)) {
                result.notStored.append(
                    makeSkip(file, key, category, SkipReason::OutOfRange, shared ? shared->value : QString(), current, QString()));
                return true;
            }
        }
        if (!changed || (shared && shared->value == current))
            return true;

        // someone else set the shared value after this session: theirs is the newer word
        if (!isSource && shared && shared->sourceId != instance.id && shared->updatedAt > played) {
            result.notStored.append(makeSkip(file, key, category, SkipReason::StoreNewer, shared->value, current,
                                             QObject::tr("The shared value was set by %1 after this instance was played.")
                                                 .arg(shared->sourceName.isEmpty() ? shared->sourceId : shared->sourceName)));
            return true;
        }

        if (blob && !writeAtomic(m_store.blobPath(file), *blob, &blobError))
            return false;
        StoredValue value;
        value.value = current;
        value.sourceId = instance.id;
        value.sourceName = instance.name;
        value.sourceVersion = instance.minecraftVersion;
        value.updatedAt = played;
        Change change;
        change.file = file;
        change.key = key == WholeFileKey ? QString() : key;
        change.category = category;
        change.from = shared ? shared->value : QString();
        change.to = current;
        m_store.put(file, key, value);
        result.stored.append(change);
        touched = true;
        return true;
    };

    for (const SyncFile& spec : syncFiles()) {
        const LoadedFile& file = view.file(spec.path);
        if (!file.exists)
            continue;
        if (spec.wholeFile) {
            const QString hash = hashText(file.hash());
            QString baseline;
            const bool same = baselineOf(spec.path, WholeFileKey, &baseline) && baseline == hash;
            if (!same && m_env.merger && !m_env.merger->readable(view.pathOf(spec.path))) {
                // half a list is not a change; the next good one is compared with the last good one
                after.remove(spec.path);
                if (before.contains(spec.path))
                    after.insert(spec.path, before.value(spec.path));
                continue;
            }
            if (!categories.testFlag(Category::ServerList))
                continue;
            const std::optional<QByteArray> share = m_env.merger ? m_env.merger->toShare(file.bytes) : file.bytes;
            if (share && !consider(spec.path, WholeFileKey, Category::ServerList, hash, &*share))
                return failSaving(blobError);
            continue;
        }
        if (!file.doc.isValid())
            continue;
        for (const QString& key : file.doc.keys()) {
            const Category category = categoryFor(spec.path, key);
            if (category != Category::None && categories.testFlag(category))
                consider(spec.path, key, category, file.doc.value(key), nullptr);
        }
    }

    QString error;
    if (touched && !m_store.save(&error))
        return failSaving(error);
    // saved after the store: if this fails the next harvest simply sees the same changes again
    if (after != before && !m_store.saveSnapshot(instance.id, after, &error))
        return fail(error);
    return result;
}

bool SyncEngine::dropShared(Categories kinds, QString* error)
{
    if (!m_store.ready(error))
        return false;
    const SyncStore::Values before = m_store.values();
    SyncStore::Values left;
    bool dropped = false;
    for (auto file = before.constBegin(); file != before.constEnd(); ++file) {
        for (auto value = file->constBegin(); value != file->constEnd(); ++value) {
            const Category category = categoryFor(file.key(), value.key());
            if (category != Category::None && kinds.testFlag(category))
                dropped = true;
            else
                left[file.key()].insert(value.key(), value.value());
        }
    }
    if (!dropped)
        return true;
    m_store.setValues(left);
    if (m_store.save(error))
        return true;
    m_store.setValues(before);
    return false;
}

HarvestResult SyncEngine::share(const Participant& instance, Categories kinds, const QDateTime& playedAt)
{
    HarvestResult result;
    const auto fail = [&result](const QString& error) {
        result.outcome = Outcome::Failed;
        result.error = error;
        result.stored.clear();
        return result;
    };
    if (instance.gameDir.isEmpty())
        return fail(QObject::tr("This instance has no game folder."));
    if (QString error; !m_store.ready(&error))
        return fail(error);

    InstanceView view(instance.gameDir);
    view.file(Files::Options);
    for (const SyncFile& spec : syncFiles()) {
        if ((kinds & categoriesOfFile(spec.path)).toInt() != 0)
            view.file(spec.path);
    }
    if (view.failed())
        return fail(view.error());
    if (!isStarted(view.file(Files::Options))) {
        result.outcome = Outcome::NotStartedYet;
        return result;
    }

    const QDateTime now = m_env.now().toUTC();
    const SyncStore::Values valuesBefore = m_store.values();
    const auto give = [&](const QString& file, const QString& key, Category category, const QString& current) {
        StoredValue value;
        value.value = current;
        value.sourceId = instance.id;
        value.sourceName = instance.name;
        value.sourceVersion = instance.minecraftVersion;
        value.updatedAt = playedAt.isValid() ? std::min(playedAt.toUTC(), now) : now;
        m_store.put(file, key, value);
        Change change;
        change.file = file;
        change.key = key == WholeFileKey ? QString() : key;
        change.category = category;
        change.to = current;
        result.stored.append(change);
    };
    for (const SyncFile& spec : syncFiles()) {
        if ((kinds & categoriesOfFile(spec.path)).toInt() == 0)
            continue;
        const LoadedFile& file = view.file(spec.path);
        if (!file.exists)
            continue;
        if (spec.wholeFile) {
            if (m_store.find(spec.path, WholeFileKey) || (m_env.merger && !m_env.merger->readable(view.pathOf(spec.path))))
                continue;
            const std::optional<QByteArray> bytes = m_env.merger ? m_env.merger->toShare(file.bytes) : file.bytes;
            if (!bytes)
                continue;
            if (QString error; !writeAtomic(m_store.blobPath(spec.path), *bytes, &error)) {
                m_store.setValues(valuesBefore);
                return fail(error);
            }
            give(spec.path, WholeFileKey, Category::ServerList, hashText(file.hash()));
            continue;
        }
        if (!file.doc.isValid())
            continue;
        for (const QString& key : file.doc.keys()) {
            const Category category = categoryFor(spec.path, key);
            if (category != Category::None && kinds.testFlag(category) && !m_store.find(spec.path, key))
                give(spec.path, key, category, file.doc.value(key));
        }
    }
    if (QString error; !result.stored.isEmpty() && !m_store.save(&error)) {
        m_store.setValues(valuesBefore);
        return fail(error);
    }
    return result;
}

ApplyResult SyncEngine::apply(const Plan& plan)
{
    ApplyResult result;
    result.skipped = plan.skipped;
    const auto fail = [&result](Outcome outcome, const QString& error) {
        result.outcome = outcome;
        result.error = error;
        result.historyId.clear();
        result.backupDir.clear();
        result.applied.clear();
        return result;
    };

    if (plan.outcome != Outcome::Ok)
        return fail(plan.outcome, plan.error);
    const Participant& instance = plan.instance;
    if (const Outcome blocked = receives(instance); blocked != Outcome::Ok)
        return fail(blocked, QString());
    if (instance.gameDir.isEmpty())
        return fail(Outcome::Failed, QObject::tr("This instance has no game folder."));
    if (QString error; !m_store.ready(&error))
        return fail(Outcome::Failed, error);
    bool unreadable = false;
    Snapshot snapshot = m_store.loadSnapshot(instance.id, &unreadable);
    if (unreadable)
        return fail(Outcome::Failed, baselineError());

    InstanceView view(instance.gameDir);
    // Kinds that are held back were left out of the plan, so their values are still to be put back after an update.
    const bool allPutBack = (m_config.categoriesFor(instance.id) & m_config.heldBack).toInt() == 0;

    if (plan.changes.isEmpty()) {
        // Nothing to write, but a first contact still has to leave a baseline, or
        // whatever the player changes in this session would not count as a change.
        QString error;
        if (snapshot.isEmpty() && isStarted(view.file(Files::Options))) {
            const Snapshot baseline = snapshotOf(view);
            if (!view.failed() && !m_store.saveSnapshot(instance.id, baseline, &error))
                return fail(Outcome::Failed, error);
        } else if (allPutBack && snapshot.remove(ReplacedMark) && !m_store.saveSnapshot(instance.id, snapshot, &error)) {
            return fail(Outcome::Failed, error);
        }
        return result;
    }

    const QString backupRoot = m_env.backupRootOf(instance);
    if (backupRoot.isEmpty())
        return fail(Outcome::Failed, QObject::tr("No backup folder was given, so nothing was changed."));

    QStringList files;
    for (const Change& change : plan.changes) {
        if (!files.contains(change.file))
            files.append(change.file);
    }

    // 1. nothing may have moved since the plan was made, and every edit is worked out in memory first
    std::map<QString, QByteArray> newBytes;
    for (const QString& path : std::as_const(files)) {
        const SyncFile* spec = findSyncFile(path);
        const LoadedFile& file = view.file(path);
        if (view.failed())
            return fail(Outcome::Failed, view.error());
        if (!spec)
            return fail(Outcome::Failed, QObject::tr("%1 is not a file this feature manages.").arg(path));
        if (file.hash() != plan.fileHashes.value(path)) {
            return fail(Outcome::Conflict, QObject::tr("%1 changed after the plan was made. Nothing was written; plan again.").arg(path));
        }
        if (spec->wholeFile) {
            if (!m_env.merger)
                return fail(Outcome::Failed, QObject::tr("The launcher gave no way to merge server lists."));
            continue;
        }
        OptionsDocument doc = file.doc;
        for (const Change& change : plan.changes) {
            if (change.file != path)
                continue;
            if (!doc.contains(change.key) || doc.value(change.key) != change.from) {
                return fail(
                    Outcome::Conflict,
                    QObject::tr("%1 no longer has the value this change started from. Nothing was written; plan again.").arg(change.key));
            }
            if (!doc.setValue(change.key, change.to))
                return fail(Outcome::Failed, QObject::tr("%1 could not be given the new value.").arg(change.key));
        }
        newBytes.emplace(path, doc.toBytes());
    }

    // 2. back up every file we are about to touch, before touching any
    const QDateTime now = m_env.now().toUTC();
    const QDir root(backupRoot);
    const QString folder = backupFolderName(now, instance.id, root);
    const QString backupDir = root.filePath(folder);
    QList<BackedUpFile> backedUp;
    // made even when every file here is new, so the history never points at a folder that is not there
    if (!QDir().mkpath(backupDir))
        return fail(Outcome::Failed, QObject::tr("Could not back up %1, so nothing was changed. %2")
                                         .arg(files.join(QStringLiteral(", ")), QDir::toNativeSeparators(backupDir)));
    for (const QString& path : std::as_const(files)) {
        const LoadedFile& file = view.file(path);
        BackedUpFile entry;
        entry.file = path;
        entry.existedBefore = file.exists;
        if (file.exists) {
            QString error;
            if (!writeAtomic(QDir(backupDir).filePath(path), file.bytes, &error)) {
                QDir(backupDir).removeRecursively();
                return fail(Outcome::Failed, QObject::tr("Could not back up %1, so nothing was changed. %2").arg(path, error));
            }
        }
        backedUp.append(entry);
    }

    // 3. write; any failure puts back what was already written
    QStringList written;
    const auto rollback = [&]() {
        bool complete = true;
        for (auto it = written.crbegin(); it != written.crend(); ++it) {
            const LoadedFile& original = view.file(*it);
            const QString path = view.pathOf(*it);
            QString ignored;
            const bool ok = original.exists ? writeAtomic(path, original.bytes, &ignored) : (!QFile::exists(path) || QFile::remove(path));
            if (!ok)
                complete = false;
        }
        return complete;
    };
    const auto writeFailed = [&](const QString& error) {
        const bool restored = rollback();
        QString text = QObject::tr("Writing failed, %1").arg(error);
        if (restored) {
            // nothing changed, so the backup is only clutter
            QDir(backupDir).removeRecursively();
            text += QObject::tr(" The files were left as they were.");
        } else {
            text += QObject::tr(" Some files could not be put back. The originals are in %1.").arg(QDir::toNativeSeparators(backupDir));
        }
        return fail(Outcome::Failed, text);
    };

    for (const QString& path : std::as_const(files)) {
        const SyncFile* spec = findSyncFile(path);
        QString error;
        written.append(path);
        if (spec->wholeFile) {
            if (!m_env.merger->merge(m_store.blobPath(path), view.pathOf(path), &error))
                return writeFailed(error.isEmpty() ? QObject::tr("the server list could not be merged.") : error);
        } else if (!writeAtomic(view.pathOf(path), newBytes.at(path), &error)) {
            return writeFailed(error);
        }
    }

    // 4. remember it: history first, then the baseline the next harvest compares against
    InstanceView after(instance.gameDir);
    for (BackedUpFile& entry : backedUp)
        entry.hashAfter = after.file(entry.file).hash();
    if (after.failed()) {
        rollback();
        return fail(Outcome::Failed, after.error());
    }

    HistoryEntry entry;
    entry.id = folder;
    entry.when = now;
    entry.instance = instance;
    entry.backupDir = backupDir;
    entry.changes = plan.changes;
    entry.files = backedUp;

    const QList<HistoryEntry> historyBefore = m_store.history();
    m_store.history().append(entry);
    const QList<HistoryEntry> dropped = trimHistory();
    QString error;
    if (!m_store.save(&error)) {
        m_store.history() = historyBefore;
        return writeFailed(error);
    }

    if (allPutBack)
        snapshot.remove(ReplacedMark);
    if (snapshot.isEmpty()) {
        snapshot = snapshotOf(after);
    } else {
        for (const Change& change : std::as_const(plan.changes)) {
            const QString value = change.key.isEmpty() ? hashText(after.file(change.file).hash()) : change.to;
            patchSnapshot(snapshot, change, value);
        }
    }
    if (!m_store.saveSnapshot(instance.id, snapshot, &error)) {
        m_store.history() = historyBefore;
        QString ignored;
        m_store.save(&ignored);
        return writeFailed(error);
    }

    deleteBackups(dropped);
    result.historyId = entry.id;
    result.backupDir = backupDir;
    result.applied = plan.changes;
    return result;
}

UndoResult SyncEngine::undo(const QString& historyId, bool force)
{
    UndoResult result;
    const auto fail = [&result](Outcome outcome, const QString& error) {
        result.outcome = outcome;
        result.error = error;
        result.restoredFiles.clear();
        result.undone.clear();
        result.kept.clear();
        return result;
    };
    if (QString error; !m_store.ready(&error))
        return fail(Outcome::Failed, error);

    QList<HistoryEntry>& history = m_store.history();
    qsizetype index = -1;
    for (qsizetype i = 0; i < history.size(); ++i) {
        if (history.at(i).id == historyId)
            index = i;
    }
    if (index < 0)
        return fail(Outcome::Failed, QObject::tr("There is no sync in the history with that id."));
    const HistoryEntry entry = history.at(index);
    if (entry.undone)
        return fail(Outcome::Failed, QObject::tr("That sync was already undone."));
    if (entry.instance.gameDir.isEmpty())
        return fail(Outcome::Failed, QObject::tr("This instance has no game folder."));

    // the backups have to be there before we touch anything
    std::map<QString, QByteArray> originals;
    for (const BackedUpFile& file : entry.files) {
        if (!file.existedBefore)
            continue;
        QFile backup(QDir(entry.backupDir).filePath(file.file));
        if (!backup.open(QIODevice::ReadOnly)) {
            return fail(Outcome::Failed,
                        QObject::tr("The backup of %1 is gone: %2").arg(QDir::toNativeSeparators(backup.fileName()), backup.errorString()));
        }
        const QByteArray bytes = backup.readAll();
        if (backup.error() != QFileDevice::NoError || bytes.size() < backup.size()) {
            return fail(Outcome::Failed, QObject::tr("%1 could not be read: %2")
                                             .arg(QDir::toNativeSeparators(backup.fileName()), backup.errorString()));
        }
        originals.emplace(file.file, bytes);
    }

    bool unreadable = false;
    const Snapshot snapshotBefore = m_store.loadSnapshot(entry.instance.id, &unreadable);
    if (unreadable)
        return fail(Outcome::Failed, baselineError());

    // What each file will hold. The game saves options.txt all the time, so a file that is not as we left it is the usual
    // case: then the values we wrote go back one by one, and what the player has changed since stays.
    InstanceView view(entry.instance.gameDir);
    std::map<QString, QByteArray> newBytes;
    QStringList touched;
    for (const BackedUpFile& file : entry.files) {
        const LoadedFile& current = view.file(file.file);
        if (view.failed())
            return fail(Outcome::Failed, view.error());
        if (force || current.hash() == file.hashAfter) {
            if (file.existedBefore)
                newBytes.emplace(file.file, originals.at(file.file));
            for (const Change& change : entry.changes) {
                if (change.file == file.file)
                    result.undone.append(change);
            }
            continue;
        }
        const SyncFile* spec = findSyncFile(file.file);
        const bool keyed = spec && !spec->wholeFile && current.exists && current.doc.isValid();
        if (!keyed)
            touched.append(file.file);
        OptionsDocument doc = current.doc;
        bool edited = false;
        for (const Change& change : entry.changes) {
            if (change.file != file.file)
                continue;
            if (keyed && doc.hasValue(change.key, change.to) && doc.setValue(change.key, change.from)) {
                result.undone.append(change);
                edited = true;
            } else {
                result.kept.append(change);
            }
        }
        if (edited)
            newBytes.emplace(file.file, doc.toBytes());
    }
    if (result.undone.isEmpty() && !touched.isEmpty()) {
        return fail(Outcome::Conflict,
                    QObject::tr("%1 changed after this sync, most likely because the game saved it. Undoing would lose those changes.")
                        .arg(touched.join(QStringLiteral(", "))));
    }

    QStringList restored;
    const auto putBack = [&]() {
        for (auto it = restored.crbegin(); it != restored.crend(); ++it) {
            const LoadedFile& current = view.file(*it);
            QString ignored;
            if (current.exists)
                writeAtomic(view.pathOf(*it), current.bytes, &ignored);
            else
                QFile::remove(view.pathOf(*it));
        }
    };
    for (const BackedUpFile& file : entry.files) {
        const auto bytes = newBytes.find(file.file);
        const bool goes = !file.existedBefore && (force || view.file(file.file).hash() == file.hashAfter);
        if (bytes == newBytes.end() && !goes)
            continue;
        const QString path = view.pathOf(file.file);
        QString error;
        restored.append(file.file);
        if (bytes != newBytes.end()) {
            if (!writeAtomic(path, bytes->second, &error)) {
                putBack();
                return fail(Outcome::Failed, error);
            }
        } else if (QFile::exists(path) && !QFile::remove(path)) {
            putBack();
            return fail(Outcome::Failed, QObject::tr("%1 could not be removed.").arg(QDir::toNativeSeparators(path)));
        }
    }

    // What the undo wrote must not look like the player's own edit at the next harvest.
    // Without that, or without a word of it in the history, nothing is undone: the files go back too.
    QString error;
    Snapshot snapshot = snapshotBefore;
    if (!snapshot.isEmpty() && !result.undone.isEmpty()) {
        // `from` is the value, or for a whole file its hash, that the restored bytes have again
        for (const Change& change : std::as_const(result.undone))
            patchSnapshot(snapshot, change, change.from);
        if (!m_store.saveSnapshot(entry.instance.id, snapshot, &error)) {
            putBack();
            return fail(Outcome::Failed, error);
        }
    }

    history[index].undone = true;
    if (!m_store.save(&error)) {
        history[index].undone = false;
        if (!snapshot.isEmpty() && !result.undone.isEmpty()) {
            QString ignored;
            m_store.saveSnapshot(entry.instance.id, snapshotBefore, &ignored);
        }
        putBack();
        return fail(Outcome::Failed, QObject::tr("The history could not be saved, so nothing was undone: %1").arg(error));
    }
    result.restoredFiles = restored;
    return result;
}

bool SyncEngine::filesReplaced(const Participant& instance, bool playersKept, QString* error)
{
    bool unreadable = false;
    const Snapshot before = m_store.loadSnapshot(instance.id, &unreadable);
    if (unreadable) {
        if (error)
            *error = baselineError();
        return false;
    }
    if (!playersKept && before.contains(ReplacedMark))
        return true;
    InstanceView view(instance.gameDir);
    for (const SyncFile& spec : syncFiles())
        view.file(spec.path);
    if (view.failed()) {
        if (error)
            *error = view.error();
        return false;
    }
    // Nothing to start from: without a baseline the next look is a first one.
    if (instance.gameDir.isEmpty() || !isStarted(view.file(Files::Options)))
        return m_store.removeSnapshot(instance.id);
    Snapshot snapshot = snapshotOf(view);
    if (playersKept) {
        for (const QString& path : { Files::Options, Files::OptiFine, Files::OptiFineShaders, Files::Servers }) {
            const auto now = snapshot.find(path);
            const QHash<QString, QString> was = before.value(path);
            for (auto it = was.constBegin(); now != snapshot.end() && it != was.constEnd(); ++it) {
                if (now->contains(it.key()))
                    now->insert(it.key(), it.value());
            }
        }
    }
    snapshot[ReplacedMark].insert(ReplacedMark, QStringLiteral("1"));
    return m_store.saveSnapshot(instance.id, snapshot, error);
}

void SyncEngine::pruneHistory()
{
    const QList<HistoryEntry> before = m_store.history();
    const QList<HistoryEntry> dropped = trimHistory();
    if (dropped.isEmpty())
        return;
    if (!m_store.save()) {
        m_store.history() = before;
        return;
    }
    deleteBackups(dropped);
}

QList<HistoryEntry> SyncEngine::trimHistory()
{
    QList<HistoryEntry>& history = m_store.history();
    std::stable_sort(history.begin(), history.end(), [](const HistoryEntry& a, const HistoryEntry& b) { return a.when < b.when; });
    const qsizetype keep = std::max(1, m_config.historyLimit);
    QList<HistoryEntry> dropped;
    while (history.size() > keep)
        dropped.append(history.takeFirst());
    return dropped;
}

bool SyncEngine::insideBackupRoot(const HistoryEntry& entry) const
{
    const QString rootDir = m_env.backupRootOf(entry.instance);
    if (rootDir.isEmpty() || entry.backupDir.isEmpty())
        return false;
    const QString root = QDir::cleanPath(QFileInfo(rootDir).absoluteFilePath());
    const QString path = QDir::cleanPath(QFileInfo(entry.backupDir).absoluteFilePath());
    return path.size() > root.size() && path.startsWith(root + QLatin1Char('/'), PathCase);
}

void SyncEngine::deleteBackups(const QList<HistoryEntry>& entries) const
{
    for (const HistoryEntry& entry : entries) {
        // the history file is only as trustworthy as the disk: never delete outside the backup root
        if (insideBackupRoot(entry))
            QDir(entry.backupDir).removeRecursively();
    }
}

}  // namespace Sync
