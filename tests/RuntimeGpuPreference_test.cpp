// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include "minecraft/runtime/GpuAdapters.h"
#include "minecraft/runtime/GpuPreference.h"
#include "minecraft/runtime/Registry.h"

using namespace Runtime;

namespace {

// The preference is a Windows setting (the launcher only applies it there, see
// RuntimePrepare::prepareGpu), but what it keeps and undoes is the same everywhere, so
// that is tested on every platform with a program path the way this system writes one.
// Only the two tests about Windows' own path rules are Windows only.
#ifdef Q_OS_WIN
const QString javaw = QStringLiteral("C:\\Portal\\runtime\\java-21\\bin\\javaw.exe");
const QString otherExe = QStringLiteral("C:\\Portal\\runtime\\java-25\\bin\\javaw.exe");
#else
const QString javaw = QStringLiteral("/opt/Portal/runtime/java-21/bin/javaw");
const QString otherExe = QStringLiteral("/opt/Portal/runtime/java-25/bin/javaw");
#endif

GpuAdapter adapter(const char* name, quint32 vendor, quint64 dedicatedMiB, bool software = false)
{
    GpuAdapter a;
    a.name = QString::fromLatin1(name);
    a.vendorId = vendor;
    a.dedicatedVideoMemory = dedicatedMiB * 1024ull * 1024ull;
    a.software = software;
    return a;
}

constexpr quint32 Nvidia = 0x10DE;
constexpr quint32 Amd = 0x1002;
constexpr quint32 Intel = 0x8086;
constexpr quint32 Microsoft = 0x1414;

}  // namespace

class GpuPreferenceTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- the registry string

    void pairsAreParsedAndWrittenBack()
    {
        const GpuPreference::Pairs pairs = GpuPreference::parsePairs(QStringLiteral("SwapEffectUpgradeEnable=1;GpuPreference=2;"));
        QCOMPARE(pairs.items.size(), qsizetype(2));
        QCOMPARE(pairs.value(QStringLiteral("GpuPreference")), QStringLiteral("2"));
        QCOMPARE(pairs.value(QStringLiteral("SwapEffectUpgradeEnable")), QStringLiteral("1"));
        QCOMPARE(GpuPreference::serializePairs(pairs), QStringLiteral("SwapEffectUpgradeEnable=1;GpuPreference=2;"));
        QVERIFY(pairs.value(QStringLiteral("Missing")).isEmpty());
    }

    void pairsToleratePaddingAndGarbage()
    {
        const GpuPreference::Pairs pairs = GpuPreference::parsePairs(QStringLiteral(" GpuPreference = 1 ;;nonsense;=5;A=b"));
        QCOMPARE(pairs.value(QStringLiteral("GpuPreference")), QStringLiteral("1"));
        QCOMPARE(pairs.value(QStringLiteral("A")), QStringLiteral("b"));
        QCOMPARE(pairs.items.size(), qsizetype(2));
        QVERIFY(GpuPreference::parsePairs(QString()).isEmpty());
        QCOMPARE(GpuPreference::serializePairs(GpuPreference::Pairs()), QString());
    }

    void settingAndRemovingKeepsTheOrder()
    {
        GpuPreference::Pairs pairs = GpuPreference::parsePairs(QStringLiteral("A=1;GpuPreference=1;B=2;"));
        pairs.set(QStringLiteral("GpuPreference"), QStringLiteral("2"));
        QCOMPARE(GpuPreference::serializePairs(pairs), QStringLiteral("A=1;GpuPreference=2;B=2;"));
        pairs.set(QStringLiteral("C"), QStringLiteral("3"));
        QCOMPARE(GpuPreference::serializePairs(pairs), QStringLiteral("A=1;GpuPreference=2;B=2;C=3;"));
        pairs.remove(QStringLiteral("GpuPreference"));
        QCOMPARE(GpuPreference::serializePairs(pairs), QStringLiteral("A=1;B=2;C=3;"));
        pairs.remove(QStringLiteral("not there"));
        QCOMPARE(pairs.items.size(), qsizetype(3));
    }

    void exePathsAreNormalisedTheWayWindowsKeepsThem()
    {
#ifndef Q_OS_WIN
        QSKIP("Drive letters and backslashes are paths only on Windows, the one place the preference is applied");
#endif
        QCOMPARE(GpuPreference::normalizedExePath(QStringLiteral("C:/Portal/runtime/java-21/bin/javaw.exe")), javaw);
        QCOMPARE(GpuPreference::normalizedExePath(QStringLiteral("C:\\Portal\\runtime\\.\\java-21\\bin\\..\\bin\\javaw.exe")), javaw);
        const QString relative = GpuPreference::normalizedExePath(QStringLiteral("relative\\javaw.exe"));
        QVERIFY(QDir::isAbsolutePath(relative));
        QVERIFY(!relative.contains(QLatin1Char('/')));
    }

    void theRegistryKeyIsWindowsOwn()
    {
        QCOMPARE(GpuPreference::registrySubKey(), QStringLiteral("Software\\Microsoft\\DirectX\\UserGpuPreferences"));
    }

    // ---- reading

    void anEmptyRegistryMeansNotSet()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        const GpuPrefState state = pref.read(javaw);
        QCOMPARE(state.value, GpuPrefValue::NotSet);
        QVERIFY(state.raw.isEmpty());
        QVERIFY(!state.setByPortal);
        QCOMPARE(state.exe, javaw);
        QCOMPARE(registry.writes(), 0);
    }

    void everyValueIsRecognised_data()
    {
        QTest::addColumn<QString>("raw");
        QTest::addColumn<int>("value");
        QTest::newRow("automatic") << "GpuPreference=0;" << int(GpuPrefValue::Automatic);
        QTest::newRow("power saving") << "GpuPreference=1;" << int(GpuPrefValue::PowerSaving);
        QTest::newRow("high performance") << "GpuPreference=2;" << int(GpuPrefValue::HighPerformance);
        QTest::newRow("a number we do not know") << "GpuPreference=7;" << int(GpuPrefValue::Other);
        QTest::newRow("other settings only") << "SwapEffectUpgradeEnable=1;" << int(GpuPrefValue::NotSet);
        QTest::newRow("mixed") << "SwapEffectUpgradeEnable=1;GpuPreference=1;" << int(GpuPrefValue::PowerSaving);
    }
    void everyValueIsRecognised()
    {
        QFETCH(QString, raw);
        QFETCH(int, value);
        MemoryRegistry registry;
        registry.preset(GpuPreference::registrySubKey(), javaw, raw);
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        const GpuPrefState state = pref.read(javaw);
        QCOMPARE(int(state.value), value);
        QCOMPARE(state.raw, raw);
        QVERIFY(!state.setByPortal);
    }

    // ---- setting

    void settingWritesTheFastGpuPreferenceAndRemembersIt()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        const QString store = dir.filePath(QStringLiteral("gpu.json"));
        GpuPreference pref(registry, store);
        const GpuPrefResult result = pref.setHighPerformance(javaw);
        QVERIFY(result.ok);
        QVERIFY(result.changed);
        QCOMPARE(result.state.value, GpuPrefValue::HighPerformance);
        QVERIFY(result.state.setByPortal);
        QCOMPARE(*registry.readString(GpuPreference::registrySubKey(), javaw), QStringLiteral("GpuPreference=2;"));
        QCOMPARE(registry.writes(), 1);
        QCOMPARE(registry.removes(), 0);
        QVERIFY(QFileInfo::exists(store));
        QCOMPARE(pref.programsSetByPortal(), QStringList{ javaw });
        QVERIFY(pref.read(javaw).setByPortal);
    }

    void settingKeepsWhatWindowsKeptInTheSameValue()
    {
        MemoryRegistry registry;
        registry.preset(GpuPreference::registrySubKey(), javaw, QStringLiteral("SwapEffectUpgradeEnable=1;"));
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).ok);
        QCOMPARE(*registry.readString(GpuPreference::registrySubKey(), javaw),
                 QStringLiteral("SwapEffectUpgradeEnable=1;GpuPreference=2;"));
    }

    void settingTwiceDoesNotWriteTwice()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).changed);
        const GpuPrefResult again = pref.setHighPerformance(javaw);
        QVERIFY(again.ok);
        QVERIFY(!again.changed);
        QVERIFY(again.state.setByPortal);
        QCOMPARE(registry.writes(), 1);
    }

    void aPreferenceTheUserAlreadyMadeIsNotClaimed()
    {
        MemoryRegistry registry;
        registry.preset(GpuPreference::registrySubKey(), javaw, QStringLiteral("GpuPreference=2;"));
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        const GpuPrefResult result = pref.setHighPerformance(javaw);
        QVERIFY(result.ok);
        QVERIFY(!result.changed);
        QVERIFY(!result.state.setByPortal);
        QCOMPARE(registry.writes(), 0);
        // so undoing it later must leave it alone
        const GpuPrefResult cleared = pref.clear(javaw);
        QVERIFY(cleared.ok);
        QVERIFY(!cleared.changed);
        QCOMPARE(*registry.readString(GpuPreference::registrySubKey(), javaw), QStringLiteral("GpuPreference=2;"));
        QCOMPARE(registry.removes(), 0);
        QCOMPARE(registry.writes(), 0);
    }

    void aFailedWriteLeavesNoTrace()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        const QString store = dir.filePath(QStringLiteral("gpu.json"));
        GpuPreference pref(registry, store);
        registry.failNextChange();
        const GpuPrefResult result = pref.setHighPerformance(javaw);
        QVERIFY(!result.ok);
        QVERIFY(!result.changed);
        QVERIFY(result.message.contains(QLatin1String("refused")));
        QVERIFY(!registry.readString(GpuPreference::registrySubKey(), javaw).has_value());
        QVERIFY(pref.programsSetByPortal().isEmpty());
    }

    void ifTheNoteCannotBeKeptTheChangeIsRolledBack()
    {
        MemoryRegistry registry;
        registry.preset(GpuPreference::registrySubKey(), javaw, QStringLiteral("GpuPreference=1;"));
        QTemporaryDir dir;
        // a store path under a regular file can never be written
        const QString blocker = dir.filePath(QStringLiteral("blocker"));
        QVERIFY(Testing::writeFile(blocker, "x"));
        GpuPreference pref(registry, blocker + QStringLiteral("/gpu.json"));
        const GpuPrefResult result = pref.setHighPerformance(javaw);
        QVERIFY(!result.ok);
        QCOMPARE(*registry.readString(GpuPreference::registrySubKey(), javaw), QStringLiteral("GpuPreference=1;"));

        // and where there was nothing, nothing is left
        MemoryRegistry empty;
        GpuPreference second(empty, blocker + QStringLiteral("/gpu.json"));
        QVERIFY(!second.setHighPerformance(otherExe).ok);
        QCOMPARE(empty.valueCount(), 0);
    }

    // ---- clearing

    void clearingRemovesWhatPortalSetAndNothingElse()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).ok);
        const GpuPrefResult cleared = pref.clear(javaw);
        QVERIFY(cleared.ok);
        QVERIFY(cleared.changed);
        QCOMPARE(cleared.state.value, GpuPrefValue::NotSet);
        QVERIFY(!registry.readString(GpuPreference::registrySubKey(), javaw).has_value());
        QCOMPARE(registry.valueCount(), 0);
        QVERIFY(pref.programsSetByPortal().isEmpty());
    }

    void clearingPutsBackWhatWasThereBefore()
    {
        MemoryRegistry registry;
        registry.preset(GpuPreference::registrySubKey(), javaw, QStringLiteral("GpuPreference=1;"));
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).changed);
        QCOMPARE(*registry.readString(GpuPreference::registrySubKey(), javaw), QStringLiteral("GpuPreference=2;"));
        QVERIFY(pref.clear(javaw).changed);
        QCOMPARE(*registry.readString(GpuPreference::registrySubKey(), javaw), QStringLiteral("GpuPreference=1;"));
    }

    void clearingKeepsTheOtherSettingsInTheValue()
    {
        MemoryRegistry registry;
        registry.preset(GpuPreference::registrySubKey(), javaw, QStringLiteral("SwapEffectUpgradeEnable=1;"));
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).ok);
        QVERIFY(pref.clear(javaw).changed);
        QCOMPARE(*registry.readString(GpuPreference::registrySubKey(), javaw), QStringLiteral("SwapEffectUpgradeEnable=1;"));
    }

    void settingsWindowsAddedAfterwardsSurviveTheUndo()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).ok);
        // Windows adds a setting of its own to the same string
        registry.preset(GpuPreference::registrySubKey(), javaw, QStringLiteral("GpuPreference=2;AutoHDREnable=1;"));
        QVERIFY(pref.read(javaw).setByPortal);
        const GpuPrefResult cleared = pref.clear(javaw);
        QVERIFY(cleared.changed);
        QCOMPARE(*registry.readString(GpuPreference::registrySubKey(), javaw), QStringLiteral("AutoHDREnable=1;"));
    }

    void aPreferenceThePortalNeverSetIsNeverTouched()
    {
        MemoryRegistry registry;
        registry.preset(GpuPreference::registrySubKey(), javaw, QStringLiteral("GpuPreference=1;"));
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        const GpuPrefResult result = pref.clear(javaw);
        QVERIFY(result.ok);
        QVERIFY(!result.changed);
        QCOMPARE(registry.writes(), 0);
        QCOMPARE(registry.removes(), 0);
        QCOMPARE(*registry.readString(GpuPreference::registrySubKey(), javaw), QStringLiteral("GpuPreference=1;"));
    }

    void aChangeTheUserMadeAfterwardsIsTheirs()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).ok);
        // the user picks power saving in Windows' own settings page
        registry.preset(GpuPreference::registrySubKey(), javaw, QStringLiteral("GpuPreference=1;"));
        QVERIFY(!pref.read(javaw).setByPortal);
        const GpuPrefResult cleared = pref.clear(javaw);
        QVERIFY(cleared.ok);
        QVERIFY(!cleared.changed);
        QCOMPARE(*registry.readString(GpuPreference::registrySubKey(), javaw), QStringLiteral("GpuPreference=1;"));
        QCOMPARE(registry.removes(), 0);
        // Portal let go of it
        QVERIFY(pref.programsSetByPortal().isEmpty());
    }

    void aUserRemovingTheValueIsRespectedToo()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).ok);
        QVERIFY(registry.removeValue(GpuPreference::registrySubKey(), javaw));
        const int removesBefore = registry.removes();
        const GpuPrefResult cleared = pref.clear(javaw);
        QVERIFY(cleared.ok);
        QVERIFY(!cleared.changed);
        QCOMPARE(registry.removes(), removesBefore);
    }

    void aFailedUndoKeepsTheNoteSoItCanBeTriedAgain()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).ok);
        registry.failNextChange();
        QVERIFY(!pref.clear(javaw).ok);
        QCOMPARE(pref.programsSetByPortal(), QStringList{ javaw });
        QVERIFY(pref.clear(javaw).changed);
        QVERIFY(pref.programsSetByPortal().isEmpty());
    }

    // ---- decided at each launch

    void aLaunchThatDoesNotWantItPutsBackWhatWasThere()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        StaticAdapters laptop({ adapter("Intel Iris Xe", Intel, 128), adapter("NVIDIA GeForce RTX 3060", Nvidia, 6144) });
        QVERIFY(pref.decide(laptop, otherExe, true, true).changed);
        // Another Java now, while the first game still runs: what that one was started with stays.
        QVERIFY(pref.decide(laptop, javaw, true, false).changed);
        QCOMPARE(pref.programsSetByPortal().size(), qsizetype(2));
        // Alone again, and switched off: nothing of Portal's is left.
        QVERIFY(pref.decide(laptop, javaw, false, true).changed);
        QVERIFY(pref.programsSetByPortal().isEmpty());
        QCOMPARE(registry.valueCount(), 0);
        // Asked again there is nothing to do, and that is no fault.
        const auto again = pref.decide(laptop, javaw, false, true);
        QVERIFY(again.ok && !again.changed);
    }

    // ---- several programs, several runs

    void programsAreIndependent()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).ok);
        QVERIFY(pref.setHighPerformance(otherExe).ok);
        QCOMPARE(pref.programsSetByPortal().size(), qsizetype(2));
        QVERIFY(pref.clear(javaw).changed);
        QVERIFY(pref.read(otherExe).setByPortal);
        QVERIFY(!pref.read(javaw).setByPortal);
        QCOMPARE(registry.valueCount(), 1);
    }

    void pathsDifferingOnlyInCaseOrSlashesAreTheSameProgram()
    {
#ifndef Q_OS_WIN
        QSKIP("Windows paths ignore case and take either slash; the preference is only applied on Windows");
#endif
        MemoryRegistry registry;
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).changed);
        QVERIFY(!pref.setHighPerformance(QStringLiteral("c:/portal/RUNTIME/java-21/bin/JAVAW.EXE")).changed);
        QVERIFY(pref.clear(QStringLiteral("c:/portal/runtime/java-21/bin/javaw.exe")).changed);
        QCOMPARE(registry.valueCount(), 0);
    }

    void theNoteSurvivesANewObject()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        const QString store = dir.filePath(QStringLiteral("gpu.json"));
        {
            GpuPreference first(registry, store);
            QVERIFY(first.setHighPerformance(javaw).ok);
        }
        GpuPreference second(registry, store);
        QVERIFY(second.read(javaw).setByPortal);
        QVERIFY(second.clear(javaw).changed);
        QCOMPARE(registry.valueCount(), 0);
    }

    void aDamagedNoteIsSetAsideAndStartedOver()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        const QString store = dir.filePath(QStringLiteral("gpu.json"));
        QVERIFY(Testing::writeFile(store, "{ this is not json"));
        GpuPreference pref(registry, store);
        QVERIFY(pref.programsSetByPortal().isEmpty());
        QVERIFY(QFileInfo::exists(store + QStringLiteral(".bad")));
        QCOMPARE(Testing::readFile(store + QStringLiteral(".bad")), QByteArray("{ this is not json"));
        QVERIFY(pref.setHighPerformance(javaw).ok);
        QCOMPARE(pref.programsSetByPortal(), QStringList{ javaw });
    }

    void aNoteFromANewerFormatIsNotMisread()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        const QString store = dir.filePath(QStringLiteral("gpu.json"));
        QVERIFY(Testing::writeFile(store, R"({"formatVersion":99,"programs":[{"exe":"C:\\x.exe"}]})"));
        GpuPreference pref(registry, store);
        QVERIFY(pref.programsSetByPortal().isEmpty());
    }

    void theRegistryIsOnlyEverTouchedForTheNamedProgram()
    {
        MemoryRegistry registry;
        registry.preset(GpuPreference::registrySubKey(), QStringLiteral("C:\\Games\\other.exe"), QStringLiteral("GpuPreference=1;"));
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        QVERIFY(pref.setHighPerformance(javaw).ok);
        QVERIFY(pref.clear(javaw).ok);
        QCOMPARE(*registry.readString(GpuPreference::registrySubKey(), QStringLiteral("C:\\Games\\other.exe")),
                 QStringLiteral("GpuPreference=1;"));
        QCOMPARE(registry.valueCount(), 1);
    }

    // ---- hybrid systems

    void applyIfHybridSetsThePreferenceOnALaptop()
    {
        MemoryRegistry registry;
        QTemporaryDir dir;
        GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
        StaticAdapters laptop(
            { adapter("Intel(R) UHD Graphics", Intel, 128), adapter("NVIDIA GeForce RTX 4060 Laptop GPU", Nvidia, 8188) });
        const GpuPrefResult result = pref.applyIfHybrid(laptop, javaw);
        QVERIFY(result.ok);
        QVERIFY(result.changed);
        QCOMPARE(result.state.value, GpuPrefValue::HighPerformance);
    }

    void applyIfHybridLeavesOtherPcsAlone()
    {
        QTemporaryDir dir;
        for (const QList<GpuAdapter>& list :
             { QList<GpuAdapter>{ adapter("NVIDIA GeForce RTX 3080", Nvidia, 10240) },
               QList<GpuAdapter>{ adapter("Intel(R) UHD Graphics 770", Intel, 128) }, QList<GpuAdapter>{} }) {
            MemoryRegistry registry;
            GpuPreference pref(registry, dir.filePath(QStringLiteral("gpu.json")));
            StaticAdapters adapters(list);
            const GpuPrefResult result = pref.applyIfHybrid(adapters, javaw);
            QVERIFY(result.ok);
            QVERIFY(!result.changed);
            QCOMPARE(registry.writes(), 0);
            QVERIFY(!result.message.isEmpty());
        }
    }

    // ---- telling the adapters apart

    void classificationOfCommonAdapters_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<quint32>("vendor");
        QTest::addColumn<quint64>("dedicatedMiB");
        QTest::addColumn<bool>("software");
        QTest::addColumn<int>("kind");
        const int I = int(AdapterKind::Integrated);
        const int D = int(AdapterKind::Discrete);
        const int S = int(AdapterKind::Software);
        QTest::newRow("Intel UHD") << "Intel(R) UHD Graphics 770" << Intel << quint64(128) << false << I;
        QTest::newRow("Intel Iris Xe") << "Intel(R) Iris(R) Xe Graphics" << Intel << quint64(128) << false << I;
        QTest::newRow("Intel Arc A770") << "Intel(R) Arc(TM) A770 Graphics" << Intel << quint64(16304) << false << D;
        QTest::newRow("Intel Arc B580") << "Intel(R) Arc(TM) B580 Graphics" << Intel << quint64(12288) << false << D;
        QTest::newRow("Intel Arc iGPU") << "Intel(R) Arc(TM) Graphics" << Intel << quint64(128) << false << I;
        QTest::newRow("Nvidia GTX") << "NVIDIA GeForce GTX 1650" << Nvidia << quint64(4096) << false << D;
        QTest::newRow("Nvidia small old") << "NVIDIA GeForce 8400 GS" << Nvidia << quint64(256) << false << D;
        QTest::newRow("AMD APU") << "AMD Radeon(TM) Graphics" << Amd << quint64(512) << false << I;
        QTest::newRow("AMD APU with big carve out") << "AMD Radeon(TM) Graphics" << Amd << quint64(4096) << false << I;
        QTest::newRow("AMD 780M") << "AMD Radeon 780M Graphics" << Amd << quint64(512) << false << I;
        QTest::newRow("AMD Vega iGPU") << "AMD Radeon(TM) Vega 8 Graphics" << Amd << quint64(2048) << false << I;
        QTest::newRow("AMD RX") << "AMD Radeon RX 7600" << Amd << quint64(8176) << false << D;
        QTest::newRow("AMD RX mobile") << "AMD Radeon RX 7600M XT" << Amd << quint64(8176) << false << D;
        QTest::newRow("AMD Pro") << "AMD Radeon PRO W6600" << Amd << quint64(8176) << false << D;
        QTest::newRow("AMD unknown big") << "AMD Something" << Amd << quint64(4096) << false << D;
        QTest::newRow("AMD unknown small") << "AMD Something" << Amd << quint64(256) << false << I;
        QTest::newRow("basic render driver") << "Microsoft Basic Render Driver" << Microsoft << quint64(0) << false << S;
        QTest::newRow("WARP flag") << "Some Software Rasterizer" << Intel << quint64(0) << true << S;
        QTest::newRow("unknown vendor big") << "Mystery GPU" << quint32(0x1234) << quint64(8192) << false << D;
        QTest::newRow("unknown vendor small") << "Mystery GPU" << quint32(0x1234) << quint64(64) << false << I;
    }
    void classificationOfCommonAdapters()
    {
        QFETCH(QString, name);
        QFETCH(quint32, vendor);
        QFETCH(quint64, dedicatedMiB);
        QFETCH(bool, software);
        QFETCH(int, kind);
        GpuAdapter a;
        a.name = name;
        a.vendorId = vendor;
        a.dedicatedVideoMemory = dedicatedMiB * 1024ull * 1024ull;
        a.software = software;
        QCOMPARE(int(classifyAdapter(a)), kind);
    }

    void hybridMeansIntegratedPlusDiscrete_data()
    {
        QTest::addColumn<QList<GpuAdapter>>("adapters");
        QTest::addColumn<bool>("hybrid");
        QTest::addColumn<int>("integrated");
        QTest::addColumn<int>("discrete");
        QTest::addColumn<int>("software");
        QTest::newRow("Intel plus Nvidia laptop") << QList<GpuAdapter>{ adapter("Intel(R) UHD Graphics", Intel, 128),
                                                                        adapter("NVIDIA GeForce RTX 4060 Laptop GPU", Nvidia, 8188) }
                                                  << true << 1 << 1 << 0;
        QTest::newRow("AMD APU plus Nvidia") << QList<GpuAdapter>{ adapter("AMD Radeon(TM) Graphics", Amd, 512),
                                                                   adapter("NVIDIA GeForce RTX 3050 Laptop GPU", Nvidia, 4096) }
                                             << true << 1 << 1 << 0;
        QTest::newRow("AMD APU plus AMD card") << QList<GpuAdapter>{ adapter("AMD Radeon 780M Graphics", Amd, 512),
                                                                     adapter("AMD Radeon RX 7600M XT", Amd, 8176) }
                                               << true << 1 << 1 << 0;
        QTest::newRow("Intel iGPU plus Intel Arc card") << QList<GpuAdapter>{ adapter("Intel(R) UHD Graphics 770", Intel, 128),
                                                                              adapter("Intel(R) Arc(TM) B580 Graphics", Intel, 12288) }
                                                        << true << 1 << 1 << 0;
        QTest::newRow("Intel Arc iGPU plus Nvidia") << QList<GpuAdapter>{ adapter("Intel(R) Arc(TM) Graphics", Intel, 128),
                                                                          adapter("NVIDIA GeForce RTX 4070 Laptop GPU", Nvidia, 8188) }
                                                    << true << 1 << 1 << 0;
        QTest::newRow("desktop with one card") << QList<GpuAdapter>{ adapter("NVIDIA GeForce RTX 3080", Nvidia, 10240) } << false << 0 << 1
                                               << 0;
        QTest::newRow("only integrated") << QList<GpuAdapter>{ adapter("Intel(R) UHD Graphics 630", Intel, 128) } << false << 1 << 0 << 0;
        QTest::newRow("two cards") << QList<GpuAdapter>{ adapter("NVIDIA GeForce RTX 3080", Nvidia, 10240),
                                                         adapter("AMD Radeon RX 6600", Amd, 8176) }
                                   << false << 0 << 2 << 0;
        QTest::newRow("software adapter does not count") << QList<GpuAdapter>{ adapter("Microsoft Basic Render Driver", Microsoft, 0),
                                                                               adapter("NVIDIA GeForce RTX 3080", Nvidia, 10240) }
                                                         << false << 0 << 1 << 1;
        QTest::newRow("software plus integrated")
            << QList<GpuAdapter>{ adapter("WARP", Intel, 0, true), adapter("Intel(R) UHD Graphics", Intel, 128) } << false << 1 << 0 << 1;
        QTest::newRow("nothing") << QList<GpuAdapter>{} << false << 0 << 0 << 0;
    }
    void hybridMeansIntegratedPlusDiscrete()
    {
        QFETCH(QList<GpuAdapter>, adapters);
        QFETCH(bool, hybrid);
        QFETCH(int, integrated);
        QFETCH(int, discrete);
        QFETCH(int, software);
        const GpuTopology topology = analyzeAdapters(adapters);
        QCOMPARE(topology.hybrid, hybrid);
        QCOMPARE(topology.integrated, integrated);
        QCOMPARE(topology.discrete, discrete);
        QCOMPARE(topology.software, software);
        QCOMPARE(topology.adapters.size(), adapters.size());
    }

    void vendorsAndNamesAreReportedForTheCardsThatMatter()
    {
        const GpuTopology laptop =
            analyzeAdapters({ adapter("Intel(R) UHD Graphics", Intel, 128), adapter("NVIDIA GeForce RTX 4060 Laptop GPU", Nvidia, 8188) });
        QCOMPARE(laptop.discreteVendor, GpuVendor::Nvidia);
        QCOMPARE(laptop.integratedVendor, GpuVendor::Intel);
        QCOMPARE(laptop.discreteName, QStringLiteral("NVIDIA GeForce RTX 4060 Laptop GPU"));
        const GpuTopology none = analyzeAdapters({});
        QCOMPARE(none.discreteVendor, GpuVendor::Unknown);
        QVERIFY(none.discreteName.isEmpty());
    }

    void theVendorTheGameWillUseIsTheDiscreteOneIfThereIsOne()
    {
        QCOMPARE(
            analyzeAdapters({ adapter("Intel(R) UHD Graphics", Intel, 128), adapter("NVIDIA GeForce RTX 4060 Laptop GPU", Nvidia, 8188) })
                .primaryVendor(),
            GpuVendor::Nvidia);
        QCOMPARE(analyzeAdapters({ adapter("Intel(R) UHD Graphics 630", Intel, 128) }).primaryVendor(), GpuVendor::Intel);
        QCOMPARE(analyzeAdapters({ adapter("AMD Radeon RX 6600", Amd, 8176) }).primaryVendor(), GpuVendor::Amd);
        QCOMPARE(analyzeAdapters({}).primaryVendor(), GpuVendor::Unknown);
        QCOMPARE(analyzeAdapters({ adapter("Microsoft Basic Render Driver", Microsoft, 0) }).primaryVendor(), GpuVendor::Unknown);
    }
    // ---- the real system, read only

    void theRealAdapterListIsReadableAndSane()
    {
        DxgiAdapters dxgi;
        const QList<GpuAdapter> adapters = dxgi.adapters();
#ifdef Q_OS_WIN
        for (const GpuAdapter& a : adapters) {
            QVERIFY(!a.name.isEmpty());
            QVERIFY(a.vendorId != 0);
        }
        const GpuTopology topology = analyzeAdapters(adapters);
        QCOMPARE(topology.integrated + topology.discrete + topology.software, int(adapters.size()));
        qInfo().noquote() << QStringLiteral("this PC: %1 adapter(s), hybrid=%2").arg(adapters.size()).arg(topology.hybrid);
#else
        QVERIFY(adapters.isEmpty());
#endif
    }

    void theRealRegistryIsOnlyReadHere()
    {
        // a read of a key that cannot exist; nothing is written, created or removed by any test in this file
        WindowsUserRegistry registry;
        QVERIFY(!registry.readString(QStringLiteral("Software\\PortalRuntimeTest\\DoesNotExist"), QStringLiteral("nothing")).has_value());
    }

    void theMemoryRegistryBehavesLikeTheRealOne()
    {
        MemoryRegistry registry;
        QVERIFY(!registry.readString(QStringLiteral("A\\B"), QStringLiteral("v")).has_value());
        QVERIFY(registry.writeString(QStringLiteral("A\\B"), QStringLiteral("Value"), QStringLiteral("data")));
        // names are not case sensitive
        QCOMPARE(*registry.readString(QStringLiteral("a\\b"), QStringLiteral("VALUE")), QStringLiteral("data"));
        QVERIFY(registry.removeValue(QStringLiteral("A\\B"), QStringLiteral("value")));
        QVERIFY(!registry.readString(QStringLiteral("A\\B"), QStringLiteral("Value")).has_value());
        // removing what is not there is fine
        QVERIFY(registry.removeValue(QStringLiteral("A\\B"), QStringLiteral("value")));
        QCOMPARE(registry.writes(), 1);
    }
};

PORTAL_TEST_MAIN(GpuPreferenceTest)
#include "RuntimeGpuPreference_test.moc"
