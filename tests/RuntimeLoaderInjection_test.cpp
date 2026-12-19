// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include "minecraft/runtime/LoaderInjection.h"

using namespace Runtime;

namespace {

// A folder the way this system writes one. A drive letter elsewhere would put a ':' inside the
// path, which is the list separator there, and FML reads -Dfml.modFolders by that separator.
#ifdef Q_OS_WIN
const QString layer = QStringLiteral("C:/Users/Some One/Portal/layer");
#else
const QString layer = QStringLiteral("/home/Some One/Portal/layer");
#endif

QString native(const QString& path)
{
    return QDir::toNativeSeparators(path);
}

ChosenMod mod(const char* slug, const char* versionId)
{
    ChosenMod m;
    m.slug = QString::fromLatin1(slug);
    m.name = m.slug;
    m.versionId = QString::fromLatin1(versionId);
    m.fileName = m.slug + QStringLiteral(".jar");
    m.url = QStringLiteral("https://cdn.modrinth.com/data/x/versions/%1/%2.jar").arg(m.versionId, m.slug);
    m.sha1 = QString(40, QLatin1Char('1'));
    m.sha512 = QString(128, QLatin1Char('2'));
    m.size = 4096;
    return m;
}

QList<ChosenMod> sample()
{
    return { mod("sodium", "AbC12345"), mod("ferrite-core", "ZyX98765"), mod("fabric-api", "QqQ00001") };
}

QStringList linesOf(const QByteArray& bytes)
{
    QStringList lines = QString::fromUtf8(bytes).split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    return lines;
}

}  // namespace

class LoaderInjectionTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- Fabric and Quilt

    void fabricGetsAnAddModsListFile()
    {
        const InjectionPlan plan =
            LoaderInjection::plan(Loader::Fabric, QStringLiteral("0.16.5"), QStringLiteral("1.21.1"), sample(), layer);
        QCOMPARE(plan.status, InjectionStatus::Ready);
        QCOMPARE(plan.mechanism, QStringLiteral("fabric-addmods"));
        QVERIFY(plan.verifiedBySource);
        QVERIFY(plan.programArgs.isEmpty());
        QVERIFY(plan.experimentalJvmArgs.isEmpty());
        const QString list = native(layer + QStringLiteral("/fabric-addmods.txt"));
        QCOMPARE(plan.jvmArgs, QStringList{ QStringLiteral("-Dfabric.addMods=@") + list });
        QCOMPARE(plan.files.size(), qsizetype(1));
        QCOMPARE(native(plan.files.first().path), list);
        // one jar path per line, the same ones the downloader is told to produce
        QStringList expected;
        for (const JarSlot& jar : plan.jars)
            expected.append(jar.path);
        QCOMPARE(linesOf(plan.files.first().contents), expected);
        QCOMPARE(expected.size(), qsizetype(3));
        QVERIFY(plan.files.first().contents.endsWith('\n'));
    }

    void fabricLoadersBeforeZeroTwelveHaveNoHook()
    {
        for (const char* version : { "0.11.7", "0.9.0", "0.11.99" }) {
            const InjectionPlan plan =
                LoaderInjection::plan(Loader::Fabric, QString::fromLatin1(version), QStringLiteral("1.16.5"), sample(), layer);
            QCOMPARE(plan.status, InjectionStatus::NeedsLinkedSubfolder);
            QVERIFY(plan.jvmArgs.isEmpty());
            QVERIFY(plan.files.isEmpty());
            QCOMPARE(plan.fallbackLinks.size(), qsizetype(3));
            QVERIFY(plan.notes.join(QLatin1Char(' ')).contains(QLatin1String("0.12.0")));
        }
        for (const char* version : { "0.12.0", "0.12", "0.12.1", "0.19.5", "1.0.0" })
            QCOMPARE(LoaderInjection::plan(Loader::Fabric, QString::fromLatin1(version), QStringLiteral("1.21.1"), sample(), layer).status,
                     InjectionStatus::Ready);
    }

    void anUnknownFabricLoaderVersionIsAssumedNewAndSaidSo()
    {
        for (const char* version : { "", "latest", "snapshot" }) {
            const InjectionPlan plan =
                LoaderInjection::plan(Loader::Fabric, QString::fromLatin1(version), QStringLiteral("1.21.1"), sample(), layer);
            QCOMPARE(plan.status, InjectionStatus::Ready);
            QVERIFY(plan.notes.join(QLatin1Char(' ')).contains(QLatin1String("unknown")));
        }
    }

    void quiltGetsItsOwnProperty()
    {
        const InjectionPlan plan =
            LoaderInjection::plan(Loader::Quilt, QStringLiteral("0.26.1"), QStringLiteral("1.21.1"), sample(), layer);
        QCOMPARE(plan.status, InjectionStatus::Ready);
        QCOMPARE(plan.mechanism, QStringLiteral("quilt-addmods"));
        QVERIFY(plan.verifiedBySource);
        QCOMPARE(plan.jvmArgs, QStringList{ QStringLiteral("-Dloader.addMods=@") + native(layer + QStringLiteral("/quilt-addmods.txt")) });
        // Quilt does not read the Fabric property
        QVERIFY(!plan.jvmArgs.join(QLatin1Char(' ')).contains(QLatin1String("fabric.addMods")));
        QVERIFY(plan.notes.join(QLatin1Char(' ')).contains(QLatin1String("missing path")));
        QCOMPARE(linesOf(plan.files.first().contents).size(), qsizetype(3));
    }

    void quiltBeforeZeroSixteenHasNoHook()
    {
        QCOMPARE(LoaderInjection::plan(Loader::Quilt, QStringLiteral("0.15.9"), QStringLiteral("1.20.1"), sample(), layer).status,
                 InjectionStatus::NeedsLinkedSubfolder);
        QCOMPARE(LoaderInjection::plan(Loader::Quilt, QStringLiteral("0.16.0"), QStringLiteral("1.20.1"), sample(), layer).status,
                 InjectionStatus::Ready);
        QCOMPARE(LoaderInjection::plan(Loader::Quilt, QStringLiteral("0.26.0-beta.3"), QStringLiteral("1.21.1"), sample(), layer).status,
                 InjectionStatus::Ready);
    }

    // ---- Forge

    void forgeUpToTheVersionsThatWereReadUsesTheMavenLayout_data()
    {
        QTest::addColumn<QString>("mc");
        QTest::newRow("1.16.5") << "1.16.5";
        QTest::newRow("1.18.2") << "1.18.2";
        QTest::newRow("1.19.2") << "1.19.2";
        QTest::newRow("1.20.1") << "1.20.1";
    }
    void forgeUpToTheVersionsThatWereReadUsesTheMavenLayout()
    {
        QFETCH(QString, mc);
        const InjectionPlan plan = LoaderInjection::plan(Loader::Forge, QString(), mc, sample(), layer);
        QCOMPARE(plan.status, InjectionStatus::Ready);
        QCOMPARE(plan.mechanism, QStringLiteral("fml-maven"));
        QVERIFY(plan.verifiedBySource);
        QVERIFY(plan.jvmArgs.isEmpty());
        // the two program arguments, each as two tokens
        QCOMPARE(plan.programArgs.size(), qsizetype(4));
        QCOMPARE(plan.programArgs.at(0), QStringLiteral("--fml.mavenRoots"));
        QCOMPARE(plan.programArgs.at(1), native(layer + QStringLiteral("/maven")));
        QCOMPARE(plan.programArgs.at(2), QStringLiteral("--fml.modLists"));
        QCOMPARE(plan.programArgs.at(3), native(layer + QStringLiteral("/portal-mods.list")));
        QVERIFY(plan.programArgs.at(3).endsWith(QLatin1String(".list")));
        // the list holds three part coordinates, which behave the same on every generation
        QCOMPARE(plan.files.size(), qsizetype(1));
        QCOMPARE(linesOf(plan.files.first().contents),
                 (QStringList{ QStringLiteral("portal:sodium:AbC12345"), QStringLiteral("portal:ferrite-core:ZyX98765"),
                               QStringLiteral("portal:fabric-api:QqQ00001") }));
        for (const QString& line : linesOf(plan.files.first().contents))
            QCOMPARE(line.count(QLatin1Char(':')), 2);
        QVERIFY(plan.notes.isEmpty());
    }

    void everyCoordinateMapsToAJarInTheMavenLayout()
    {
        const InjectionPlan plan = LoaderInjection::plan(Loader::Forge, QString(), QStringLiteral("1.20.1"), sample(), layer);
        QCOMPARE(plan.jars.size(), qsizetype(3));
        const QStringList lines = linesOf(plan.files.first().contents);
        for (qsizetype i = 0; i < lines.size(); ++i) {
            const QStringList parts = lines.at(i).split(QLatin1Char(':'));
            const QString expected = native(layer + QStringLiteral("/maven/%1/%2/%3/%2-%3.jar").arg(parts.at(0), parts.at(1), parts.at(2)));
            QCOMPARE(plan.jars.at(i).path, expected);
        }
    }

    void forgeInTheSameRangeButNotReadIsReadyAndUnverified_data()
    {
        QTest::addColumn<QString>("mc");
        QTest::newRow("1.17.1") << "1.17.1";
        QTest::newRow("1.18.1") << "1.18.1";
        QTest::newRow("1.19.4") << "1.19.4";
        QTest::newRow("1.20.2") << "1.20.2";
    }
    void forgeInTheSameRangeButNotReadIsReadyAndUnverified()
    {
        QFETCH(QString, mc);
        const InjectionPlan plan = LoaderInjection::plan(Loader::Forge, QString(), mc, sample(), layer);
        QCOMPARE(plan.status, InjectionStatus::Ready);
        QVERIFY(!plan.verifiedBySource);
        QVERIFY(plan.notes.join(QLatin1Char(' ')).contains(QLatin1String("Unverified")));
        QCOMPARE(plan.programArgs.size(), qsizetype(4));
        // and the way out is always there
        QCOMPARE(plan.fallbackLinks.size(), qsizetype(3));
    }

    void forgeFrom1203HasNoCleanHook_data()
    {
        QTest::addColumn<QString>("mc");
        QTest::newRow("1.20.3") << "1.20.3";
        QTest::newRow("1.20.4") << "1.20.4";
        QTest::newRow("1.20.6") << "1.20.6";
        QTest::newRow("1.21.1") << "1.21.1";
        QTest::newRow("26.1") << "26.1";
    }
    void forgeFrom1203HasNoCleanHook()
    {
        QFETCH(QString, mc);
        const InjectionPlan plan = LoaderInjection::plan(Loader::Forge, QString(), mc, sample(), layer);
        QCOMPARE(plan.status, InjectionStatus::NeedsLinkedSubfolder);
        QCOMPARE(plan.mechanism, QStringLiteral("linked-subfolder"));
        QVERIFY(!plan.verifiedBySource);
        QVERIFY(plan.jvmArgs.isEmpty());
        QVERIFY(plan.programArgs.isEmpty());
        QVERIFY(plan.files.isEmpty());
        QVERIFY(plan.notes.join(QLatin1Char(' ')).contains(QLatin1String("Unverified")));
        QCOMPARE(plan.fallbackLinks.size(), qsizetype(3));
    }

    void oldForgeAndUnknownVersionsFallBack()
    {
        for (const char* mc : { "1.12.2", "1.7.10", "24w14a", "" }) {
            const InjectionPlan plan = LoaderInjection::plan(Loader::Forge, QString(), QString::fromLatin1(mc), sample(), layer);
            QCOMPARE(plan.status, InjectionStatus::NeedsLinkedSubfolder);
            QVERIFY(!plan.notes.isEmpty());
        }
    }

    // ---- NeoForge

    void neoForgeUpTo218UsesTheMavenLayout_data()
    {
        QTest::addColumn<QString>("mc");
        QTest::addColumn<bool>("verified");
        QTest::newRow("1.20.1 (47.1)") << "1.20.1" << true;
        QTest::newRow("1.21") << "1.21" << true;
        QTest::newRow("1.21.1") << "1.21.1" << true;
        QTest::newRow("1.21.4") << "1.21.4" << true;
        QTest::newRow("1.21.8") << "1.21.8" << true;
        // not read: 20.2 to 20.6, and 21.9 and 21.10
        QTest::newRow("1.20.2") << "1.20.2" << false;
        QTest::newRow("1.20.4") << "1.20.4" << false;
        QTest::newRow("1.20.6") << "1.20.6" << false;
        QTest::newRow("1.21.9") << "1.21.9" << false;
        QTest::newRow("1.21.10") << "1.21.10" << false;
    }
    void neoForgeUpTo218UsesTheMavenLayout()
    {
        QFETCH(QString, mc);
        QFETCH(bool, verified);
        const InjectionPlan plan = LoaderInjection::plan(Loader::NeoForge, QString(), mc, sample(), layer);
        QCOMPARE(plan.status, InjectionStatus::Ready);
        QCOMPARE(plan.mechanism, QStringLiteral("fml-maven"));
        QCOMPARE(plan.verifiedBySource, verified);
        QCOMPARE(plan.programArgs.size(), qsizetype(4));
        QCOMPARE(plan.programArgs.at(0), QStringLiteral("--fml.mavenRoots"));
        QCOMPARE(plan.programArgs.at(2), QStringLiteral("--fml.modLists"));
        QVERIFY(plan.experimentalJvmArgs.isEmpty());
        QCOMPARE(plan.notes.isEmpty(), verified);
        if (!verified)
            QVERIFY(plan.notes.join(QLatin1Char(' ')).contains(QLatin1String("Unverified")));
    }

    void neoForgeFrom12111NeedsTheLinkedSubfolderAndOffersAnUntriedAlternative_data()
    {
        QTest::addColumn<QString>("mc");
        QTest::newRow("1.21.11") << "1.21.11";
        QTest::newRow("26.1") << "26.1";
        QTest::newRow("26.3") << "26.3";
    }
    void neoForgeFrom12111NeedsTheLinkedSubfolderAndOffersAnUntriedAlternative()
    {
        QFETCH(QString, mc);
        const InjectionPlan plan = LoaderInjection::plan(Loader::NeoForge, QString(), mc, sample(), layer);
        QCOMPARE(plan.status, InjectionStatus::NeedsLinkedSubfolder);
        QVERIFY(!plan.verifiedBySource);
        // nothing is passed on its own account
        QVERIFY(plan.jvmArgs.isEmpty());
        QVERIFY(plan.programArgs.isEmpty());
        QVERIFY(plan.files.isEmpty());
        QVERIFY(plan.notes.join(QLatin1Char(' ')).contains(QLatin1String("Unverified")));
        // the alternative is only offered, and each jar gets its own label
        QCOMPARE(plan.experimentalJvmArgs.size(), qsizetype(1));
        const QString arg = plan.experimentalJvmArgs.first();
        QVERIFY(arg.startsWith(QLatin1String("-Dfml.modFolders=")));
        const QStringList entries = arg.mid(QStringLiteral("-Dfml.modFolders=").size()).split(QDir::listSeparator());
        QCOMPARE(entries.size(), qsizetype(3));
        QSet<QString> labels;
        for (qsizetype i = 0; i < entries.size(); ++i) {
            const QStringList halves = entries.at(i).split(QStringLiteral("%%"));
            QCOMPARE(halves.size(), qsizetype(2));
            QVERIFY(halves.at(0).startsWith(QLatin1String("portal_")));
            QCOMPARE(halves.at(1), plan.jars.at(i).path);
            labels.insert(halves.at(0));
        }
        QCOMPARE(labels.size(), qsizetype(3));
    }

    void neoForgeDoesNotExistBefore1201()
    {
        const InjectionPlan plan = LoaderInjection::plan(Loader::NeoForge, QString(), QStringLiteral("1.19.4"), sample(), layer);
        QCOMPARE(plan.status, InjectionStatus::Unsupported);
        QVERIFY(plan.jars.isEmpty());
        QVERIFY(plan.fallbackLinks.isEmpty());
        QVERIFY(plan.notes.join(QLatin1Char(' ')).contains(QLatin1String("does not exist")));
    }

    // ---- the cases that are not a loader at all

    void vanillaHasNothingToInjectInto()
    {
        const InjectionPlan plan = LoaderInjection::plan(Loader::Vanilla, QString(), QStringLiteral("1.21.1"), sample(), layer);
        QCOMPARE(plan.status, InjectionStatus::Unsupported);
        QVERIFY(plan.jvmArgs.isEmpty() && plan.programArgs.isEmpty() && plan.files.isEmpty() && plan.jars.isEmpty());
        QVERIFY(plan.notes.join(QLatin1Char(' ')).contains(QLatin1String("Fabric has to be added")));
    }

    void noModsMeansNothingToDo()
    {
        for (Loader loader : { Loader::Fabric, Loader::Quilt, Loader::Forge, Loader::NeoForge, Loader::Vanilla }) {
            const InjectionPlan plan = LoaderInjection::plan(loader, QString(), QStringLiteral("1.20.1"), {}, layer);
            QCOMPARE(plan.status, InjectionStatus::NothingToInject);
            QVERIFY(plan.jvmArgs.isEmpty() && plan.programArgs.isEmpty() && plan.files.isEmpty());
        }
    }

    // ---- the folder layout and the fallback

    void everyLoaderUsesTheSameJarLocations()
    {
        QStringList reference;
        for (const JarSlot& jar : LoaderInjection::plan(Loader::Fabric, QString(), QStringLiteral("1.21.1"), sample(), layer).jars)
            reference.append(jar.path);
        QCOMPARE(reference.size(), qsizetype(3));
        for (const char* mc : { "1.20.1", "1.21.1" }) {
            for (Loader loader : { Loader::Quilt, Loader::Forge, Loader::NeoForge }) {
                QStringList paths;
                for (const JarSlot& jar : LoaderInjection::plan(loader, QString(), QString::fromLatin1(mc), sample(), layer).jars)
                    paths.append(jar.path);
                QCOMPARE(paths, reference);
            }
        }
    }

    void jarSlotsCarryWhatTheDownloaderNeeds()
    {
        const QList<ChosenMod> chosen = sample();
        const InjectionPlan plan = LoaderInjection::plan(Loader::Fabric, QString(), QStringLiteral("1.21.1"), chosen, layer);
        for (qsizetype i = 0; i < chosen.size(); ++i) {
            QCOMPARE(plan.jars.at(i).slug, chosen.at(i).slug);
            QCOMPARE(plan.jars.at(i).url, chosen.at(i).url);
            QCOMPARE(plan.jars.at(i).sha1, chosen.at(i).sha1);
            QCOMPARE(plan.jars.at(i).sha512, chosen.at(i).sha512);
            QCOMPARE(plan.jars.at(i).size, chosen.at(i).size);
            QVERIFY(plan.jars.at(i).path.endsWith(QLatin1String(".jar")));
        }
    }

    void pathsAreSafeAndPathsWithSpacesAreFine()
    {
        const QString path = LoaderInjection::jarPath(layer, QStringLiteral("Weird Slug!"), QStringLiteral("AbC123xy"));
        QCOMPARE(path, native(layer + QStringLiteral("/maven/portal/weird-slug-/AbC123xy/weird-slug--AbC123xy.jar")));
        // a colon would split a coordinate, a space or a slash would leave the folder
        const QString odd = LoaderInjection::jarPath(layer, QStringLiteral("a:b/c d"), QStringLiteral("v:1/2"));
        const QString relative = odd.mid(native(layer).size());
        QVERIFY(!relative.contains(QLatin1Char(':')));
        QVERIFY(!relative.contains(QLatin1Char(' ')));
        QCOMPARE(QDir::fromNativeSeparators(relative).count(QLatin1Char('/')), 5);
        QVERIFY(LoaderInjection::jarPath(layer, QString(), QString()).contains(QLatin1String("mod")));
        // the folder with spaces goes into the arguments as it is; the process start does the quoting
        const InjectionPlan plan = LoaderInjection::plan(Loader::Fabric, QString(), QStringLiteral("1.21.1"), sample(), layer);
        QVERIFY(plan.jvmArgs.first().contains(QLatin1String("Some One")));
    }

    void fallbackLinksCarryTheClearPrefix()
    {
        const InjectionPlan plan = LoaderInjection::plan(Loader::Forge, QString(), QStringLiteral("1.21.1"), sample(), layer);
        QCOMPARE(plan.fallbackLinks.size(), qsizetype(3));
        QSet<QString> names;
        for (qsizetype i = 0; i < plan.fallbackLinks.size(); ++i) {
            const ModsFolderLink& link = plan.fallbackLinks.at(i);
            QVERIFY(link.name.startsWith(LoaderInjection::linkPrefix()));
            QVERIFY(link.name.endsWith(QLatin1String(".jar")));
            QVERIFY(!link.name.contains(QLatin1Char('/')) && !link.name.contains(QLatin1Char('\\')));
            QCOMPARE(link.target, plan.jars.at(i).path);
            names.insert(link.name);
        }
        QCOMPARE(names.size(), qsizetype(3));
        QCOMPARE(LoaderInjection::linkPrefix(), QStringLiteral("portal-managed--"));
    }

    void twoVersionsOfTheSameModDoNotCollide()
    {
        const QList<ChosenMod> chosen = { mod("sodium", "Version1"), mod("sodium", "Version2") };
        const InjectionPlan plan = LoaderInjection::plan(Loader::Forge, QString(), QStringLiteral("1.20.1"), chosen, layer);
        QVERIFY(plan.jars.at(0).path != plan.jars.at(1).path);
        QVERIFY(plan.fallbackLinks.at(0).name != plan.fallbackLinks.at(1).name);
    }

    // ---- touching the disk

    void planningWritesNothing()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.filePath(QStringLiteral("layer"));
        LoaderInjection::plan(Loader::Fabric, QStringLiteral("0.16.5"), QStringLiteral("1.21.1"), sample(), root);
        LoaderInjection::plan(Loader::Forge, QString(), QStringLiteral("1.20.1"), sample(), root);
        QVERIFY(!QFileInfo::exists(root));
        QVERIFY(QDir(dir.path()).isEmpty());
    }

    void applyWritesTheListFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.filePath(QStringLiteral("layer"));
        const InjectionPlan plan = LoaderInjection::plan(Loader::Forge, QString(), QStringLiteral("1.20.1"), sample(), root);
        QString error;
        QVERIFY2(LoaderInjection::applyFiles(plan, &error), qPrintable(error));
        const QString list = QDir(root).filePath(QStringLiteral("portal-mods.list"));
        QCOMPARE(Testing::readFile(list), plan.files.first().contents);
        // again, with a shorter list: the old content must not linger
        const InjectionPlan fewer =
            LoaderInjection::plan(Loader::Forge, QString(), QStringLiteral("1.20.1"), { mod("sodium", "AbC12345") }, root);
        QVERIFY(LoaderInjection::applyFiles(fewer, &error));
        QCOMPARE(linesOf(Testing::readFile(list)), QStringList{ QStringLiteral("portal:sodium:AbC12345") });
    }

    void applyReportsAFolderItCannotCreate()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString blocker = dir.filePath(QStringLiteral("blocker"));
        QVERIFY(Testing::writeFile(blocker, "i am a file"));
        const InjectionPlan plan = LoaderInjection::plan(Loader::Fabric, QString(), QStringLiteral("1.21.1"), sample(), blocker);
        QString error;
        QVERIFY(!LoaderInjection::applyFiles(plan, &error));
        QVERIFY(error.contains(QLatin1String("fabric-addmods.txt")));
        // nothing else was damaged
        QCOMPARE(Testing::readFile(blocker), QByteArray("i am a file"));
    }

    void staleJarsAreFoundAndOnlyThoseAreRemoved()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.filePath(QStringLiteral("layer"));
        const QList<ChosenMod> keep = { mod("sodium", "AbC12345") };
        const QString kept = LoaderInjection::jarPath(root, QStringLiteral("sodium"), QStringLiteral("AbC12345"));
        const QString oldVersion = LoaderInjection::jarPath(root, QStringLiteral("sodium"), QStringLiteral("OldVer01"));
        const QString gone = LoaderInjection::jarPath(root, QStringLiteral("lithium"), QStringLiteral("Lith0001"));
        const QString stray = dir.filePath(QStringLiteral("layer/maven/other/thing/1/thing-1.jar"));
        const QString outside = dir.filePath(QStringLiteral("layer/notes.jar"));
        const QString text = dir.filePath(QStringLiteral("layer/maven/portal/readme.txt"));
        for (const QString& path : { kept, oldVersion, gone, stray, outside, text })
            QVERIFY(Testing::writeFile(path, "x"));

        const QStringList stale = LoaderInjection::staleJars(root, keep);
        QCOMPARE(stale.size(), qsizetype(2));
        QVERIFY(stale.contains(oldVersion));
        QVERIFY(stale.contains(gone));
        QCOMPARE(LoaderInjection::removeStaleJars(root, keep), 2);
        QVERIFY(QFileInfo::exists(kept));
        QVERIFY(!QFileInfo::exists(oldVersion));
        QVERIFY(!QFileInfo::exists(gone));
        // the folders those jars sat in are gone too, the used one stays
        QVERIFY(!QFileInfo::exists(QFileInfo(gone).absolutePath()));
        QVERIFY(QFileInfo::exists(QFileInfo(kept).absolutePath()));
        // anything that is not Portal's is left alone
        QVERIFY(QFileInfo::exists(stray));
        QVERIFY(QFileInfo::exists(outside));
        QVERIFY(QFileInfo::exists(text));
        QCOMPARE(LoaderInjection::removeStaleJars(root, keep), 0);
    }

    void aMissingLayerFolderHasNoStaleJars()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(LoaderInjection::staleJars(dir.filePath(QStringLiteral("nothing")), sample()).isEmpty());
        QCOMPARE(LoaderInjection::removeStaleJars(dir.filePath(QStringLiteral("nothing")), sample()), 0);
    }
};

PORTAL_TEST_MAIN(LoaderInjectionTest)
#include "RuntimeLoaderInjection_test.moc"
