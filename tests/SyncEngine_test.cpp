// SPDX-License-Identifier: GPL-3.0-only
#include "SyncTestSupport.h"

#include <QCryptographicHash>
#include <QRegularExpression>

#include <memory>

#include "minecraft/sync/SyncEngine.h"
#include "minecraft/sync/SyncStore.h"

using namespace Sync;
using Testing::readFile;
using Testing::Rig;
using Testing::writeFile;

namespace {

const QString kOptions = QStringLiteral("options.txt");
const QString kOptiFine = QStringLiteral("optionsof.txt");
const QString kIris = QStringLiteral("config/iris.properties");
const QString kSodium = QStringLiteral("config/sodium-options.json");
const QString kServers = QStringLiteral("servers.dat");

QByteArray sha1(const QByteArray& bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha1);
}

#ifdef Q_OS_WIN
// Holds a file the way a running game or a virus scanner might. Shared reading
// still works, writing and renaming over the file does not; exclusive blocks
// even reading.
class FileLock {
   public:
    FileLock(const QString& path, bool exclusive)
    {
        const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
        m_handle = CreateFileW(native.c_str(), GENERIC_READ, exclusive ? 0 : FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                               nullptr);
    }
    ~FileLock()
    {
        if (valid())
            CloseHandle(m_handle);
    }
    bool valid() const { return m_handle != INVALID_HANDLE_VALUE; }

   private:
    HANDLE m_handle = INVALID_HANDLE_VALUE;
};
#endif

/** One engine, one store, one pile of instances, and a clock that stands still until told otherwise. */
struct Harness {
    Rig rig;
    Testing::Clock clock;
    Testing::FakeMerger merger;
    Config config;
    Environment env;
    std::unique_ptr<SyncStore> store;
    std::unique_ptr<SyncEngine> engine;

    Harness()
    {
        env.backupRoot = rig.backupRoot();
        env.merger = &merger;
        env.clock = clock.fn();
        store = std::make_unique<SyncStore>(rig.storeDir());
        store->load();
        engine = std::make_unique<SyncEngine>(*store, config, env);
    }

    Participant inst(const QString& id, const QString& version, const QString& fixtureName)
    {
        return rig.instanceFrom(id, version, fixtureName);
    }

    /** Puts a shared value into the store as if some instance had harvested it. */
    void share(const QString& file,
               const QString& key,
               const QString& value,
               const QString& source = QStringLiteral("src"),
               const QString& version = QStringLiteral("1.21.1"))
    {
        StoredValue v;
        v.value = value;
        v.sourceId = source;
        v.sourceName = source + QStringLiteral(" name");
        v.sourceVersion = version;
        v.updatedAt = clock.now;
        store->put(file, key, v);
    }

    Plan plan(const Participant& p) const { return engine->plan(p); }
    ApplyResult sync(const Participant& p) { return engine->apply(engine->plan(p)); }

    /** What the launcher does before a launch, minus the catch-up harvest: it leaves the baseline the next harvest needs. */
    void baseline(const Participant& p) { QCOMPARE(sync(p).outcome, Outcome::Ok); }
};

const Change* findChange(const Plan& plan, const QString& key, const QString& file = kOptions)
{
    for (const Change& change : plan.changes) {
        if (change.key == key && change.file == file)
            return &change;
    }
    return nullptr;
}

const Skip* findSkip(const QList<Skip>& skips, const QString& key, SkipReason reason)
{
    for (const Skip& skip : skips) {
        if (skip.key == key && skip.reason == reason)
            return &skip;
    }
    return nullptr;
}

QStringList keysOf(const QList<Change>& changes)
{
    QStringList keys;
    for (const Change& change : changes)
        keys.append(change.key.isEmpty() ? change.file : change.key);
    keys.sort();
    return keys;
}

// one value per category, to switch on and off
struct Sample {
    Category category;
    QString file;
    QString key;
    QString shared;    // what the store holds
    QString original;  // what the target has before
};

const QList<Sample>& samples()
{
    static const QList<Sample> list = {
        { Category::Controls, kOptions, QStringLiteral("key_key.jump"), QStringLiteral("key.keyboard.x"),
          QStringLiteral("key.keyboard.space") },
        { Category::Video, kOptions, QStringLiteral("fov"), QStringLiteral("0.75"), QStringLiteral("0.5") },
        { Category::Audio, kOptions, QStringLiteral("soundCategory_music"), QStringLiteral("0.2"), QStringLiteral("1.0") },
        { Category::Accessibility, kOptions, QStringLiteral("lang"), QStringLiteral("de_de"), QStringLiteral("en_us") },
        { Category::Chat, kOptions, QStringLiteral("chatOpacity"), QStringLiteral("0.5"), QStringLiteral("1.0") },
        { Category::Skin, kOptions, QStringLiteral("modelPart_hat"), QStringLiteral("false"), QStringLiteral("true") },
        { Category::ResourcePacks, kOptions, QStringLiteral("resourcePacks"), QStringLiteral("[\"vanilla\",\"file/A.zip\"]"),
          QStringLiteral("[]") },
        { Category::ModSettings, kIris, QStringLiteral("maxShadowRenderDistance"), QStringLiteral("8"), QStringLiteral("12") },
    };
    return list;
}

/** A 1.21.1 instance with everything the samples need: an Iris config, a pack folder and a server list. */
Participant sampleInstance(Harness& h, const QString& id)
{
    const Participant p = h.inst(id, QStringLiteral("1.21.1"), QStringLiteral("options-1.21.1.txt"));
    Rig::write(p, kIris, Testing::fixture(QStringLiteral("iris.properties")));
    Rig::write(p, QStringLiteral("resourcepacks/A.zip"), "zip");
    Rig::write(p, kServers, "x\n");
    return p;
}

}  // namespace

class SyncEngineTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- plan --------------------------------------------------------------

    void anEmptyStoreMeansAnEmptyPlan()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const Plan plan = h.plan(a);
        QCOMPARE(plan.outcome, Outcome::Ok);
        QVERIFY(plan.isEmpty());
        QVERIFY(plan.skipped.isEmpty());
        QCOMPARE(plan.instance.id, QStringLiteral("a"));
    }

    void aPlanSaysExactlyWhatWouldChange()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        h.share(kOptions, "key_key.jump", "key.keyboard.x");
        h.share(kOptions, "lang", "en_us");  // already the same
        const Plan plan = h.plan(a);
        QCOMPARE(plan.outcome, Outcome::Ok);
        QCOMPARE(plan.changes.size(), qsizetype(2));

        // in the order of the target's own file
        Change fov;
        fov.file = kOptions;
        fov.key = QStringLiteral("fov");
        fov.category = Category::Video;
        fov.from = QStringLiteral("0.5");
        fov.to = QStringLiteral("0.75");
        Change jump;
        jump.file = kOptions;
        jump.key = QStringLiteral("key_key.jump");
        jump.category = Category::Controls;
        jump.from = QStringLiteral("key.keyboard.space");
        jump.to = QStringLiteral("key.keyboard.x");
        QCOMPARE(plan.changes.at(0), fov);
        QCOMPARE(plan.changes.at(1), jump);
        QVERIFY(plan.skipped.isEmpty());

        // the plan remembers what it was made from
        QCOMPARE(plan.fileHashes.size(), qsizetype(1));
        QCOMPARE(plan.fileHashes.value(kOptions), sha1(Rig::read(a, kOptions)));
    }

    void planningWritesNothing()
    {
        Harness h;
        const Participant a = sampleInstance(h, "a");
        for (const Sample& s : samples())
            h.share(s.file, s.key, s.shared);
        h.share(kServers, "*", "hash");
        QVERIFY(writeFile(h.store->blobPath(kServers), "x\ny\n"));
        const QMap<QString, QByteArray> before = Testing::treeOf(h.rig.dir.path());
        const Plan plan = h.plan(a);
        QVERIFY(plan.changes.size() >= 8);
        QCOMPARE(Testing::treeOf(h.rig.dir.path()), before);
        QVERIFY(!QFileInfo::exists(h.rig.backupRoot()));
    }

    void anInstanceThatNeverRanIsNotStartedYetNotAnError_data()
    {
        QTest::addColumn<bool>("createFile");
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("no file") << false << QByteArray();
        QTest::newRow("empty file") << true << QByteArray();
        QTest::newRow("only blanks") << true << QByteArray("  \r\n\t\r\n");
    }
    void anInstanceThatNeverRanIsNotStartedYetNotAnError()
    {
        QFETCH(bool, createFile);
        QFETCH(QByteArray, bytes);
        Harness h;
        const Participant a = h.rig.instance("a", "1.21.1");
        if (createFile)
            QVERIFY(Rig::write(a, kOptions, bytes));
        h.share(kOptions, "fov", "0.75");

        const Plan plan = h.plan(a);
        QCOMPARE(plan.outcome, Outcome::NotStartedYet);
        QVERIFY(plan.error.isEmpty());
        QVERIFY(plan.isEmpty());

        const ApplyResult applied = h.engine->apply(plan);
        QCOMPARE(applied.outcome, Outcome::NotStartedYet);
        QVERIFY(applied.error.isEmpty());
        QVERIFY(applied.historyId.isEmpty());

        const HarvestResult harvested = h.engine->harvest(a);
        QCOMPARE(harvested.outcome, Outcome::NotStartedYet);
        QVERIFY(harvested.error.isEmpty());

        // and the game folder is exactly as we found it
        QCOMPARE(Rig::exists(a, kOptions), createFile);
        if (createFile)
            QCOMPARE(Rig::read(a, kOptions), bytes);
        QVERIFY(!QFileInfo::exists(h.rig.backupRoot()));
    }

    void anInstanceWithoutAGameFolderIsAnErrorWithWords()
    {
        Harness h;
        Participant a;
        a.id = QStringLiteral("a");
        QCOMPARE(h.plan(a).outcome, Outcome::Failed);
        QVERIFY(!h.plan(a).error.isEmpty());
        QCOMPARE(h.engine->harvest(a).outcome, Outcome::Failed);
    }

    void optedOutInstancesTakeNoPart()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        h.config.optedOut.insert(QStringLiteral("a"));
        QCOMPARE(h.plan(a).outcome, Outcome::OptedOut);
        QCOMPARE(h.engine->apply(h.plan(a)).outcome, Outcome::OptedOut);
        QCOMPARE(h.engine->harvest(a).outcome, Outcome::OptedOut);
        QCOMPARE(Rig::read(a, kOptions), Testing::fixture(QStringLiteral("options-1.21.1.txt")));
    }

    // ---- categories ----------------------------------------------------------

    void everyCategoryCanBeSwitchedOnAndOffOnItsOwn_data()
    {
        QTest::addColumn<int>("category");
        for (const Category category : categoryOrder())
            QTest::newRow(qPrintable(categoryId(category))) << int(category);
    }
    void everyCategoryCanBeSwitchedOnAndOffOnItsOwn()
    {
        QFETCH(int, category);
        const Category only = Category(category);
        Harness h;
        const Participant a = sampleInstance(h, "a");
        for (const Sample& s : samples())
            h.share(s.file, s.key, s.shared);
        h.share(kServers, "*", "hash", "src");
        QVERIFY(writeFile(h.store->blobPath(kServers), "x\ny\n"));

        // everything on: one change per category
        const Plan all = h.plan(a);
        QCOMPARE(all.changes.size(), qsizetype(9));
        QCOMPARE(all.skipped.size(), qsizetype(0));

        // only this one on
        h.config.enabled = only;
        const Plan alone = h.plan(a);
        QCOMPARE(alone.changes.size(), qsizetype(1));
        QCOMPARE(alone.changes.first().category, only);
        QVERIFY(alone.skipped.isEmpty());

        // everything but this one on
        h.config.enabled = allCategories() & ~Categories(only);
        const Plan without = h.plan(a);
        QCOMPARE(without.changes.size(), qsizetype(8));
        for (const Change& change : without.changes)
            QVERIFY(change.category != only);

        // all off: nothing at all
        h.config.enabled = Categories();
        QVERIFY(h.plan(a).isEmpty());
    }

    void aSingleInstanceCanSitOutACategory()
    {
        Harness h;
        const Participant a = sampleInstance(h, "a");
        const Participant b = sampleInstance(h, "b");
        h.share(kOptions, "fov", "0.75");
        h.share(kOptions, "key_key.jump", "key.keyboard.x");
        h.config.categoryOptOuts.insert(QStringLiteral("b"), Category::Video);
        QCOMPARE(keysOf(h.plan(a).changes), (QStringList{ "fov", "key_key.jump" }));
        QCOMPARE(keysOf(h.plan(b).changes), (QStringList{ "key_key.jump" }));
    }

    void keysNobodyOwnsAreNeverTouched()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        // old or hand edited stores may hold keys the rules no longer allow
        h.share(kOptions, "version", "1");
        h.share(kOptions, "lastServer", "evil.example.com:25565");
        h.share(kOptions, "soundDevice", "\"Other\"");
        h.share(kOptions, "tutorialStep", "none");
        h.share(kOptions, "onboardAccessibility", "true");
        h.share(kOptions, "telemetryOptInExtra", "true");
        h.share(kOptions, "overrideWidth", "1");
        h.share(kOptions, "somethingTheGameInventedLater", "1");
        h.share(kOptions, "incompatibleResourcePacks", "[\"file/x.zip\"]");
        const Plan plan = h.plan(a);
        QVERIFY(plan.changes.isEmpty());
        QVERIFY(plan.skipped.isEmpty());  // not even a note: they are not ours to talk about
        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);
        QCOMPARE(Rig::read(a, kOptions), Testing::fixture(QStringLiteral("options-1.21.1.txt")));
    }

    // ---- skips ---------------------------------------------------------------

    void aKeyTheTargetLacksIsSkippedWithAReasonAndNeverAdded()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "key_key.mymod.thing", "key.keyboard.y");
        h.share(kOptions, "fov", "0.75");
        const Plan plan = h.plan(a);
        QCOMPARE(plan.changes.size(), qsizetype(1));
        QCOMPARE(plan.skipped.size(), qsizetype(1));
        const Skip& skip = plan.skipped.first();
        QCOMPARE(skip.reason, SkipReason::KeyNotInTarget);
        QCOMPARE(skip.file, kOptions);
        QCOMPARE(skip.key, QStringLiteral("key_key.mymod.thing"));
        QCOMPARE(skip.category, Category::Controls);
        QCOMPARE(skip.storeValue, QStringLiteral("key.keyboard.y"));
        QVERIFY(!skip.detail.isEmpty());

        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);
        const QByteArray after = Rig::read(a, kOptions);
        QVERIFY(!after.contains("mymod"));
        QCOMPARE(Testing::changedKeys(Testing::fixture(QStringLiteral("options-1.21.1.txt")), after), QStringList{ "fov" });
    }

    void missingKeysAreListedInAStableOrder()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "key_key.z", "key.keyboard.z");
        h.share(kOptions, "key_key.b", "key.keyboard.b");
        h.share(kOptions, "key_key.m", "key.keyboard.m");
        const Plan plan = h.plan(a);
        QCOMPARE(plan.skipped.size(), qsizetype(3));
        QCOMPARE(plan.skipped.at(0).key, QStringLiteral("key_key.b"));
        QCOMPARE(plan.skipped.at(1).key, QStringLiteral("key_key.m"));
        QCOMPARE(plan.skipped.at(2).key, QStringLiteral("key_key.z"));
    }

    void aFileTheTargetLacksIsSkippedOncePerCategoryAndNeverCreated()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kIris, "enableShaders", "false");
        h.share(kIris, "maxShadowRenderDistance", "8");
        h.share(kSodium, "quality.weather_quality", "\"FAST\"");
        h.share(kOptiFine, "ofFogType", "2");
        h.share(kOptiFine, "key_of.key.zoom", "key.keyboard.c");
        const Plan plan = h.plan(a);
        QVERIFY(plan.changes.isEmpty());
        // iris, sodium and optifine as mod settings, optifine's zoom key as a control
        QCOMPARE(plan.skipped.size(), qsizetype(4));
        QSet<QString> seen;
        for (const Skip& skip : plan.skipped) {
            QCOMPARE(skip.reason, SkipReason::FileNotInTarget);
            QVERIFY(skip.key.isEmpty());
            QVERIFY(!skip.detail.isEmpty());
            seen.insert(skip.file + QLatin1Char('|') + categoryId(skip.category));
        }
        QCOMPARE(seen, (QSet<QString>{ QStringLiteral("config/iris.properties|mod-settings"),
                                       QStringLiteral("config/sodium-options.json|mod-settings"),
                                       QStringLiteral("optionsof.txt|mod-settings"), QStringLiteral("optionsof.txt|controls") }));

        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);
        QVERIFY(!Rig::exists(a, kIris));
        QVERIFY(!Rig::exists(a, kSodium));
        QVERIFY(!Rig::exists(a, kOptiFine));
    }

    void aFileThatIsNotUsableIsLeftAlone()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const QByteArray broken = "{ \"quality\": { \"weather_quality\": ";
        QVERIFY(Rig::write(a, kSodium, broken));
        h.share(kSodium, "quality.weather_quality", "\"FAST\"");
        h.share(kOptions, "fov", "0.75");
        const Plan plan = h.plan(a);
        QCOMPARE(plan.changes.size(), qsizetype(1));
        QCOMPARE(plan.skipped.size(), qsizetype(1));
        QCOMPARE(plan.skipped.first().reason, SkipReason::FileUnparseable);
        QCOMPARE(plan.skipped.first().file, kSodium);
        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);
        QCOMPARE(Rig::read(a, kSodium), broken);
    }

    void numericAndNamedKeyBindsAreNeverMixed()
    {
        Harness h;
        const Participant modern = h.inst("modern", "1.21.1", "options-1.21.1.txt");
        const Participant old112 = h.inst("old112", "1.12.2", "options-1.12.2.txt");
        const Participant old189 = h.inst("old189", "1.8.9", "options-1.8.9.txt");

        // a 1.12 bind offered to a 1.21 instance
        h.share(kOptions, "key_key.jump", "30", "from112", "1.12.2");
        Plan plan = h.plan(modern);
        QVERIFY(plan.changes.isEmpty());
        const Skip* skip = findSkip(plan.skipped, QStringLiteral("key_key.jump"), SkipReason::ShapeMismatch);
        QVERIFY(skip);
        QCOMPARE(skip->category, Category::Controls);
        QCOMPARE(skip->storeValue, QStringLiteral("30"));
        QCOMPARE(skip->currentValue, QStringLiteral("key.keyboard.space"));
        QVERIFY(skip->detail.contains(QStringLiteral("named key")));
        QVERIFY(skip->detail.contains(QStringLiteral("numeric key code")));

        // numbers do go between numeric versions
        plan = h.plan(old189);
        QCOMPARE(plan.changes.size(), qsizetype(1));
        QCOMPARE(plan.changes.first().from, QStringLiteral("57"));
        QCOMPARE(plan.changes.first().to, QStringLiteral("30"));
        plan = h.plan(old112);
        QCOMPARE(plan.changes.size(), qsizetype(1));

        // and a modern bind offered to old ones
        h.share(kOptions, "key_key.jump", "key.keyboard.x", "fromModern", "1.21.1");
        QVERIFY(h.plan(old112).changes.isEmpty());
        QVERIFY(findSkip(h.plan(old112).skipped, QStringLiteral("key_key.jump"), SkipReason::ShapeMismatch));
        QVERIFY(findSkip(h.plan(old189).skipped, QStringLiteral("key_key.jump"), SkipReason::ShapeMismatch));
        QCOMPARE(h.plan(modern).changes.size(), qsizetype(1));

        // mouse buttons too: -100 is a number, key.mouse.left a name
        h.share(kOptions, "key_key.attack", "-99", "from112", "1.12.2");
        QVERIFY(findSkip(h.plan(modern).skipped, QStringLiteral("key_key.attack"), SkipReason::ShapeMismatch));
        QVERIFY(findChange(h.plan(old112), QStringLiteral("key_key.attack")));
    }

    void valuesInADifferentShapeAreSkipped_data()
    {
        QTest::addColumn<QString>("fixtureName");
        QTest::addColumn<QString>("version");
        QTest::addColumn<QString>("key");
        QTest::addColumn<QString>("shared");
        QTest::newRow("number into boolean") << "options-1.21.1.txt" << "1.21.1" << "ao" << "2";
        QTest::newRow("boolean into number") << "options-1.8.9.txt" << "1.8.9" << "ao" << "true";
        QTest::newRow("boolean into a quoted string") << "options-1.21.1.txt" << "1.21.1" << "renderClouds" << "true";
        QTest::newRow("quoted string into a boolean") << "options-1.8.9.txt" << "1.8.9" << "renderClouds" << "\"true\"";
        QTest::newRow("bare word into a quoted string") << "options-1.21.1.txt" << "1.21.1" << "mainHand" << "left";
        QTest::newRow("quoted string into a bare word") << "options-1.12.2.txt" << "1.12.2" << "mainHand" << "\"left\"";
        QTest::newRow("whole number into a decimal") << "options-1.21.1.txt" << "1.21.1" << "fov" << "70";
        QTest::newRow("decimal into a whole number") << "options-1.21.1.txt" << "1.21.1" << "renderDistance" << "12.5";
        QTest::newRow("text into a number") << "options-1.21.1.txt" << "1.21.1" << "maxFps" << "\"unlimited\"";
        QTest::newRow("boolean into a number") << "options-1.21.1.txt" << "1.21.1" << "renderDistance" << "true";
        QTest::newRow("scalar into a list") << "options-1.21.1.txt" << "1.21.1" << "resourcePacks" << "vanilla";
        QTest::newRow("list into a scalar") << "options-1.21.1.txt" << "1.21.1" << "chatOpacity" << "[1.0]";
        QTest::newRow("old language code into a new one") << "options-1.21.1.txt" << "1.21.1" << "lang" << "en_US";
        QTest::newRow("new language code into an old one") << "options-1.8.9.txt" << "1.8.9" << "lang" << "en_us";
    }
    void valuesInADifferentShapeAreSkipped()
    {
        QFETCH(QString, fixtureName);
        QFETCH(QString, version);
        QFETCH(QString, key);
        QFETCH(QString, shared);
        Harness h;
        const Participant a = h.inst("a", version, fixtureName);
        h.share(kOptions, key, shared);
        const Plan plan = h.plan(a);
        QVERIFY2(plan.changes.isEmpty(), qPrintable(keysOf(plan.changes).join(QLatin1Char(','))));
        const Skip* skip = findSkip(plan.skipped, key, SkipReason::ShapeMismatch);
        QVERIFY(skip);
        QVERIFY(!skip->detail.isEmpty());
        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);
        QCOMPARE(Rig::read(a, kOptions), Testing::fixture(fixtureName));
    }

    void cloudsSetToFastReachTheVersionsThatKnowTheWord()
    {
        Harness h;
        const Participant a = h.inst("a", "1.16.5", "options-1.12.2.txt");
        const Participant old = h.inst("old", "1.7.10", "options-1.8.9.txt");
        const QString clouds = QStringLiteral("renderClouds");
        h.share(kOptions, clouds, "fast", "src", "1.16.5");
        const Plan plan = h.plan(a);
        QCOMPARE(keysOf(plan.changes), QStringList{ clouds });
        QCOMPARE(plan.changes.first().to, QStringLiteral("fast"));
        // 1.7.10 would take the word for off
        QVERIFY(h.plan(old).changes.isEmpty());
        QVERIFY(findSkip(h.plan(old).skipped, clouds, SkipReason::ShapeMismatch));
        // and the way back
        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);
        h.share(kOptions, clouds, "false", "src", "1.16.5");
        QCOMPARE(keysOf(h.plan(a).changes), QStringList{ clouds });
    }

    void keyModifiersTravelOnlyToLoadersThatReadThem()
    {
        Harness h;
        const Participant vanilla = h.inst("vanilla", "1.21.1", "options-1.21.1.txt");
        const Participant modded = h.inst("modded", "1.21.1", "options-1.21.1-modded.txt");

        h.share(kOptions, "key_key.jump", "key.keyboard.k:CONTROL");
        QVERIFY(h.plan(vanilla).changes.isEmpty());
        QVERIFY(findSkip(h.plan(vanilla).skipped, QStringLiteral("key_key.jump"), SkipReason::ShapeMismatch));
        // this one already writes modifiers, so its loader understands them
        // (each plan is kept while the change found in it is read: the change lives inside it)
        const Plan withModifier = h.plan(modded);
        const Change* change = findChange(withModifier, QStringLiteral("key_key.jump"));
        QVERIFY(change);
        QCOMPARE(change->to, QStringLiteral("key.keyboard.k:CONTROL"));

        // and a plain bind may always go into a bind that has a modifier
        h.share(kOptions, "key_key.craftingtweaks.compress_one", "key.keyboard.j");
        const Plan plainBind = h.plan(modded);
        const Change* plain = findChange(plainBind, QStringLiteral("key_key.craftingtweaks.compress_one"));
        QVERIFY(plain);
        QCOMPARE(plain->from, QStringLiteral("key.keyboard.k:CONTROL"));
        QCOMPARE(plain->to, QStringLiteral("key.keyboard.j"));
    }

    void aValueTheGameWouldResetIsNeitherCopiedNorTakenBackAsAChoice()
    {
        Harness h;
        const QString gamma = QStringLiteral("gamma");
        const QString distance = QStringLiteral("renderDistance");
        const Participant bright = h.inst("bright", "1.18.2", "options-1.12.2.txt");
        const Participant modern = h.inst("modern", "1.21.1", "options-1.21.1.txt");
        h.baseline(bright);
        QVERIFY(Rig::write(bright, kOptions, Testing::setLine(Rig::read(bright, kOptions), "gamma", "10.0")));
        h.clock.advance(60);
        QCOMPARE(h.engine->harvest(bright).stored.size(), qsizetype(1));
        h.share(kOptions, distance, "48");

        const Plan plan = h.plan(modern);
        QVERIFY(plan.changes.isEmpty());
        const Skip* skip = findSkip(plan.skipped, gamma, SkipReason::OutOfRange);
        QVERIFY(skip);
        QCOMPARE(skip->storeValue, QStringLiteral("10.0"));
        QVERIFY(findSkip(plan.skipped, distance, SkipReason::OutOfRange));

        // an instance that goes further itself has a mod that lets it
        const Participant modded = h.inst("modded", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(modded, kOptions, Testing::setLine(Rig::read(modded, kOptions), "renderDistance", "64")));
        QCOMPARE(keysOf(h.plan(modded).changes), QStringList{ distance });

        // One that was given such a value before, and whose game has put its default there since.
        const Participant given = h.inst("given", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(given, kOptions, Testing::setLine(Rig::read(given, kOptions), "gamma", "10.0")));
        QCOMPARE(h.engine->harvest(given).outcome, Outcome::Ok);
        QVERIFY(Rig::write(given, kOptions, Testing::setLine(Rig::read(given, kOptions), "gamma", "0.5")));
        h.clock.advance(60);
        const HarvestResult reset = h.engine->harvest(given);
        QVERIFY(reset.stored.isEmpty());
        QVERIFY(findSkip(reset.notStored, gamma, SkipReason::OutOfRange));
        QCOMPARE(h.store->find(kOptions, gamma)->value, QStringLiteral("10.0"));

        // what the player chooses there afterwards is a choice
        QVERIFY(Rig::write(given, kOptions, Testing::setLine(Rig::read(given, kOptions), "gamma", "0.75")));
        h.clock.advance(60);
        QCOMPARE(h.engine->harvest(given).stored.size(), qsizetype(1));
        QCOMPARE(h.store->find(kOptions, gamma)->value, QStringLiteral("0.75"));
    }

    // ---- resource packs and shader packs -----------------------------------

    void resourcePacksKeepStoreOrderForPacksTheTargetHasAndItsOwnExtrasComeLast()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const QByteArray original =
            Testing::setLine(Rig::read(a, kOptions), "resourcePacks", "[\"vanilla\",\"file/Extra.zip\",\"file/A.zip\"]");
        QVERIFY(Rig::write(a, kOptions, original));
        for (const char* name : { "A.zip", "B.zip", "Extra.zip" })
            QVERIFY(Rig::write(a, QStringLiteral("resourcepacks/%1").arg(QString::fromLatin1(name)), "zip"));
        QVERIFY(QDir().mkpath(Rig::path(a, QStringLiteral("resourcepacks/FolderPack"))));
        h.share(kOptions, "resourcePacks", "[\"vanilla\",\"file/B.zip\",\"file/Gone.zip\",\"file/FolderPack\",\"file/A.zip\",\"fabric\"]");

        const Plan plan = h.plan(a);
        QCOMPARE(plan.changes.size(), qsizetype(1));
        QCOMPARE(plan.changes.first().category, Category::ResourcePacks);
        QCOMPARE(plan.changes.first().from, QStringLiteral("[\"vanilla\",\"file/Extra.zip\",\"file/A.zip\"]"));
        QCOMPARE(plan.changes.first().to,
                 QStringLiteral("[\"vanilla\",\"file/B.zip\",\"file/FolderPack\",\"file/A.zip\",\"fabric\",\"file/Extra.zip\"]"));
        // the pack the instance does not have is said out loud
        const Skip* gone = findSkip(plan.skipped, QStringLiteral("resourcePacks"), SkipReason::PackNotInstalled);
        QVERIFY(gone);
        QCOMPARE(gone->storeValue, QStringLiteral("file/Gone.zip"));
        QVERIFY(gone->detail.contains(QStringLiteral("file/Gone.zip")));
        QCOMPARE(plan.skipped.size(), qsizetype(1));

        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);
        QCOMPARE(Testing::valueOf(Rig::read(a, kOptions), QStringLiteral("resourcePacks")), plan.changes.first().to);
        QCOMPARE(Testing::changedKeys(original, Rig::read(a, kOptions)), QStringList{ "resourcePacks" });
    }

    void aPackListThatAlreadyMatchesIsNoChange()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "resourcePacks", "[ \"vanilla\" , \"file/A.zip\" ]")));
        QVERIFY(Rig::write(a, QStringLiteral("resourcepacks/A.zip"), "zip"));
        h.share(kOptions, "resourcePacks", "[\"vanilla\",\"file/A.zip\"]");
        QVERIFY(h.plan(a).isEmpty());
    }

    void packListsFromOldAndNewVersionsAreNotMixed()
    {
        Harness h;
        const Participant modern = h.inst("modern", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(modern, QStringLiteral("resourcepacks/Faithful 32x.zip"), "zip"));
        h.share(kOptions, "resourcePacks", "[\"Faithful 32x.zip\"]", "from112", "1.12.2");
        Plan plan = h.plan(modern);
        QVERIFY(plan.changes.isEmpty());
        QVERIFY(findSkip(plan.skipped, QStringLiteral("resourcePacks"), SkipReason::ShapeMismatch));

        const Participant old = h.inst("old", "1.8.9", "options-1.8.9.txt");
        h.share(kOptions, "resourcePacks", "[\"vanilla\",\"file/Faithful 32x.zip\"]", "fromModern", "1.21.1");
        plan = h.plan(old);
        QVERIFY(plan.changes.isEmpty());
        QVERIFY(findSkip(plan.skipped, QStringLiteral("resourcePacks"), SkipReason::ShapeMismatch));
    }

    void oldVersionsShareBareFileNamePackLists()
    {
        Harness h;
        const Participant a = h.inst("a", "1.8.9", "options-1.8.9.txt");  // has ["Faithful 32x.zip"]
        QVERIFY(Rig::write(a, QStringLiteral("resourcepacks/Faithful 32x.zip"), "zip"));
        QVERIFY(Rig::write(a, QStringLiteral("resourcepacks/Moo Pack.zip"), "zip"));
        h.share(kOptions, "resourcePacks", "[\"Moo Pack.zip\",\"Faithful 32x.zip\",\"Lost.zip\"]", "from112", "1.12.2");
        const Plan plan = h.plan(a);
        QCOMPARE(plan.changes.size(), qsizetype(1));
        QCOMPARE(plan.changes.first().to, QStringLiteral("[\"Moo Pack.zip\",\"Faithful 32x.zip\"]"));
        QVERIFY(findSkip(plan.skipped, QStringLiteral("resourcePacks"), SkipReason::PackNotInstalled));
    }

    void aShaderPackMustBeInstalledBeforeItIsSwitchedTo()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(a, kIris, Testing::fixture(QStringLiteral("iris.properties"))));
        h.share(kIris, "shaderPack", "PotatoShaders_v1.0d.zip");
        Plan plan = h.plan(a);
        QVERIFY(plan.changes.isEmpty());
        const Skip* skip = findSkip(plan.skipped, QStringLiteral("shaderPack"), SkipReason::ShaderPackNotInstalled);
        QVERIFY(skip);
        QCOMPARE(skip->category, Category::ModSettings);
        QCOMPARE(skip->file, kIris);
        QVERIFY(skip->detail.contains(QStringLiteral("PotatoShaders_v1.0d.zip")));

        QVERIFY(Rig::write(a, QStringLiteral("shaderpacks/PotatoShaders_v1.0d.zip"), "zip"));
        plan = h.plan(a);
        QCOMPARE(plan.changes.size(), qsizetype(1));
        QCOMPARE(plan.changes.first().to, QStringLiteral("PotatoShaders_v1.0d.zip"));
        QCOMPARE(plan.changes.first().from, QStringLiteral("ComplementaryReimagined_r5.9.3 + EuphoriaPatches_1.10.5"));
    }

    void noShaderPackAtAllNeedsNoFile()
    {
        Harness h;
        const Participant a = h.inst("a", "1.12.2", "options-1.12.2.txt");
        QVERIFY(Rig::write(a, QStringLiteral("optionsshaders.txt"), Testing::fixture(QStringLiteral("optionsshaders.txt"))));
        h.share(QStringLiteral("optionsshaders.txt"), "shaderPack", "OFF");
        Plan plan = h.plan(a);
        QCOMPARE(plan.changes.size(), qsizetype(1));
        QCOMPARE(plan.changes.first().to, QStringLiteral("OFF"));
        h.share(QStringLiteral("optionsshaders.txt"), "shaderPack", "(internal)");
        QCOMPARE(h.plan(a).changes.first().to, QStringLiteral("(internal)"));
    }

    // ---- apply ----------------------------------------------------------------

    void applyChangesOnlyThePlannedValuesAndAddsNothing()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1-modded.txt");
        const QByteArray original = Rig::read(a, kOptions);
        h.share(kOptions, "fov", "0.9");
        h.share(kOptions, "key_key.jump", "key.keyboard.right.control");
        h.share(kOptions, "key_key.craftingtweaks.compress_one", "key.keyboard.j");
        h.share(kOptions, "soundCategory_music", "0.3");
        h.share(kOptions, "key_key.not.in.this.instance", "key.keyboard.q");
        h.share(kOptions, "somethingTheRulesDoNotKnow", "5");

        const ApplyResult result = h.engine->apply(h.plan(a));
        QCOMPARE(result.outcome, Outcome::Ok);
        QCOMPARE(keysOf(result.applied),
                 (QStringList{ "fov", "key_key.craftingtweaks.compress_one", "key_key.jump", "soundCategory_music" }));
        QCOMPARE(result.skipped.size(), qsizetype(1));

        const QByteArray after = Rig::read(a, kOptions);
        QCOMPARE(Testing::changedKeys(original, after),
                 (QStringList{ "fov", "key_key.jump", "key_key.craftingtweaks.compress_one", "soundCategory_music" }));
        QVERIFY(!after.contains("not.in.this.instance"));
        QVERIFY(!after.contains("RulesDoNotKnow"));
        // byte for byte what a careful hand edit gives
        QByteArray expected = original;
        expected = Testing::setLine(expected, "fov", "0.9");
        expected = Testing::setLine(expected, "key_key.jump", "key.keyboard.right.control");
        expected = Testing::setLine(expected, "key_key.craftingtweaks.compress_one", "key.keyboard.j");
        expected = Testing::setLine(expected, "soundCategory_music", "0.3");
        QCOMPARE(after, expected);
    }

    void lineEndingsAndTheLastNewlineSurviveAnApply_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        const QByteArray crlf = Testing::fixture(QStringLiteral("options-1.21.1.txt"));
        const QByteArray lf = Testing::toLf(crlf);
        QByteArray noNewline = crlf;
        noNewline.chop(2);
        QByteArray lfNoNewline = lf;
        lfNoNewline.chop(1);
        QByteArray mixed = lf;
        mixed.replace("fov:0.5\n", "fov:0.5\r\n");
        mixed.replace("lang:en_us\n", "lang:en_us\r\n");
        QTest::newRow("CRLF as the game writes it on Windows") << crlf;
        QTest::newRow("LF") << lf;
        QTest::newRow("CRLF without the last newline") << noNewline;
        QTest::newRow("LF without the last newline") << lfNoNewline;
        QTest::newRow("mixed") << mixed;
    }
    void lineEndingsAndTheLastNewlineSurviveAnApply()
    {
        QFETCH(QByteArray, bytes);
        Harness h;
        const Participant a = h.rig.instance("a", "1.21.1");
        QVERIFY(Rig::write(a, kOptions, bytes));
        h.share(kOptions, "fov", "0.123456789");
        h.share(kOptions, "lang", "de_de");
        h.share(kOptions, "modelPart_hat", "false");  // the very last line of the file
        QCOMPARE(h.sync(a).outcome, Outcome::Ok);
        QByteArray expected = Testing::setLine(bytes, "fov", "0.123456789");
        expected = Testing::setLine(expected, "lang", "de_de");
        expected = Testing::setLine(expected, "modelPart_hat", "false");
        QCOMPARE(Rig::read(a, kOptions), expected);
        QCOMPARE(Rig::read(a, kOptions).endsWith('\n'), bytes.endsWith('\n'));
    }

    void duplicateAndMalformedLinesComeThroughAnApply()
    {
        Harness h;
        const Participant a = h.rig.instance("a", "1.21.1");
        const QByteArray original = "version:3955\r\nfov:0.1\r\nthis line is nobody's\r\nfov:0.5\r\n:\r\nlang:en_us\r\nfov:0.5";
        QVERIFY(Rig::write(a, kOptions, original));
        h.share(kOptions, "fov", "0.9");
        const Plan plan = h.plan(a);
        QCOMPARE(plan.changes.size(), qsizetype(1));
        QCOMPARE(plan.changes.first().from, QStringLiteral("0.5"));  // the last one is what the game reads
        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);
        QCOMPARE(Rig::read(a, kOptions),
                 QByteArray("version:3955\r\nfov:0.1\r\nthis line is nobody's\r\nfov:0.5\r\n:\r\nlang:en_us\r\nfov:0.9"));
    }

    void modFilesAreChangedKeyByKeyToo()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(a, kIris, Testing::fixture(QStringLiteral("iris.properties"))));
        QVERIFY(Rig::write(a, kSodium, Testing::fixture(QStringLiteral("sodium-options-0.6.json"))));
        QVERIFY(Rig::write(a, kOptiFine, Testing::fixture(QStringLiteral("optionsof-1.12.2.txt"))));
        QVERIFY(Rig::write(a, QStringLiteral("optionsshaders.txt"), Testing::fixture(QStringLiteral("optionsshaders.txt"))));
        h.share(kIris, "maxShadowRenderDistance", "20");
        h.share(kIris, "disableUpdateMessage", "true");  // denied
        h.share(kSodium, "quality.weather_quality", "\"FAST\"");
        h.share(kSodium, "performance.chunk_builder_threads", "6");
        h.share(kSodium, "notifications.has_seen_donation_prompt", "false");  // denied
        h.share(kSodium, "quality.only_in_newer_sodium", "true");
        h.share(kOptiFine, "ofFogType", "3");
        h.share(kOptiFine, "ofFullscreenMode", "1920x1080");  // denied
        h.share(kOptiFine, "key_of.key.zoom", "key.keyboard.z");
        h.share(QStringLiteral("optionsshaders.txt"), "shadowResMul", "2.0");

        const Plan plan = h.plan(a);
        // iris 1, sodium 2, optifine 1, optifine shaders 1; the zoom key is a name where the file has a number
        QCOMPARE(plan.changes.size(), qsizetype(5));
        QVERIFY(findSkip(plan.skipped, QStringLiteral("quality.only_in_newer_sodium"), SkipReason::KeyNotInTarget));
        QVERIFY(findSkip(plan.skipped, QStringLiteral("key_of.key.zoom"), SkipReason::ShapeMismatch));
        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);

        QByteArray iris = Testing::fixture(QStringLiteral("iris.properties"));
        iris = Testing::setLine(iris, "maxShadowRenderDistance", "20", '=');
        QCOMPARE(Rig::read(a, kIris), iris);
        QByteArray sodium = Testing::fixture(QStringLiteral("sodium-options-0.6.json"));
        sodium.replace("\"weather_quality\": \"FANCY\"", "\"weather_quality\": \"FAST\"");
        sodium.replace("\"chunk_builder_threads\": 2", "\"chunk_builder_threads\": 6");
        QCOMPARE(Rig::read(a, kSodium), sodium);
        QCOMPARE(Rig::read(a, kOptiFine), Testing::setLine(Testing::fixture(QStringLiteral("optionsof-1.12.2.txt")), "ofFogType", "3"));
        QCOMPARE(Rig::read(a, QStringLiteral("optionsshaders.txt")),
                 Testing::setLine(Testing::fixture(QStringLiteral("optionsshaders.txt")), "shadowResMul", "2.0", '='));
    }

    void everyFileThatChangesIsBackedUpFirstInATimestampedFolder()
    {
        Harness h;
        const Participant a = h.inst("my-pack", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(a, kIris, Testing::fixture(QStringLiteral("iris.properties"))));
        QVERIFY(Rig::write(a, kSodium, Testing::fixture(QStringLiteral("sodium-options-0.6.json"))));
        QVERIFY(Rig::write(a, kOptiFine, Testing::fixture(QStringLiteral("optionsof-1.12.2.txt"))));
        const QMap<QString, QByteArray> before = { { kOptions, Rig::read(a, kOptions) },
                                                   { kIris, Rig::read(a, kIris) },
                                                   { kSodium, Rig::read(a, kSodium) },
                                                   { kOptiFine, Rig::read(a, kOptiFine) } };
        h.share(kOptions, "fov", "0.75");
        h.share(kIris, "maxShadowRenderDistance", "20");
        h.share(kSodium, "performance.chunk_builder_threads", "6");

        const ApplyResult result = h.sync(a);
        QCOMPARE(result.outcome, Outcome::Ok);
        QVERIFY(!result.historyId.isEmpty());

        // inside the root we passed, named after the time and the instance
        const QDir root(h.rig.backupRoot());
        QVERIFY(QFileInfo(result.backupDir).isDir());
        QCOMPARE(QFileInfo(result.backupDir).dir().absolutePath(), root.absolutePath());
        QCOMPARE(QFileInfo(result.backupDir).fileName(), result.historyId);
        const QRegularExpression pattern(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}_\\d{2}-\\d{2}-\\d{2}-\\d{3}_my-pack$"));
        QVERIFY2(pattern.match(result.historyId).hasMatch(), qPrintable(result.historyId));

        // the original bytes of exactly the files that change, nothing else
        const QMap<QString, QByteArray> saved = Testing::treeOf(result.backupDir);
        QCOMPARE(saved.keys(), (QStringList{ "config/iris.properties", "config/sodium-options.json", "options.txt" }));
        for (auto it = saved.cbegin(); it != saved.cend(); ++it)
            QCOMPARE(it.value(), before.value(it.key()));
        // and the files themselves have moved on
        QVERIFY(Rig::read(a, kOptions) != before.value(kOptions));
        QCOMPARE(Rig::read(a, kOptiFine), before.value(kOptiFine));

        // history knows what was done, and can tell later whether the game has touched the files since
        QCOMPARE(h.store->history().size(), qsizetype(1));
        const HistoryEntry& entry = h.store->history().first();
        QCOMPARE(entry.id, result.historyId);
        QCOMPARE(entry.instance.id, QStringLiteral("my-pack"));
        QCOMPARE(entry.backupDir, result.backupDir);
        QCOMPARE(entry.when, h.clock.now);
        QCOMPARE(entry.changes.size(), qsizetype(3));
        QCOMPARE(entry.files.size(), qsizetype(3));
        for (const BackedUpFile& file : entry.files) {
            QVERIFY(file.existedBefore);
            QCOMPARE(file.hashAfter, sha1(Rig::read(a, file.file)));
        }
        // the history is on disk, not just in memory
        SyncStore reread(h.rig.storeDir());
        reread.load();
        QCOMPARE(reread.history().size(), qsizetype(1));
    }

    void twoAppliesAtTheSameInstantGetTheirOwnBackupFolders()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        const ApplyResult first = h.sync(a);
        h.share(kOptions, "fov", "0.25");
        const ApplyResult second = h.sync(a);
        QCOMPARE(first.outcome, Outcome::Ok);
        QCOMPARE(second.outcome, Outcome::Ok);
        QVERIFY(first.backupDir != second.backupDir);
        QVERIFY(QFileInfo(first.backupDir).isDir());
        QVERIFY(QFileInfo(second.backupDir).isDir());
        QCOMPARE(readFile(QDir(first.backupDir).filePath(kOptions)), Testing::fixture(QStringLiteral("options-1.21.1.txt")));
    }

    void applyLeavesNoTemporaryFilesBehind()
    {
        Harness h;
        const Participant a = sampleInstance(h, "a");
        for (const Sample& s : samples())
            h.share(s.file, s.key, s.shared);
        const QStringList before = Testing::treeOf(a.gameDir).keys();
        QCOMPARE(h.sync(a).outcome, Outcome::Ok);
        QCOMPARE(Testing::treeOf(a.gameDir).keys(), before);
    }

    void aPlanWhoseFilesChangedAfterwardsIsRefused()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        const Plan plan = h.plan(a);
        QCOMPARE(plan.changes.size(), qsizetype(1));

        // the game saved something in between
        const QByteArray touched = Testing::setLine(Rig::read(a, kOptions), "guiScale", "2");
        QVERIFY(Rig::write(a, kOptions, touched));
        const ApplyResult result = h.engine->apply(plan);
        QCOMPARE(result.outcome, Outcome::Conflict);
        QVERIFY(!result.error.isEmpty());
        QVERIFY(result.historyId.isEmpty());
        QCOMPARE(Rig::read(a, kOptions), touched);
        QVERIFY(!QFileInfo::exists(h.rig.backupRoot()));
        QVERIFY(h.store->history().isEmpty());

        // planning again is the way out
        QCOMPARE(h.sync(a).outcome, Outcome::Ok);
        QCOMPARE(Testing::valueOf(Rig::read(a, kOptions), QStringLiteral("fov")), QStringLiteral("0.75"));
        QCOMPARE(Testing::valueOf(Rig::read(a, kOptions), QStringLiteral("guiScale")), QStringLiteral("2"));
    }

    void aPlanForAFileThatAppearedOrVanishedIsRefused()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kServers, "*", "hash", "src");
        QVERIFY(writeFile(h.store->blobPath(kServers), "x\n"));
        const Plan plan = h.plan(a);  // would create servers.dat
        QCOMPARE(plan.changes.size(), qsizetype(1));
        QVERIFY(Rig::write(a, kServers, "someone else's list\n"));
        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Conflict);
        QCOMPARE(Rig::read(a, kServers), QByteArray("someone else's list\n"));
    }

    void aForgedPlanIsRefusedToo()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        Plan plan = h.plan(a);
        plan.changes[0].from = QStringLiteral("0.123");
        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Conflict);
        plan = h.plan(a);
        plan.changes[0].file = QStringLiteral("../outside.txt");
        const ApplyResult result = h.engine->apply(plan);
        QCOMPARE(result.outcome, Outcome::Failed);
        QVERIFY(!QFileInfo::exists(h.rig.dir.filePath(QStringLiteral("instances/a/outside.txt"))));
    }

    void applyNeedsABackupRootAndWritesNothingWithoutOne()
    {
        Harness h;
        h.env.backupRoot.clear();
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        const ApplyResult result = h.sync(a);
        QCOMPARE(result.outcome, Outcome::Failed);
        QVERIFY(!result.error.isEmpty());
        QCOMPARE(Rig::read(a, kOptions), Testing::fixture(QStringLiteral("options-1.21.1.txt")));
    }

    void ifTheBackupCannotBeMadeNothingIsChanged()
    {
        Harness h;
        // the backup root is a file, so no folder can go in it
        QVERIFY(writeFile(h.rig.dir.filePath(QStringLiteral("not-a-folder")), "x"));
        h.env.backupRoot = h.rig.dir.filePath(QStringLiteral("not-a-folder/backups"));
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        const ApplyResult result = h.sync(a);
        QCOMPARE(result.outcome, Outcome::Failed);
        QVERIFY(result.error.contains(QStringLiteral("back up")));
        QCOMPARE(Rig::read(a, kOptions), Testing::fixture(QStringLiteral("options-1.21.1.txt")));
        QVERIFY(h.store->history().isEmpty());
    }

    void anEmptyPlanStillLeavesABaselineForTheNextHarvest()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        QVERIFY(h.store->loadSnapshot(QStringLiteral("a")).isEmpty());
        const ApplyResult result = h.sync(a);
        QCOMPARE(result.outcome, Outcome::Ok);
        QVERIFY(result.historyId.isEmpty());
        const Snapshot snapshot = h.store->loadSnapshot(QStringLiteral("a"));
        QCOMPARE(snapshot.value(kOptions).value(QStringLiteral("fov")), QStringLiteral("0.5"));
        // only synced keys, never the denied or unknown ones
        QVERIFY(!snapshot.value(kOptions).contains(QStringLiteral("lastServer")));
        QVERIFY(!snapshot.value(kOptions).contains(QStringLiteral("version")));
        QVERIFY(!QFileInfo::exists(h.rig.backupRoot()));
    }

    // ---- locked and unwritable files -----------------------------------------

    void aLockedOptionsFileIsAClearErrorNeverAPartialWrite()
    {
#ifdef Q_OS_WIN
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        {
            FileLock lock(Rig::path(a, kOptions), true);
            QVERIFY(lock.valid());
            const Plan plan = h.plan(a);
            QCOMPARE(plan.outcome, Outcome::Failed);
            QVERIFY(plan.changes.isEmpty());
            QVERIFY2(plan.error.contains(QStringLiteral("options.txt")), qPrintable(plan.error));
            QVERIFY2(plan.error.contains(QStringLiteral("could not be read")), qPrintable(plan.error));

            const HarvestResult harvest = h.engine->harvest(a);
            QCOMPARE(harvest.outcome, Outcome::Failed);
            QVERIFY(harvest.error.contains(QStringLiteral("options.txt")));
            QVERIFY(h.store->loadSnapshot(QStringLiteral("a")).isEmpty());
        }
        QCOMPARE(Rig::read(a, kOptions), Testing::fixture(QStringLiteral("options-1.21.1.txt")));
#else
        QSKIP("file locks are exercised on Windows");
#endif
    }

    void aFileNobodyWantsIsNotEvenOpened()
    {
#ifdef Q_OS_WIN
        Harness h;
        const Participant a = sampleInstance(h, "a");
        h.share(kIris, "maxShadowRenderDistance", "8");
        h.share(kOptions, "fov", "0.75");
        FileLock lock(Rig::path(a, kIris), true);
        QVERIFY(lock.valid());
        // iris only holds mod settings: with those off it is none of our business that it is locked
        h.config.enabled = Category::Video;
        const Plan quiet = h.plan(a);
        QCOMPARE(quiet.outcome, Outcome::Ok);
        QCOMPARE(keysOf(quiet.changes), QStringList{ "fov" });
        h.config.enabled = Category::Video | Category::ModSettings;
        QCOMPARE(h.plan(a).outcome, Outcome::Failed);
#else
        QSKIP("file locks are exercised on Windows");
#endif
    }

    void aFileLockedAfterPlanningStopsTheApplyBeforeAnythingIsWritten()
    {
#ifdef Q_OS_WIN
        Harness h;
        const Participant a = sampleInstance(h, "a");
        h.share(kOptions, "fov", "0.75");
        h.share(kIris, "maxShadowRenderDistance", "8");
        const Plan plan = h.plan(a);
        QCOMPARE(plan.changes.size(), qsizetype(2));
        const QByteArray optionsBefore = Rig::read(a, kOptions);
        const QByteArray irisBefore = Rig::read(a, kIris);
        {
            FileLock lock(Rig::path(a, kIris), true);
            QVERIFY(lock.valid());
            const ApplyResult result = h.engine->apply(plan);
            QCOMPARE(result.outcome, Outcome::Failed);
            QVERIFY2(result.error.contains(QStringLiteral("iris.properties")), qPrintable(result.error));
        }
        QCOMPARE(Rig::read(a, kOptions), optionsBefore);
        QCOMPARE(Rig::read(a, kIris), irisBefore);
        QVERIFY(h.store->history().isEmpty());
        QVERIFY(!QFileInfo::exists(h.rig.backupRoot()));
#else
        QSKIP("file locks are exercised on Windows");
#endif
    }

    void aFileThatCannotBeWrittenLateRollsEverythingBack()
    {
#ifdef Q_OS_WIN
        Harness h;
        const Participant a = sampleInstance(h, "a");
        h.share(kOptions, "fov", "0.75");
        h.share(kIris, "maxShadowRenderDistance", "8");
        const Plan plan = h.plan(a);
        QCOMPARE(plan.changes.size(), qsizetype(2));
        const QByteArray optionsBefore = Rig::read(a, kOptions);
        const QByteArray irisBefore = Rig::read(a, kIris);
        {
            // readable, so the checks pass, but nothing may replace it: the write of the second file fails
            FileLock lock(Rig::path(a, kIris), false);
            QVERIFY(lock.valid());
            const ApplyResult result = h.engine->apply(plan);
            QCOMPARE(result.outcome, Outcome::Failed);
            QVERIFY2(result.error.contains(QStringLiteral("iris.properties")), qPrintable(result.error));
            QVERIFY(result.historyId.isEmpty());
            QVERIFY(result.applied.isEmpty());
        }
        // options.txt was written first and has been put back, byte for byte
        QCOMPARE(Rig::read(a, kOptions), optionsBefore);
        QCOMPARE(Rig::read(a, kIris), irisBefore);
        QVERIFY(h.store->history().isEmpty());
        QVERIFY(h.store->loadSnapshot(QStringLiteral("a")).isEmpty());
        QCOMPARE(Testing::treeOf(a.gameDir).keys(),
                 (QStringList{ "config/iris.properties", "options.txt", "resourcepacks/A.zip", "servers.dat" }));
        // once the lock is gone the same plan applies
        QCOMPARE(h.sync(a).outcome, Outcome::Ok);
#else
        QSKIP("file locks are exercised on Windows");
#endif
    }

    void aReadOnlyFileNeverEndsUpHalfWritten()
    {
        Harness h;
        const Participant a = sampleInstance(h, "a");
        h.share(kOptions, "fov", "0.75");
        h.share(kIris, "maxShadowRenderDistance", "8");
        const Plan plan = h.plan(a);
        const QByteArray optionsBefore = Rig::read(a, kOptions);
        const QByteArray irisBefore = Rig::read(a, kIris);
        QVERIFY(QFile::setPermissions(Rig::path(a, kIris), QFileDevice::ReadOwner));

        const ApplyResult result = h.engine->apply(plan);
        QFile::setPermissions(Rig::path(a, kIris), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        // either both files took their new value or neither did
        const bool optionsChanged = Rig::read(a, kOptions) != optionsBefore;
        const bool irisChanged = Rig::read(a, kIris) != irisBefore;
        QCOMPARE(optionsChanged, irisChanged);
        QCOMPARE(result.outcome == Outcome::Ok, optionsChanged);
        if (result.outcome != Outcome::Ok)
            QVERIFY(!result.error.isEmpty());
    }

    // ---- history and undo -----------------------------------------------------

    void undoPutsTheBackedUpBytesBack()
    {
        Harness h;
        const Participant a = sampleInstance(h, "a");
        QVERIFY(Rig::write(a, kSodium, Testing::fixture(QStringLiteral("sodium-options-0.6.json"))));
        const QMap<QString, QByteArray> before = Testing::treeOf(a.gameDir);
        for (const Sample& s : samples())
            h.share(s.file, s.key, s.shared);
        h.share(kSodium, "quality.weather_quality", "\"FAST\"");
        h.share(kServers, "*", "hash", "src");
        QVERIFY(writeFile(h.store->blobPath(kServers), "x\ny\n"));

        const ApplyResult applied = h.sync(a);
        QCOMPARE(applied.outcome, Outcome::Ok);
        QCOMPARE(applied.applied.size(), qsizetype(10));
        QVERIFY(Testing::treeOf(a.gameDir) != before);

        const UndoResult undone = h.engine->undo(applied.historyId);
        QCOMPARE(undone.outcome, Outcome::Ok);
        QVERIFY(undone.error.isEmpty());
        QCOMPARE(undone.restoredFiles.size(), qsizetype(4));
        // every byte of every file, and no stray extra file
        QCOMPARE(Testing::treeOf(a.gameDir), before);
        QVERIFY(h.store->history().first().undone);
    }

    void undoOfASyncThatCreatedAFileRemovesIt()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kServers, "*", "hash", "src");
        QVERIFY(writeFile(h.store->blobPath(kServers), "x\ny\n"));
        const ApplyResult applied = h.sync(a);
        QCOMPARE(applied.outcome, Outcome::Ok);
        QCOMPARE(Rig::read(a, kServers), QByteArray("x\ny\n"));
        QVERIFY(!h.store->history().first().files.first().existedBefore);
        QVERIFY(!QFileInfo::exists(QDir(applied.backupDir).filePath(kServers)));

        QCOMPARE(h.engine->undo(applied.historyId).outcome, Outcome::Ok);
        QVERIFY(!Rig::exists(a, kServers));
    }

    // The game writes options.txt with every session, so this is what an undo usually meets.
    void undoAfterTheGameHasSavedPutsBackOnlyWhatTheSyncWrote()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const QByteArray original = Rig::read(a, kOptions);
        h.share(kOptions, "fov", "0.75");
        h.share(kOptions, "gamma", "0.75");
        const ApplyResult applied = h.sync(a);
        QCOMPARE(applied.outcome, Outcome::Ok);

        // one setting the sync never touched, and one of its own changed again
        QByteArray played = Testing::setLine(Rig::read(a, kOptions), "guiScale", "2");
        played = Testing::setLine(played, "gamma", "0.33");
        QVERIFY(Rig::write(a, kOptions, played));
        const UndoResult undone = h.engine->undo(applied.historyId);
        QCOMPARE(undone.outcome, Outcome::Ok);
        QCOMPARE(keysOf(undone.undone), QStringList{ "fov" });
        QCOMPARE(keysOf(undone.kept), QStringList{ "gamma" });
        QCOMPARE(Rig::read(a, kOptions), Testing::setLine(played, "fov", "0.5"));
        QVERIFY(Rig::read(a, kOptions) != original);
        QVERIFY(h.store->history().first().undone);

        // what the player changed is still his change, and what the undo wrote is not
        h.clock.advance(60);
        QCOMPARE(keysOf(h.engine->harvest(a).stored), (QStringList{ "gamma", "guiScale" }));
    }

    void undoWithNothingLeftToPutBackIsDoneAndWritesNothing()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        const ApplyResult applied = h.sync(a);
        const QByteArray played = Testing::setLine(Rig::read(a, kOptions), "fov", "0.9");
        QVERIFY(Rig::write(a, kOptions, played));
        const UndoResult undone = h.engine->undo(applied.historyId);
        QCOMPARE(undone.outcome, Outcome::Ok);
        QVERIFY(undone.undone.isEmpty());
        QCOMPARE(keysOf(undone.kept), QStringList{ "fov" });
        QCOMPARE(Rig::read(a, kOptions), played);
        QVERIFY(h.store->history().first().undone);
    }

    void undoRefusesAServerListThatChangedSinceUnlessForced()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const QByteArray original = "x\n";
        QVERIFY(Rig::write(a, kServers, original));
        h.share(kServers, "*", "hash", "src");
        QVERIFY(writeFile(h.store->blobPath(kServers), "x\ny\n"));
        const ApplyResult applied = h.sync(a);
        QCOMPARE(applied.outcome, Outcome::Ok);

        const QByteArray played = "x\ny\nmine\n";
        QVERIFY(Rig::write(a, kServers, played));
        const UndoResult refused = h.engine->undo(applied.historyId);
        QCOMPARE(refused.outcome, Outcome::Conflict);
        QVERIFY(refused.error.contains(QStringLiteral("servers.dat")));
        QVERIFY(refused.restoredFiles.isEmpty());
        QCOMPARE(Rig::read(a, kServers), played);
        QVERIFY(!h.store->history().first().undone);

        const UndoResult forced = h.engine->undo(applied.historyId, true);
        QCOMPARE(forced.outcome, Outcome::Ok);
        QCOMPARE(Rig::read(a, kServers), original);
    }

    void undoOnlyWorksOnceAndOnlyForRealEntries()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        const ApplyResult applied = h.sync(a);
        QCOMPARE(h.engine->undo(applied.historyId).outcome, Outcome::Ok);
        const UndoResult again = h.engine->undo(applied.historyId);
        QCOMPARE(again.outcome, Outcome::Failed);
        QVERIFY(!again.error.isEmpty());
        const UndoResult unknown = h.engine->undo(QStringLiteral("no-such-entry"));
        QCOMPARE(unknown.outcome, Outcome::Failed);
        QVERIFY(!unknown.error.isEmpty());
    }

    void undoWithoutItsBackupChangesNothing()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        const ApplyResult applied = h.sync(a);
        const QByteArray now = Rig::read(a, kOptions);
        QVERIFY(QDir(applied.backupDir).removeRecursively());
        const UndoResult result = h.engine->undo(applied.historyId);
        QCOMPARE(result.outcome, Outcome::Failed);
        QVERIFY(result.error.contains(QStringLiteral("backup")));
        QCOMPARE(Rig::read(a, kOptions), now);
        QVERIFY(!h.store->history().first().undone);
    }

    void anUndoDoesNotLookLikeThePlayersOwnEditAtTheNextHarvest()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.baseline(a);
        h.share(kOptions, "fov", "0.75", "other");
        const ApplyResult applied = h.sync(a);
        QCOMPARE(applied.outcome, Outcome::Ok);
        QCOMPARE(h.engine->undo(applied.historyId).outcome, Outcome::Ok);
        QCOMPARE(Testing::valueOf(Rig::read(a, kOptions), QStringLiteral("fov")), QStringLiteral("0.5"));
        h.clock.advance(60);
        const HarvestResult harvest = h.engine->harvest(a);
        QCOMPARE(harvest.outcome, Outcome::Ok);
        QVERIFY(harvest.stored.isEmpty());
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.75"));
    }

    void historyKeepsTheNewestNAndPrunesTheBackupsOfTheRest()
    {
        Harness h;
        h.config.historyLimit = 3;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        QStringList ids;
        QStringList dirs;
        for (int i = 1; i <= 5; ++i) {
            h.clock.advance(60);
            h.share(kOptions, "fov", QStringLiteral("0.%1").arg(i), "src");
            const ApplyResult result = h.sync(a);
            QCOMPARE(result.outcome, Outcome::Ok);
            ids.append(result.historyId);
            dirs.append(result.backupDir);
        }
        QCOMPARE(h.store->history().size(), qsizetype(3));
        QStringList kept;
        for (const HistoryEntry& entry : h.store->history())
            kept.append(entry.id);
        QCOMPARE(kept, ids.mid(2));
        // the newest three backups are there, the two oldest are gone
        for (int i = 0; i < 5; ++i)
            QCOMPARE(QFileInfo(dirs.at(i)).isDir(), i >= 2);
        QCOMPARE(QDir(h.rig.backupRoot()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), qsizetype(3));

        // the file on disk agrees
        SyncStore reread(h.rig.storeDir());
        reread.load();
        QCOMPARE(reread.history().size(), qsizetype(3));

        // an undo still works for the oldest one left
        QCOMPARE(h.engine->undo(ids.at(2), true).outcome, Outcome::Ok);
        QCOMPARE(h.engine->undo(ids.at(1)).outcome, Outcome::Failed);
    }

    void theDefaultHistoryIsTwentyAndNeverLessThanOne()
    {
        QCOMPARE(Config().historyLimit, 20);
        Harness h;
        h.config.historyLimit = 0;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        for (int i = 1; i <= 3; ++i) {
            h.clock.advance(60);
            h.share(kOptions, "fov", QStringLiteral("0.%1").arg(i));
            QCOMPARE(h.sync(a).outcome, Outcome::Ok);
        }
        QCOMPARE(h.store->history().size(), qsizetype(1));
        QVERIFY(QFileInfo(h.store->history().first().backupDir).isDir());
    }

    void twentyAppliesAreKeptByDefault()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        for (int i = 1; i <= 22; ++i) {
            h.clock.advance(60);
            h.share(kOptions, "renderDistance", QString::number(i + 1), "src");
            QCOMPARE(h.sync(a).outcome, Outcome::Ok);
        }
        QCOMPARE(h.store->history().size(), qsizetype(20));
        QCOMPARE(QDir(h.rig.backupRoot()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), qsizetype(20));
    }

    void shrinkingTheLimitPrunesOnRequest()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        for (int i = 1; i <= 4; ++i) {
            h.clock.advance(60);
            h.share(kOptions, "fov", QStringLiteral("0.%1").arg(i));
            QCOMPARE(h.sync(a).outcome, Outcome::Ok);
        }
        QCOMPARE(h.store->history().size(), qsizetype(4));
        h.config.historyLimit = 2;
        h.engine->pruneHistory();
        QCOMPARE(h.store->history().size(), qsizetype(2));
        QCOMPARE(QDir(h.rig.backupRoot()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), qsizetype(2));
        SyncStore reread(h.rig.storeDir());
        reread.load();
        QCOMPARE(reread.history().size(), qsizetype(2));
    }

    void pruningNeverDeletesAnythingOutsideTheBackupRoot()
    {
        Harness h;
        h.config.historyLimit = 1;
        const QString outside = h.rig.dir.filePath(QStringLiteral("precious"));
        QVERIFY(writeFile(QDir(outside).filePath(QStringLiteral("keep.txt")), "do not delete"));
        QVERIFY(QDir().mkpath(h.rig.backupRoot()));
        QVERIFY(writeFile(h.rig.backupRoot() + QStringLiteral("-sibling/keep.txt"), "do not delete either"));

        // a history file that was edited, or written by a launcher with another backup root
        HistoryEntry planted;
        planted.id = QStringLiteral("planted");
        planted.when = QDateTime(QDate(2001, 1, 1), QTime(0, 0), QTimeZone::UTC);
        planted.backupDir = outside;
        HistoryEntry sibling = planted;
        sibling.id = QStringLiteral("sibling");
        sibling.backupDir = h.rig.backupRoot() + QStringLiteral("-sibling");
        HistoryEntry parent = planted;
        parent.id = QStringLiteral("parent");
        parent.backupDir = h.rig.backupRoot();
        h.store->history().append(planted);
        h.store->history().append(sibling);
        h.store->history().append(parent);

        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75");
        QCOMPARE(h.sync(a).outcome, Outcome::Ok);
        QCOMPARE(h.store->history().size(), qsizetype(1));
        QVERIFY(QFileInfo::exists(QDir(outside).filePath(QStringLiteral("keep.txt"))));
        QVERIFY(QFileInfo::exists(h.rig.backupRoot() + QStringLiteral("-sibling/keep.txt")));
        // and the real backup that was just made is still there
        QVERIFY(QFileInfo(h.store->history().first().backupDir).isDir());
    }

    // ---- harvest ---------------------------------------------------------------

    void theFirstHarvestOfAnInstanceOnlyTakesNote()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const HarvestResult first = h.engine->harvest(a);
        QCOMPARE(first.outcome, Outcome::Ok);
        QVERIFY(first.stored.isEmpty());
        QCOMPARE(first.notStored.size(), qsizetype(1));
        QCOMPARE(first.notStored.first().reason, SkipReason::NoBaseline);
        QVERIFY(h.store->valuesFor(kOptions).isEmpty());
        QVERIFY(!h.store->loadSnapshot(QStringLiteral("a")).isEmpty());

        // from here on, what the player changes counts
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        h.clock.advance(60);
        const HarvestResult second = h.engine->harvest(a);
        QCOMPARE(second.outcome, Outcome::Ok);
        QCOMPARE(second.stored.size(), qsizetype(1));
        QVERIFY(second.notStored.isEmpty());
        QCOMPARE(second.stored.first().key, QStringLiteral("fov"));
    }

    void harvestMovesChangedValuesOfEnabledCategoriesIntoTheStore()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1-modded.txt");
        h.baseline(a);
        QByteArray played = Rig::read(a, kOptions);
        played = Testing::setLine(played, "fov", "0.9");
        played = Testing::setLine(played, "key_key.jump", "key.keyboard.right.control");
        played = Testing::setLine(played, "soundCategory_master", "0.1");
        played = Testing::setLine(played, "lastServer", "play.example.org:25565");  // denied
        played = Testing::setLine(played, "tutorialStep", "none");                  // denied
        played = Testing::setLine(played, "toggleCrawl", "true");                   // unknown
        QVERIFY(Rig::write(a, kOptions, played));
        h.config.enabled = allCategories() & ~Categories(Category::Audio);
        h.clock.advance(120);

        const HarvestResult result = h.engine->harvest(a);
        QCOMPARE(result.outcome, Outcome::Ok);
        QCOMPARE(keysOf(result.stored), (QStringList{ "fov", "key_key.jump" }));
        QVERIFY(result.notStored.isEmpty());

        const StoredValue* fov = h.store->find(kOptions, QStringLiteral("fov"));
        QVERIFY(fov);
        QCOMPARE(fov->value, QStringLiteral("0.9"));
        QCOMPARE(fov->sourceId, QStringLiteral("a"));
        QCOMPARE(fov->sourceName, QStringLiteral("a (name)"));
        QCOMPARE(fov->sourceVersion, QStringLiteral("1.21.1"));
        QCOMPARE(fov->updatedAt, h.clock.now);
        for (const Change& change : result.stored) {
            if (change.key != QStringLiteral("fov"))
                continue;
            QCOMPARE(change.from, QString());  // the store had nothing before
            QCOMPARE(change.to, QStringLiteral("0.9"));
            QCOMPARE(change.category, Category::Video);
            QCOMPARE(change.file, kOptions);
        }

        QVERIFY(h.store->find(kOptions, QStringLiteral("soundCategory_master")) == nullptr);  // that category is off
        QVERIFY(h.store->find(kOptions, QStringLiteral("lastServer")) == nullptr);
        QVERIFY(h.store->find(kOptions, QStringLiteral("tutorialStep")) == nullptr);
        QVERIFY(h.store->find(kOptions, QStringLiteral("toggleCrawl")) == nullptr);
        QVERIFY(h.store->find(kOptions, QStringLiteral("version")) == nullptr);
        QCOMPARE(h.store->valuesFor(kOptions).size(), qsizetype(2));

        // and it is on disk
        SyncStore reread(h.rig.storeDir());
        reread.load();
        QCOMPARE(reread.valuesFor(kOptions).size(), qsizetype(2));
    }

    void everyCategoryCanBeHarvestedOnItsOwn_data()
    {
        QTest::addColumn<int>("category");
        for (const Category category : categoryOrder())
            QTest::newRow(qPrintable(categoryId(category))) << int(category);
    }
    void everyCategoryCanBeHarvestedOnItsOwn()
    {
        QFETCH(int, category);
        const Category only = Category(category);
        Harness h;
        const Participant a = sampleInstance(h, "a");
        h.baseline(a);
        // the player changes one value in every category
        for (const Sample& s : samples()) {
            const QByteArray bytes = Rig::read(a, s.file);
            QVERIFY(Rig::write(a, s.file, Testing::setLine(bytes, s.key.toUtf8(), s.shared.toUtf8(), s.file == kIris ? '=' : ':')));
        }
        QVERIFY(Rig::write(a, kServers, "x\nz\n"));
        h.clock.advance(60);

        h.config.enabled = only;
        const HarvestResult alone = h.engine->harvest(a);
        QCOMPARE(alone.outcome, Outcome::Ok);
        QCOMPARE(alone.stored.size(), qsizetype(1));
        QCOMPARE(alone.stored.first().category, only);

        // the others were changed too, and are still waiting: switching them on later does not find them as edits
        // (the baseline moved on), so a second, fully enabled harvest must find nothing new
        h.config.enabled = allCategories();
        QVERIFY(h.engine->harvest(a).stored.isEmpty());
    }

    void aKindSwitchedOnLaterStartsFromWhatOneInstanceHas()
    {
        Harness h;
        const Participant a = sampleInstance(h, "a");
        const Participant b = sampleInstance(h, "b");
        h.config.enabled = Category::Controls;
        h.baseline(a);
        h.baseline(b);
        h.share(kOptions, "fov", "0.9", "old");
        h.share(kOptions, "key_key.jump", "key.keyboard.x", "old");
        // what the player changed while the kind was off, and a key bind nobody has collected yet
        QByteArray played = Testing::setLine(Rig::read(a, kOptions), "fov", "0.25");
        played = Testing::setLine(played, "key_key.sneak", "key.keyboard.y");
        QVERIFY(Rig::write(a, kOptions, played));
        h.clock.advance(60);

        QVERIFY(h.engine->dropShared(Category::Video));
        QVERIFY(!h.store->find(kOptions, QStringLiteral("fov")));
        QCOMPARE(h.store->find(kOptions, QStringLiteral("key_key.jump"))->value, QStringLiteral("key.keyboard.x"));

        const HarvestResult given = h.engine->share(a, Category::Video);
        QCOMPARE(given.outcome, Outcome::Ok);
        QVERIFY(!given.stored.isEmpty());
        for (const Change& change : given.stored)
            QCOMPARE(change.category, Category::Video);
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.25"));
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->sourceId, QStringLiteral("a"));
        // what is shared already stays, so asking twice changes nothing
        QVERIFY(h.engine->share(b, Category::Video).stored.isEmpty());

        h.config.enabled = Category::Controls | Category::Video;
        const HarvestResult rest = h.engine->harvest(a);
        QCOMPARE(keysOf(rest.stored), QStringList{ "key_key.sneak" });
        QCOMPARE(findChange(h.plan(b), QStringLiteral("fov"))->to, QStringLiteral("0.25"));
        // held back, it is collected and not copied
        h.config.heldBack = Category::Video;
        QVERIFY(!findChange(h.plan(b), QStringLiteral("fov")));
        QVERIFY(findChange(h.plan(b), QStringLiteral("key_key.sneak")));
    }

    void aChangeThatNoLongerDiffersFromTheStoreIsNotStoredAgain()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.baseline(a);
        h.share(kOptions, "fov", "0.9", "other");
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        h.clock.advance(60);
        const HarvestResult result = h.engine->harvest(a);
        QVERIFY(result.stored.isEmpty());
        // the original source keeps the credit
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->sourceId, QStringLiteral("other"));
    }

    void harvestThenApplyAcrossTwoInstances()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = h.inst("b", "1.21.1", "options-1.21.1-modded.txt");
        h.baseline(a);
        h.baseline(b);
        const QByteArray bBefore = Rig::read(b, kOptions);

        // the player changes things in A and quits
        QByteArray played = Rig::read(a, kOptions);
        played = Testing::setLine(played, "fov", "0.9");
        played = Testing::setLine(played, "key_key.jump", "key.keyboard.right.control");
        played = Testing::setLine(played, "lang", "de_de");
        QVERIFY(Rig::write(a, kOptions, played));
        h.clock.advance(300);
        const HarvestResult harvested = h.engine->harvest(a);
        QCOMPARE(keysOf(harvested.stored), (QStringList{ "fov", "key_key.jump", "lang" }));

        // B starts: it takes exactly those three over
        h.clock.advance(300);
        const Plan plan = h.plan(b);
        QCOMPARE(keysOf(plan.changes), (QStringList{ "fov", "key_key.jump", "lang" }));
        const ApplyResult applied = h.engine->apply(plan);
        QCOMPARE(applied.outcome, Outcome::Ok);
        QByteArray expected = Testing::setLine(bBefore, "fov", "0.9");
        expected = Testing::setLine(expected, "key_key.jump", "key.keyboard.right.control");
        expected = Testing::setLine(expected, "lang", "de_de");
        QCOMPARE(Rig::read(b, kOptions), expected);

        // B did nothing of its own, so quitting it takes nothing back
        h.clock.advance(300);
        QVERIFY(h.engine->harvest(b).stored.isEmpty());
        QVERIFY(h.plan(b).isEmpty());
        QVERIFY(h.plan(a).isEmpty());
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->sourceId, QStringLiteral("a"));
    }

    void aStaleInstanceNeverOverwritesNewerSharedValues()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const Participant stale = h.inst("stale", "1.21.1", "options-1.21.1-modded.txt");
        h.baseline(a);
        h.baseline(stale);  // stale has fov 0.25, and that is what was applied to it

        // A moves on and shares a new value
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        h.clock.advance(3600);
        QCOMPARE(h.engine->harvest(a).stored.size(), qsizetype(1));
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.9"));

        // days later the stale instance is played without having been synced first, and nothing is changed in it
        h.clock.advance(86400 * 3);
        const HarvestResult result = h.engine->harvest(stale);
        QCOMPARE(result.outcome, Outcome::Ok);
        QVERIFY2(result.stored.isEmpty(), qPrintable(keysOf(result.stored).join(QLatin1Char(','))));
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.9"));
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->sourceId, QStringLiteral("a"));
        // and it will get the new value at its next launch
        QCOMPARE(findChange(h.plan(stale), QStringLiteral("fov"))->to, QStringLiteral("0.9"));
    }

    void lastPlayedWinsBetweenInstances()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = h.inst("b", "1.21.1", "options-1.21.1-modded.txt");
        h.baseline(a);
        h.baseline(b);

        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        h.clock.advance(100);
        h.engine->harvest(a);
        QCOMPARE(h.sync(b).outcome, Outcome::Ok);
        QCOMPARE(Testing::valueOf(Rig::read(b, kOptions), QStringLiteral("fov")), QStringLiteral("0.9"));

        // now B is played and changed, and it was played last
        QVERIFY(Rig::write(b, kOptions, Testing::setLine(Rig::read(b, kOptions), "fov", "0.1")));
        h.clock.advance(100);
        h.engine->harvest(b);
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.1"));
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->sourceId, QStringLiteral("b"));
        QCOMPARE(h.sync(a).outcome, Outcome::Ok);
        QCOMPARE(Testing::valueOf(Rig::read(a, kOptions), QStringLiteral("fov")), QStringLiteral("0.1"));
    }

    void anOlderSessionIsNotAllowedToBeatANewerSharedValue()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = h.inst("b", "1.21.1", "options-1.21.1-modded.txt");
        h.baseline(a);
        h.baseline(b);
        // B was played at 12:10 and its fov changed, but nobody harvested it
        QVERIFY(Rig::write(b, kOptions, Testing::setLine(Rig::read(b, kOptions), "fov", "0.1")));
        const QDateTime bPlayed = h.clock.now.addSecs(600);
        // A was played later, at 12:30, and harvested properly
        h.clock.advance(1800);
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        QCOMPARE(h.engine->harvest(a).stored.size(), qsizetype(1));

        // catching up on B afterwards: its change is older than the shared value, so the shared value stays
        h.clock.advance(1800);
        const HarvestResult result = h.engine->harvest(b, bPlayed);
        QVERIFY(result.stored.isEmpty());
        QCOMPARE(result.notStored.size(), qsizetype(1));
        QCOMPARE(result.notStored.first().reason, SkipReason::StoreNewer);
        QCOMPARE(result.notStored.first().key, QStringLiteral("fov"));
        QCOMPARE(result.notStored.first().storeValue, QStringLiteral("0.9"));
        QCOMPARE(result.notStored.first().currentValue, QStringLiteral("0.1"));
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.9"));
    }

    void aNewerSessionDoesBeatAnOlderSharedValueAndTheFutureIsClamped()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = h.inst("b", "1.21.1", "options-1.21.1-modded.txt");
        h.baseline(a);
        h.baseline(b);
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        h.clock.advance(60);
        h.engine->harvest(a);
        const QDateTime sharedAt = h.clock.now;

        QVERIFY(Rig::write(b, kOptions, Testing::setLine(Rig::read(b, kOptions), "fov", "0.1")));
        h.clock.advance(3600);
        // a time stamp from a clock that was wrong: it counts as now, not as the year 2099
        const QDateTime bogus = QDateTime(QDate(2099, 1, 1), QTime(0, 0), QTimeZone::UTC);
        const HarvestResult result = h.engine->harvest(b, bogus);
        QCOMPARE(result.stored.size(), qsizetype(1));
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->updatedAt, h.clock.now);
        QVERIFY(h.store->find(kOptions, QStringLiteral("fov"))->updatedAt > sharedAt);
    }

    void aFixedSourceIsCopiedToEveryoneElseAndNobodyElseIsHarvested()
    {
        Harness h;
        h.config.policy = ConflictPolicy::FixedSource;
        h.config.fixedSourceId = QStringLiteral("main");
        const Participant main = h.inst("main", "1.21.1", "options-1.21.1.txt");
        const Participant other = h.inst("other", "1.21.1", "options-1.21.1-modded.txt");
        h.baseline(other);

        // somebody else playing and changing things counts for nothing
        QVERIFY(Rig::write(other, kOptions, Testing::setLine(Rig::read(other, kOptions), "gamma", "0.99")));
        const HarvestResult ignored = h.engine->harvest(other);
        QCOMPARE(ignored.outcome, Outcome::FixedSourceOnly);
        QVERIFY(ignored.stored.isEmpty());
        QVERIFY(h.store->valuesFor(kOptions).isEmpty());

        // the chosen instance gives everything it has, changed or not, even the first time
        h.clock.advance(60);
        const HarvestResult mine = h.engine->harvest(main);
        QCOMPARE(mine.outcome, Outcome::Ok);
        QVERIFY(mine.stored.size() > 50);
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.5"));
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->sourceId, QStringLiteral("main"));

        // the chosen instance itself is never written to
        QCOMPARE(h.plan(main).outcome, Outcome::FixedSourceOnly);
        QCOMPARE(h.engine->apply(h.plan(main)).outcome, Outcome::FixedSourceOnly);

        // the others become copies of it
        const Plan plan = h.plan(other);
        QCOMPARE(plan.outcome, Outcome::Ok);
        QVERIFY(findChange(plan, QStringLiteral("fov")));
        QCOMPARE(findChange(plan, QStringLiteral("fov"))->to, QStringLiteral("0.5"));
        QVERIFY(findChange(plan, QStringLiteral("gamma")));  // its own edit is overwritten, that is the point
        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);
        QVERIFY(h.plan(other).isEmpty());

        // when the chosen instance changes something it is passed on
        h.clock.advance(60);
        QVERIFY(Rig::write(main, kOptions, Testing::setLine(Rig::read(main, kOptions), "fov", "0.9")));
        const HarvestResult again = h.engine->harvest(main);
        QCOMPARE(keysOf(again.stored), QStringList{ "fov" });
        QCOMPARE(findChange(h.plan(other), QStringLiteral("fov"))->to, QStringLiteral("0.9"));
    }

    void underAFixedSourceValuesLeftByOtherInstancesAreIgnored()
    {
        Harness h;
        const Participant other = h.inst("other", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.9", "someone");
        h.share(kOptions, "lang", "de_de", "main");
        QCOMPARE(h.plan(other).changes.size(), qsizetype(2));  // last played wins: both count
        h.config.policy = ConflictPolicy::FixedSource;
        h.config.fixedSourceId = QStringLiteral("main");
        QCOMPARE(keysOf(h.plan(other).changes), QStringList{ "lang" });
        // a fixed source that was never named gives nobody anything
        h.config.fixedSourceId.clear();
        QVERIFY(h.plan(other).isEmpty());
        QCOMPARE(h.engine->harvest(other).outcome, Outcome::FixedSourceOnly);
    }

    void anInstanceThatSitsOutStartsOverWhenItRejoins()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = h.inst("b", "1.21.1", "options-1.21.1-modded.txt");
        h.baseline(a);
        h.baseline(b);

        // weeks of play while opted out: its own business
        h.config.optedOut.insert(QStringLiteral("a"));
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        h.clock.advance(3600);
        QCOMPARE(h.engine->harvest(a).outcome, Outcome::OptedOut);
        QVERIFY(h.store->loadSnapshot(QStringLiteral("a")).isEmpty());

        // back in: the old values are a starting point, not a pile of fresh changes
        h.config.optedOut.clear();
        h.clock.advance(3600);
        const HarvestResult back = h.engine->harvest(a);
        QCOMPARE(back.outcome, Outcome::Ok);
        QVERIFY(back.stored.isEmpty());
        QCOMPARE(back.notStored.first().reason, SkipReason::NoBaseline);
        QVERIFY(h.store->valuesFor(kOptions).isEmpty());
        QCOMPARE(Testing::valueOf(Rig::read(a, kOptions), QStringLiteral("fov")), QStringLiteral("0.9"));
        // and from here on its changes count again
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.7")));
        h.clock.advance(60);
        QCOMPARE(keysOf(h.engine->harvest(a).stored), QStringList{ "fov" });
    }

    void aPlayedInstanceThatWasNotTheFixedSourceStartsOverWhenThePolicyChangesBack()
    {
        Harness h;
        h.config.policy = ConflictPolicy::FixedSource;
        h.config.fixedSourceId = QStringLiteral("main");
        const Participant other = h.inst("other", "1.21.1", "options-1.21.1-modded.txt");
        h.baseline(other);
        QVERIFY(Rig::write(other, kOptions, Testing::setLine(Rig::read(other, kOptions), "fov", "0.9")));
        QCOMPARE(h.engine->harvest(other).outcome, Outcome::FixedSourceOnly);

        h.config.policy = ConflictPolicy::LastPlayedWins;
        h.clock.advance(60);
        const HarvestResult result = h.engine->harvest(other);
        QVERIFY(result.stored.isEmpty());
        QVERIFY(h.store->valuesFor(kOptions).isEmpty());
    }

    void theCategoriesOfAnInstanceAlsoLimitWhatItHarvests()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.baseline(a);
        QByteArray played = Testing::setLine(Rig::read(a, kOptions), "fov", "0.9");
        played = Testing::setLine(played, "lang", "de_de");
        QVERIFY(Rig::write(a, kOptions, played));
        h.config.categoryOptOuts.insert(QStringLiteral("a"), Category::Video);
        h.clock.advance(60);
        QCOMPARE(keysOf(h.engine->harvest(a).stored), QStringList{ "lang" });
    }

    void harvestReadsTheLastOfDuplicateKeysAndStoresPackListsAsTheyAre()
    {
        Harness h;
        const Participant a = h.rig.instance("a", "1.21.1");
        QVERIFY(Rig::write(a, kOptions, "version:3955\r\nfov:0.1\r\nresourcePacks:[]\r\nfov:0.5\r\n"));
        h.baseline(a);
        QVERIFY(Rig::write(a, kOptions, "version:3955\r\nfov:0.1\r\nresourcePacks:[\"vanilla\",\"file/A.zip\"]\r\nfov:0.7\r\n"));
        h.clock.advance(60);
        const HarvestResult result = h.engine->harvest(a);
        QCOMPARE(keysOf(result.stored), (QStringList{ "fov", "resourcePacks" }));
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.7"));
        QCOMPARE(h.store->find(kOptions, QStringLiteral("resourcePacks"))->value, QStringLiteral("[\"vanilla\",\"file/A.zip\"]"));
    }

    void harvestSeesModFilesToo()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(a, kIris, Testing::fixture(QStringLiteral("iris.properties"))));
        QVERIFY(Rig::write(a, kSodium, Testing::fixture(QStringLiteral("sodium-options-0.6.json"))));
        h.baseline(a);
        QVERIFY(Rig::write(a, kIris, Testing::setLine(Rig::read(a, kIris), "maxShadowRenderDistance", "20", '=')));
        QByteArray sodium = Rig::read(a, kSodium);
        sodium.replace("\"weather_quality\": \"FANCY\"", "\"weather_quality\": \"FAST\"");
        QVERIFY(Rig::write(a, kSodium, sodium));
        h.clock.advance(60);
        const HarvestResult result = h.engine->harvest(a);
        QCOMPARE(keysOf(result.stored), (QStringList{ "maxShadowRenderDistance", "quality.weather_quality" }));
        QCOMPARE(h.store->find(kSodium, QStringLiteral("quality.weather_quality"))->value, QStringLiteral("\"FAST\""));
        QCOMPARE(h.store->find(kIris, QStringLiteral("maxShadowRenderDistance"))->value, QStringLiteral("20"));
    }

    // ---- server list ------------------------------------------------------------

    void theServerListIsCopiedAsAWholeFileAndMergedByTheLaunchersHook()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const Participant b = h.inst("b", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(a, kServers, "alpha\nbeta\n"));
        QVERIFY(Rig::write(b, kServers, "beta\ngamma\n"));
        h.baseline(a);
        h.baseline(b);

        // A gains a server
        QVERIFY(Rig::write(a, kServers, "alpha\nbeta\ndelta\n"));
        h.clock.advance(60);
        const HarvestResult harvested = h.engine->harvest(a);
        QCOMPARE(harvested.stored.size(), qsizetype(1));
        QCOMPARE(harvested.stored.first().file, kServers);
        QVERIFY(harvested.stored.first().key.isEmpty());
        QCOMPARE(harvested.stored.first().category, Category::ServerList);
        QCOMPARE(readFile(h.store->blobPath(kServers)), QByteArray("alpha\nbeta\ndelta\n"));
        QCOMPARE(h.store->find(kServers, QStringLiteral("*"))->sourceId, QStringLiteral("a"));

        // B is told how many it would learn, and the hook does the adding
        h.clock.advance(60);
        const Plan plan = h.plan(b);
        QCOMPARE(plan.changes.size(), qsizetype(1));
        QCOMPARE(plan.changes.first().file, kServers);
        QCOMPARE(plan.changes.first().additions, 2);  // alpha and delta
        QCOMPARE(plan.changes.first().category, Category::ServerList);
        QCOMPARE(plan.changes.first().from, QString::fromLatin1(sha1(QByteArray("beta\ngamma\n")).toHex()));
        const ApplyResult applied = h.engine->apply(plan);
        QCOMPARE(applied.outcome, Outcome::Ok);
        QCOMPARE(h.merger.mergeCalls, 1);
        QCOMPARE(Rig::read(b, kServers), QByteArray("beta\ngamma\nalpha\ndelta\n"));
        QCOMPARE(readFile(QDir(applied.backupDir).filePath(kServers)), QByteArray("beta\ngamma\n"));

        // nothing left to bring in; the instance that gave the list has nothing to learn
        QVERIFY(h.plan(b).isEmpty());
        QVERIFY(h.plan(a).isEmpty());
        // B did not edit its list, merging is not a change of its own
        QVERIFY(h.engine->harvest(b).stored.isEmpty());

        QCOMPARE(h.engine->undo(applied.historyId).outcome, Outcome::Ok);
        QCOMPARE(Rig::read(b, kServers), QByteArray("beta\ngamma\n"));
    }

    void withoutAMergeHookTheServerListIsLeftAloneWithAReason()
    {
        Harness h;
        h.env.merger = nullptr;
        const Participant b = h.inst("b", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(b, kServers, "beta\n"));
        h.share(kServers, "*", "hash", "a");
        QVERIFY(writeFile(h.store->blobPath(kServers), "alpha\n"));
        h.share(kOptions, "fov", "0.75");
        const Plan plan = h.plan(b);
        QCOMPARE(plan.changes.size(), qsizetype(1));  // the rest works fine
        QCOMPARE(plan.skipped.size(), qsizetype(1));
        QCOMPARE(plan.skipped.first().reason, SkipReason::NoMergeHook);
        QCOMPARE(plan.skipped.first().category, Category::ServerList);
        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);
        QCOMPARE(Rig::read(b, kServers), QByteArray("beta\n"));
    }

    void aServerListCopyThatIsGoneFromTheStoreIsNothingToMerge()
    {
        Harness h;
        const Participant b = h.inst("b", "1.21.1", "options-1.21.1.txt");
        h.share(kServers, "*", "hash", "a");
        QVERIFY(h.plan(b).isEmpty());
        QVERIFY(writeFile(h.store->blobPath(kServers), "alpha\n"));
        QCOMPARE(h.plan(b).changes.size(), qsizetype(1));
        QVERIFY(QFile::remove(h.store->blobPath(kServers)));
        QVERIFY(h.plan(b).isEmpty());
    }

    void aServerListTheHookCannotReadIsSkippedWithAReason()
    {
        Harness h;
        const Participant b = h.inst("b", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(b, kServers, "beta\n"));
        h.share(kServers, "*", "hash", "a");
        QVERIFY(writeFile(h.store->blobPath(kServers), "alpha\n"));
        h.merger.unreadable = true;
        const Plan plan = h.plan(b);
        QVERIFY(plan.changes.isEmpty());
        QCOMPARE(plan.skipped.size(), qsizetype(1));
        QCOMPARE(plan.skipped.first().reason, SkipReason::FileUnparseable);
        QCOMPARE(plan.skipped.first().category, Category::ServerList);
        QCOMPARE(h.engine->apply(plan).outcome, Outcome::Ok);
        QCOMPARE(Rig::read(b, kServers), QByteArray("beta\n"));
    }

    void aFailedMergeRollsEverythingBack()
    {
        Harness h;
        const Participant b = h.inst("b", "1.21.1", "options-1.21.1.txt");
        QVERIFY(Rig::write(b, kServers, "beta\n"));
        h.share(kServers, "*", "hash", "a");
        QVERIFY(writeFile(h.store->blobPath(kServers), "alpha\n"));
        h.share(kOptions, "fov", "0.75");
        const Plan plan = h.plan(b);
        QCOMPARE(plan.changes.size(), qsizetype(2));  // options.txt first, then the list
        h.merger.failMerge = true;
        const ApplyResult result = h.engine->apply(plan);
        QCOMPARE(result.outcome, Outcome::Failed);
        QVERIFY2(result.error.contains(QStringLiteral("failed on purpose")), qPrintable(result.error));
        QCOMPARE(Rig::read(b, kOptions), Testing::fixture(QStringLiteral("options-1.21.1.txt")));
        QCOMPARE(Rig::read(b, kServers), QByteArray("beta\n"));
        QVERIFY(h.store->history().isEmpty());
    }

    // ---- what happens to an instance -------------------------------------------------

    // The folder was deleted and a new instance took its name: what the game writes on its first start is nobody's choice.
    void aBaselineIsNotUsedForAnInstanceThatHasNotRunYet()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.baseline(a);
        QVERIFY(QFile::remove(Rig::path(a, kOptions)));
        QCOMPARE(h.engine->harvest(a).outcome, Outcome::NotStartedYet);
        QVERIFY(h.store->loadSnapshot(QStringLiteral("a")).isEmpty());

        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Testing::fixture(QStringLiteral("options-1.21.1.txt")), "fov", "0.0")));
        h.clock.advance(60);
        QVERIFY(h.engine->harvest(a).stored.isEmpty());
        QVERIFY(h.store->valuesFor(kOptions).isEmpty());
    }

    void theChosenInstanceTakesOverAValueSomebodyElseSharedFirst()
    {
        Harness h;
        const Participant main = h.inst("main", "1.21.1", "options-1.21.1.txt");
        const Participant other = h.inst("other", "1.21.1", "options-1.21.1-modded.txt");
        h.share(kOptions, "fov", "0.5", "other");
        const QDateTime shared = h.clock.now;
        h.config.policy = ConflictPolicy::FixedSource;
        h.config.fixedSourceId = QStringLiteral("main");
        h.clock.advance(60);
        const HarvestResult result = h.engine->harvest(main);
        QCOMPARE(result.outcome, Outcome::Ok);
        QVERIFY(!keysOf(result.stored).contains(QStringLiteral("fov")));  // nothing about the value is new
        const StoredValue* fov = h.store->find(kOptions, QStringLiteral("fov"));
        QCOMPARE(fov->sourceId, QStringLiteral("main"));
        QCOMPARE(fov->updatedAt, shared);
        QVERIFY(findChange(h.plan(other), QStringLiteral("fov")));
    }

    void whatAnUpdateOfThePackWritesIsNotSharedAndIsReplacedAgain()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.share(kOptions, "fov", "0.75", "other");
        QCOMPARE(h.sync(a).applied.size(), qsizetype(1));

        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.1")));
        QVERIFY(h.engine->filesReplaced(a, false));
        h.clock.advance(60);
        QVERIFY(h.engine->harvest(a).stored.isEmpty());
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.75"));
        QCOMPARE(keysOf(h.sync(a).applied), QStringList{ "fov" });
        QCOMPARE(Testing::valueOf(Rig::read(a, kOptions), QStringLiteral("fov")), QStringLiteral("0.75"));

        // from here on it is an instance like before
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        h.clock.advance(60);
        QCOMPARE(keysOf(h.engine->harvest(a).stored), QStringList{ "fov" });
    }

    void theChosenInstanceGetsItsOwnValuesBackAfterAnUpdateOfThePack()
    {
        Harness h;
        h.config.policy = ConflictPolicy::FixedSource;
        h.config.fixedSourceId = QStringLiteral("main");
        const Participant main = h.inst("main", "1.21.1", "options-1.21.1.txt");
        QVERIFY(!h.engine->harvest(main).stored.isEmpty());

        QVERIFY(Rig::write(main, kOptions, Testing::setLine(Rig::read(main, kOptions), "fov", "0.1")));
        QVERIFY(h.engine->filesReplaced(main, false));
        h.clock.advance(60);
        QVERIFY(h.engine->harvest(main).stored.isEmpty());
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.5"));
        QCOMPARE(keysOf(h.sync(main).applied), QStringList{ "fov" });
        QCOMPARE(Testing::valueOf(Rig::read(main, kOptions), QStringLiteral("fov")), QStringLiteral("0.5"));
        // once: then it is the one that gives again
        QCOMPARE(h.plan(main).outcome, Outcome::FixedSourceOnly);
    }

    // What was held back was not put back, and what the pack wrote must not become the shared value meanwhile.
    void aKindThatIsHeldBackIsPutBackLaterAfterAnUpdateOfThePack()
    {
        Harness h;
        h.config.policy = ConflictPolicy::FixedSource;
        h.config.fixedSourceId = QStringLiteral("main");
        const Participant main = h.inst("main", "1.21.1", "options-1.21.1.txt");
        QVERIFY(!h.engine->harvest(main).stored.isEmpty());
        const QString chat = Testing::valueOf(Rig::read(main, kOptions), QStringLiteral("chatOpacity"));

        QByteArray packs = Testing::setLine(Rig::read(main, kOptions), "fov", "0.1");
        packs = Testing::setLine(packs, "chatOpacity", "0.3");
        QVERIFY(Rig::write(main, kOptions, packs));
        QVERIFY(h.engine->filesReplaced(main, false));
        h.config.heldBack = Category::Video;
        for (const QStringList& expected : { QStringList{ "chatOpacity" }, QStringList() }) {
            h.clock.advance(60);
            QVERIFY(h.engine->harvest(main).stored.isEmpty());
            QCOMPARE(keysOf(h.sync(main).applied), expected);
        }
        QCOMPARE(Testing::valueOf(Rig::read(main, kOptions), QStringLiteral("chatOpacity")), chat);

        h.config.heldBack = Categories();
        h.clock.advance(60);
        QVERIFY(h.engine->harvest(main).stored.isEmpty());
        QCOMPARE(h.store->find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.5"));
        QCOMPARE(keysOf(h.sync(main).applied), QStringList{ "fov" });
        QCOMPARE(Testing::valueOf(Rig::read(main, kOptions), QStringLiteral("fov")), QStringLiteral("0.5"));
        QCOMPARE(h.plan(main).outcome, Outcome::FixedSourceOnly);
    }

    // The update leaves options.txt to the player. A change nobody could collect before it must not be lost to an older shared value.
    void aChangeNobodyCollectedBeforeAnUpdateIsStillAChangeAfterIt()
    {
        Harness h;
        const Participant a = sampleInstance(h, "a");
        h.share(kOptions, "fov", "0.75", "other");
        QCOMPARE(h.sync(a).applied.size(), qsizetype(1));

        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        QVERIFY(Rig::write(a, kIris, Testing::setLine(Rig::read(a, kIris), "maxShadowRenderDistance", "99", '=')));
        QVERIFY(h.engine->filesReplaced(a, true));
        QVERIFY(h.engine->filesReplaced(a, false));  // said again when the launcher takes the update in
        h.clock.advance(60);
        QCOMPARE(keysOf(h.engine->harvest(a).stored), QStringList{ "fov" });
        QVERIFY(h.sync(a).applied.isEmpty());
        QCOMPARE(Testing::valueOf(Rig::read(a, kOptions), QStringLiteral("fov")), QStringLiteral("0.9"));
    }

    void aDamagedServerListIsNeitherAChangeNorANewStartingPoint()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        const QByteArray good = "alpha\nbeta\n";
        QVERIFY(Rig::write(a, kServers, good));
        h.baseline(a);

        QVERIFY(Rig::write(a, kServers, "al"));
        h.merger.unreadable = true;
        h.clock.advance(60);
        QVERIFY(h.engine->harvest(a).stored.isEmpty());
        QVERIFY(!QFileInfo::exists(h.store->blobPath(kServers)));

        h.merger.unreadable = false;
        QVERIFY(Rig::write(a, kServers, good));
        h.clock.advance(60);
        QVERIFY(h.engine->harvest(a).stored.isEmpty());
        QVERIFY(Rig::write(a, kServers, good + "gamma\n"));
        h.clock.advance(60);
        QCOMPARE(keysOf(h.engine->harvest(a).stored), QStringList{ kServers });
    }

    void aChangeThatCouldNotBeSavedIsSharedWithTheNextHarvest()
    {
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.baseline(a);
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        // a folder where the file goes: saving fails on every system
        QVERIFY(QDir().mkpath(h.store->filePath()));
        h.clock.advance(60);
        QCOMPARE(h.engine->harvest(a).outcome, Outcome::Failed);
        QVERIFY(!h.store->find(kOptions, QStringLiteral("fov")));

        QVERIFY(QDir().rmdir(h.store->filePath()));
        QCOMPARE(keysOf(h.engine->harvest(a).stored), QStringList{ "fov" });
        SyncStore reread(h.rig.storeDir());
        reread.load();
        QCOMPARE(reread.find(kOptions, QStringLiteral("fov"))->value, QStringLiteral("0.9"));
    }

    void withoutItsBaselineAnInstanceIsNeitherReadNorWritten()
    {
#ifdef Q_OS_WIN
        Harness h;
        const Participant a = h.inst("a", "1.21.1", "options-1.21.1.txt");
        h.baseline(a);
        const QStringList written = Testing::treeOf(h.rig.storeDir()).keys();
        QCOMPARE(written.size(), qsizetype(1));
        QVERIFY(Rig::write(a, kOptions, Testing::setLine(Rig::read(a, kOptions), "fov", "0.9")));
        const QByteArray played = Rig::read(a, kOptions);
        h.share(kOptions, "fov", "0.75", "other");
        {
            FileLock lock(QDir(h.rig.storeDir()).filePath(written.first()), true);
            QVERIFY(lock.valid());
            QCOMPARE(h.engine->harvest(a).outcome, Outcome::Failed);
            QCOMPARE(h.sync(a).outcome, Outcome::Failed);
            QCOMPARE(Rig::read(a, kOptions), played);
        }
        h.clock.advance(60);
        QCOMPARE(keysOf(h.engine->harvest(a).stored), QStringList{ "fov" });
#else
        QSKIP("file locks are exercised on Windows");
#endif
    }

    // ---- everything together --------------------------------------------------------

    void snapshotsFollowAppliesSoAppliedValuesAreNeverHarvestedBack()
    {
        Harness h;
        const Participant a = sampleInstance(h, "a");
        h.baseline(a);
        for (const Sample& s : samples())
            h.share(s.file, s.key, s.shared, "other");
        h.share(kServers, "*", "hash", "other");
        QVERIFY(writeFile(h.store->blobPath(kServers), "x\ny\n"));
        h.clock.advance(60);
        QCOMPARE(h.sync(a).applied.size(), qsizetype(9));
        h.clock.advance(60);
        const HarvestResult result = h.engine->harvest(a);
        QCOMPARE(result.outcome, Outcome::Ok);
        QVERIFY2(result.stored.isEmpty(), qPrintable(keysOf(result.stored).join(QLatin1Char(','))));
        QVERIFY(result.notStored.isEmpty());
    }
};

PORTAL_TEST_MAIN(SyncEngineTest)
#include "SyncEngine_test.moc"
