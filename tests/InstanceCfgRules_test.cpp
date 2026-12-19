// SPDX-License-Identifier: GPL-3.0-only
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "InstanceCfgRules.h"
#include "settings/INIFile.h"

// What of an instance.cfg goes into a zip, and what of one in somebody else's zip is used.
class InstanceCfgRulesTest : public QObject {
    Q_OBJECT

    // An instance as somebody's PC has it: what describes the game, and what is of that PC and its person.
    static INIFile somebodys()
    {
        INIFile cfg;
        // Written the way this launcher writes it today (1.3): environment variables as JSON text.
        cfg.insert("ConfigVersion", "1.3");
        cfg.insert("InstanceType", "OneSix");
        cfg.insert("name", "Ann's pack");
        cfg.insert("notes", "for the server");
        cfg.insert("iconKey", "flame");
        cfg.insert("ManagedPack", "true");
        cfg.insert("ManagedPackType", "modrinth");
        cfg.insert("ManagedPackID", "abc");
        cfg.insert("ManagedPackURL", "https://example.invalid/pack");
        cfg.insert("MCWindowWidth", "1280");
        cfg.insert("MaxMemAlloc", "6144");
        cfg.insert("PreLaunchCommand", "powershell -c something");
        cfg.insert("WrapperCommand", "");
        cfg.insert("Env", "{\"JAVA_TOOL_OPTIONS\":\"-javaagent:x.jar\"}");
        cfg.insert("JavaPath", "C:/Users/ann/java/bin/javaw.exe");
        cfg.insert("ManagedPackUpdateOnLaunch", "false");
        cfg.insert("JoinServerOnLaunch", "true");
        cfg.insert("InstanceAccountId", "0a1b2c3d");
        cfg.insert("totalTimePlayed", "36000");
        cfg.insert("lastLaunchTime", "1790000000000");
        return cfg;
    }

    static QByteArray bytesOf(INIFile cfg, const QTemporaryDir& dir)
    {
        const QString path = dir.filePath("written.cfg");
        if (!cfg.saveFile(path))
            return {};
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

   private slots:
    void anExportCarriesOnlyTheGame()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::optional<QByteArray> out = InstanceCfgRules::forExport(bytesOf(somebodys(), dir));
        QVERIFY(out.has_value());
        INIFile carried;
        QVERIFY(carried.loadFile(*out));
        QCOMPARE(carried.value("name").toString(), QStringLiteral("Ann's pack"));
        QCOMPARE(carried.value("notes").toString(), QStringLiteral("for the server"));
        QCOMPARE(carried.value("InstanceType").toString(), QStringLiteral("OneSix"));
        QCOMPARE(carried.value("ManagedPackID").toString(), QStringLiteral("abc"));
        QCOMPARE(carried.value("MaxMemAlloc").toString(), QStringLiteral("6144"));
        // under the name of today, and in the form of today
        QCOMPARE(carried.value("MinecraftWinWidth").toString(), QStringLiteral("1280"));
        QVERIFY(!carried.contains("MCWindowWidth"));
        QCOMPARE(carried.value("ConfigVersion").toString(), QStringLiteral("1.3"));
        for (const QString& key : InstanceCfgRules::told())
            QVERIFY2(!carried.contains(key), qPrintable(key));
        for (const char* key : { "InstanceAccountId", "totalTimePlayed", "lastLaunchTime", "ManagedPackURL" })
            QVERIFY2(!carried.contains(key), key);
        for (auto it = carried.cbegin(); it != carried.cend(); ++it)
            QVERIFY2(InstanceCfgRules::carried().contains(it.key()), qPrintable(it.key()));
    }

    void anIconIsNamedNeverPointedAt()
    {
        QTemporaryDir dir;
        INIFile cfg;
        cfg.insert("name", "x");
        cfg.insert("iconKey", "../../somewhere/else");
        const std::optional<QByteArray> out = InstanceCfgRules::forExport(bytesOf(cfg, dir));
        QVERIFY(out.has_value());
        INIFile carried;
        QVERIFY(carried.loadFile(*out));
        QVERIFY(!carried.contains("iconKey"));
    }

    void anImportTakesOutAndSaysWhat()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("instance.cfg");
        INIFile cfg = somebodys();
        QVERIFY(cfg.saveFile(path));

        const InstanceCfgRules::Cleared cleared = InstanceCfgRules::clearImported(path);
        QVERIFY(cleared.ok);
        // in the order of told(); an empty command and a switch that is off are nothing to say
        const QStringList expected = { "PreLaunchCommand", "Env", "JavaPath", "ManagedPackURL", "JoinServerOnLaunch" };
        QCOMPARE(cleared.removed, expected);

        INIFile left;
        QVERIFY(left.loadFile(path));
        for (const QString& key : InstanceCfgRules::told())
            QVERIFY2(!left.contains(key), qPrintable(key));
        QVERIFY(!left.contains("InstanceAccountId"));
        QCOMPARE(left.value("name").toString(), QStringLiteral("Ann's pack"));
        const QString note = left.value(InstanceCfgRules::ImportRemoved).toString();
        QCOMPARE(note, QStringLiteral("[\"PreLaunchCommand\",\"Env\",\"JavaPath\",\"ManagedPackURL\",\"JoinServerOnLaunch\"]"));
        QCOMPARE(InstanceCfgRules::removedNames(note), expected);
        QCOMPARE(InstanceCfgRules::inWords(expected),
                 QStringLiteral("a pre-launch command, environment variables, a Java path of its own, an address for pack updates, joining a server "
                                "or a world on launch"));
        // names only, never what they were set to
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        QVERIFY(!bytes.contains("powershell"));
        QVERIFY(!bytes.contains("javaagent"));
        QVERIFY(!bytes.contains("C:/Users/ann"));
    }

    void nothingToSayLeavesNoNote()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("instance.cfg");
        INIFile cfg;
        cfg.insert("name", "plain");
        cfg.insert("WrapperCommand", " ");
        QVERIFY(cfg.saveFile(path));
        const InstanceCfgRules::Cleared cleared = InstanceCfgRules::clearImported(path);
        QVERIFY(cleared.ok);
        QVERIFY(cleared.removed.isEmpty());
        INIFile left;
        QVERIFY(left.loadFile(path));
        QVERIFY(!left.contains(InstanceCfgRules::ImportRemoved));
    }

    void whatCannotBeReadIsNotUsed()
    {
        QTemporaryDir dir;
        QVERIFY(!InstanceCfgRules::clearImported(dir.filePath("missing.cfg")).ok);
        QVERIFY(!InstanceCfgRules::forExport(QByteArray(2 * 1024 * 1024, 'a')).has_value());
        QVERIFY(InstanceCfgRules::removedNames(QStringLiteral("not json")).isEmpty());
        // only names it knows, in its own order
        QCOMPARE(InstanceCfgRules::removedNames(QStringLiteral("[\"Evil\",\"JavaPath\",\"Env\"]")), QStringList({ "Env", "JavaPath" }));
    }
};

QTEST_GUILESS_MAIN(InstanceCfgRulesTest)

#include "InstanceCfgRules_test.moc"
