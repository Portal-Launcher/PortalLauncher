// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "minecraft/MinecraftInstance.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "modplatform/modrinth/shared/ModrinthSharedJoinTask.h"
#include "settings/INISettingsObject.h"

// Joining a shared pack on Prism 12's InstanceTask: what the task writes into the staging folder
// before the instance list moves it into place. The service and the sign-in are not part of it;
// the version below is shaped like what the service sends for a pack's latest version.
class JoinProbe : public ModrinthSharedJoinTask {
   public:
    using ModrinthSharedJoinTask::ModrinthSharedJoinTask;
    std::unique_ptr<MinecraftInstance> make(QString* error) { return createInstance(error); }
};

class ModrinthSharedJoinTest : public QObject {
    Q_OBJECT

    // The launcher-wide settings an instance leans on, as the application registers them.
    static std::unique_ptr<INISettingsObject> globals(const QString& dir)
    {
        auto settings = std::make_unique<INISettingsObject>(QDir(dir).filePath("prismlauncher.cfg"));
        for (const char* name : { "ShowGameTime", "RecordGameTime", "ShowConsole", "AutoCloseConsole", "ShowConsoleOnError", "LogPrePostOutput",
                                  "ConsoleOverflowStop" })
            settings->registerSetting(name, false);
        for (const char* name : { "PreLoadCommand", "PreLaunchCommand", "WrapperCommand", "PostExitCommand" })
            settings->registerSetting(name, QString());
        settings->registerSetting("ConsoleMaxLines", 100000);
        return settings;
    }

    static QJsonObject latest(const QString& game, const QString& loader, const QString& loaderVersion)
    {
        return QJsonObject{ { "version", 7 }, { "game_version", game }, { "loader", loader }, { "loader_version", loaderVersion } };
    }

    static QJsonObject readJson(const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return QJsonDocument::fromJson(file.readAll()).object();
    }

   private slots:
    void writesAMemberInstanceForTheSharedPack()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString staging = QDir(root.path()).filePath("staging");
        QVERIFY(QDir().mkpath(staging));
        auto settings = globals(root.path());

        JoinProbe task("Q8w2Lx7c", "Tinsley VS The Boys VS FTB 2.0", latest("1.21.1", "neoforge", "21.1.248"));
        task.setStagingPath(staging);
        task.setParentSettings(settings.get());
        QString error;
        auto instance = task.make(&error);
        QVERIFY2(instance, qPrintable(error));
        QVERIFY(error.isEmpty());

        // The folder takes the pack's own name and the library shows the game version after it,
        // as the join did before Prism 12 took InstanceCreationTask away.
        QCOMPARE(task.modifiedName(), QString("Tinsley VS The Boys VS FTB 2.0"));
        QCOMPARE(task.name(), QString("Tinsley VS The Boys VS FTB 2.0 1.21.1"));
        QCOMPARE(instance->name(), task.name());
        QCOMPARE(instance->iconKey(), QString("modrinth"));

        const QJsonArray components = readJson(QDir(staging).filePath("mmc-pack.json")).value("components").toArray();
        QCOMPARE(components.size(), 2);
        QCOMPARE(components.at(0).toObject().value("uid").toString(), QString("net.minecraft"));
        QCOMPARE(components.at(0).toObject().value("version").toString(), QString("1.21.1"));
        QVERIFY(components.at(0).toObject().value("important").toBool());
        QCOMPARE(components.at(1).toObject().value("uid").toString(), QString("net.neoforged"));
        QCOMPARE(components.at(1).toObject().value("version").toString(), QString("21.1.248"));

        // Without the link file the instance would never sync, so it has to be there.
        const auto attachment = ModrinthShared::Attachment::load(staging);
        QVERIFY(attachment.has_value());
        QCOMPARE(attachment->id, QString("Q8w2Lx7c"));
        QCOMPARE(attachment->role, QString("member"));
        QCOMPARE(attachment->appliedVersion, -1);
    }

    void eachLoaderGoesToItsOwnComponent_data()
    {
        QTest::addColumn<QString>("loader");
        QTest::addColumn<QString>("uid");
        QTest::newRow("fabric") << "fabric" << "net.fabricmc.fabric-loader";
        QTest::newRow("quilt") << "quilt" << "org.quiltmc.quilt-loader";
        QTest::newRow("forge") << "forge" << "net.minecraftforge";
        QTest::newRow("neoforge") << "neoforge" << "net.neoforged";
    }

    void eachLoaderGoesToItsOwnComponent()
    {
        QFETCH(QString, loader);
        QFETCH(QString, uid);
        QTemporaryDir root;
        const QString staging = QDir(root.path()).filePath("staging");
        QVERIFY(QDir().mkpath(staging));
        auto settings = globals(root.path());
        JoinProbe task("Hs4Rt9Ka", "Homestead - A Cozy Survival Experience", latest("1.20.1", loader, "0.16.14"));
        task.setStagingPath(staging);
        task.setParentSettings(settings.get());
        QString error;
        QVERIFY(task.make(&error));
        const QJsonArray components = readJson(QDir(staging).filePath("mmc-pack.json")).value("components").toArray();
        QCOMPARE(components.size(), 2);
        QCOMPARE(components.at(1).toObject().value("uid").toString(), uid);
    }

    // A pack the service holds without a game version cannot become an instance; it says so and leaves nothing.
    void aVersionWithoutAGameIsRefused()
    {
        QTemporaryDir root;
        const QString staging = QDir(root.path()).filePath("staging");
        QVERIFY(QDir().mkpath(staging));
        auto settings = globals(root.path());
        JoinProbe task("Zm2Pq8Wn", "Pack", latest("", "fabric", "0.16.14"));
        task.setStagingPath(staging);
        task.setParentSettings(settings.get());
        QString error;
        QVERIFY(!task.make(&error));
        QCOMPARE(error, QString("The shared instance has no Minecraft version."));
        QVERIFY(QDir(staging).isEmpty());
    }
};

QTEST_GUILESS_MAIN(ModrinthSharedJoinTest)

#include "ModrinthSharedJoin_test.moc"
