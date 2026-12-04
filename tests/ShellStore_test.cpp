// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "ui/shell/ShellStore.h"

using Portal::Store;

namespace {

QByteArray readAll(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void write(const QString& path, const QByteArray& data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

}  // namespace

class ShellStoreTest : public QObject {
    Q_OBJECT

   private slots:
    void roundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        {
            Store store(path);
            store.setPinned("a", true);
            store.setPinned("b", true);
            store.setPinned("b", false);
            store.setCover("a", "art:ocean");
            store.setGroupStyle("Survival", { "sword", "#e5484d" });
            Store::Details details;
            details.mcVersion = "1.21.1";
            details.loader = "Fabric";
            details.loaderVersion = "0.16.10";
            details.modCount = 42;
            details.stamp = 1234567890123;
            details.screenshot = "C:/shots/a.png";
            details.shotColor = "#112233";
            store.setDetails("a", details);
            Store::Details broken;
            broken.unreadable = true;
            store.setDetails("c", broken);
            store.setValue("screenshotCovers", false);
            QVERIFY(store.flush());
            QVERIFY(!store.isDirty());
        }
        Store again(path);
        QVERIFY(again.takeNotices().isEmpty());
        QVERIFY(again.setAsidePath().isEmpty());
        QVERIFY(again.isPinned("a"));
        QVERIFY(!again.isPinned("b"));
        QCOMPARE(again.cover("a"), QStringLiteral("art:ocean"));
        QCOMPARE(again.groupStyle("Survival").icon, QStringLiteral("sword"));
        QCOMPARE(again.groupStyle("Survival").color, QStringLiteral("#e5484d"));
        QVERIFY(again.hasDetails("a"));
        const Store::Details back = again.details("a");
        QCOMPARE(back.mcVersion, QStringLiteral("1.21.1"));
        QCOMPARE(back.loader, QStringLiteral("Fabric"));
        QCOMPARE(back.loaderVersion, QStringLiteral("0.16.10"));
        QCOMPARE(back.modCount, 42);
        QCOMPARE(back.stamp, qint64(1234567890123));
        QCOMPARE(back.screenshot, QStringLiteral("C:/shots/a.png"));
        QCOMPARE(back.shotColor, QStringLiteral("#112233"));
        QVERIFY(!back.unreadable);
        QVERIFY(again.details("c").unreadable);
        QCOMPARE(again.value("screenshotCovers").toBool(true), false);
    }

    void writesAFormatVersion()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        {
            Store store(path);
            store.setPinned("a", true);
        }
        const QJsonObject root = QJsonDocument::fromJson(readAll(path)).object();
        QVERIFY(root.contains("version"));
        QCOMPARE(root["version"].toInt(), Store::FormatVersion);
    }

    void aFileWithoutAVersionIsStillRead()
    {
        // What every file written before the version was added looks like.
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        write(path, "{\"pinned\":[\"old\"],\"covers\":{\"old\":\"art:plains\"},\"groups\":{},\"details\":{},\"misc\":{}}");
        Store store(path);
        QVERIFY(store.isPinned("old"));
        QCOMPARE(store.cover("old"), QStringLiteral("art:plains"));
        QVERIFY(store.takeNotices().isEmpty());
        QVERIFY(store.setAsidePath().isEmpty());
    }

    void aNewerFileIsCopiedBeforeItIsReplaced()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        const QByteArray original = "{\"version\":99,\"pinned\":[\"x\"],\"future\":{\"a\":1}}";
        write(path, original);
        {
            Store store(path);
            QVERIFY(store.isPinned("x"));  // what is understood is used
            QVERIFY(!store.setAsidePath().isEmpty());
            QCOMPARE(readAll(store.setAsidePath()), original);
            QCOMPARE(store.takeNotices().size(), 1);
            store.setPinned("y", true);
        }
        // The next save went over the file, and the copy kept what was in it.
        QCOMPARE(QJsonDocument::fromJson(readAll(path)).object()["version"].toInt(), Store::FormatVersion);
    }

    void aCorruptFileIsKeptAndTheStoreStartsFresh_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::newRow("cut off in the middle") << QByteArray("{\"pinned\":[\"gen-0001\",\"gen-0002\"],\"covers\":{\"gen-0004\":\"art:cher");
        QTest::newRow("not json") << QByteArray("this was never json");
        QTest::newRow("random bytes") << QByteArray("\x89PNG\r\n\x1a\n\x00\x00\xff\xfe", 12);
        QTest::newRow("json but not an object") << QByteArray("[\"pinned\"]");
        QTest::newRow("empty file") << QByteArray();
    }

    void aCorruptFileIsKeptAndTheStoreStartsFresh()
    {
        QFETCH(QByteArray, content);
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        write(path, content);
        {
            Store store(path);
            QVERIFY(!store.isPinned("gen-0001"));
            QVERIFY(!store.setAsidePath().isEmpty());
            QVERIFY(store.setAsidePath().endsWith(".bad"));
            QVERIFY2(QFileInfo::exists(store.setAsidePath()), "the damaged file must still exist somewhere");
            QCOMPARE(readAll(store.setAsidePath()), content);
            // The person is told, once.
            const QList<Store::Notice> notices = store.takeNotices();
            QCOMPARE(notices.size(), 1);
            QCOMPARE(notices.first().kind, QStringLiteral("warning"));
            QVERIFY(store.takeNotices().isEmpty());
            // And it works as a store from there on.
            store.setPinned("fresh", true);
            QVERIFY(store.flush());
        }
        Store again(path);
        QVERIFY(again.isPinned("fresh"));
        QVERIFY(again.takeNotices().isEmpty());
    }

    void aSecondCorruptFileDoesNotOverwriteTheFirstCopy()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        write(path, "first damage");
        QString firstCopy;
        {
            Store store(path);
            firstCopy = store.setAsidePath();
            QVERIFY(!firstCopy.isEmpty());
            QVERIFY(store.flush());
        }
        write(path, "second damage");
        Store store(path);
        QVERIFY(!store.setAsidePath().isEmpty());
        QVERIFY(store.setAsidePath() != firstCopy);
        QCOMPARE(readAll(firstCopy), QByteArray("first damage"));
        QCOMPARE(readAll(store.setAsidePath()), QByteArray("second damage"));
    }

    void aMissingFileIsNotAProblem()
    {
        QTemporaryDir dir;
        Store store(dir.filePath("portal-library.json"));
        QVERIFY(store.takeNotices().isEmpty());
        QVERIFY(store.setAsidePath().isEmpty());
        QVERIFY(!QFileInfo::exists(dir.filePath("portal-library.json")));
    }

    void anUnwritableTargetIsReportedOnceAndRetried()
    {
        QTemporaryDir dir;
        // A file where the data folder should be: nothing can be written under it.
        const QString blocker = dir.filePath("data");
        write(blocker, "in the way");
        const QString path = blocker + "/portal-library.json";

        Store store(path);
        store.setPinned("a", true);
        QVERIFY(store.isDirty());
        QVERIFY(!store.flush());
        QVERIFY2(store.isDirty(), "a failed save must stay pending so it is tried again");
        QCOMPARE(store.takeNotices().size(), 1);
        QVERIFY(!store.flush());
        QVERIFY(store.takeNotices().isEmpty());  // not once per attempt

        // The folder becomes writable: the same pending change goes out.
        QVERIFY(QFile::remove(blocker));
        QVERIFY(QDir().mkpath(blocker));
        QVERIFY(store.flush());
        QVERIFY(!store.isDirty());
        Store again(path);
        QVERIFY(again.isPinned("a"));
    }

    void aChangeIsSavedByItselfAMomentLater()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        Store store(path);
        store.setPinned("soon", true);
        store.setPinned("later", true);
        // Written on a worker once the timer runs out; nothing is written before.
        QVERIFY(!QFile::exists(path));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(path) && !store.isDirty(), 5000);
        QTRY_COMPARE_WITH_TIMEOUT(QJsonDocument::fromJson(readAll(path)).object()["pinned"].toArray().size(), 2, 5000);
        // A change while nothing is pending goes out too, and a flush on the way out waits for it.
        store.setPinned("third", true);
        QVERIFY(store.flush());
        Store again(path);
        QVERIFY(again.isPinned("third"));
    }

    void aReadOnlyFileFailsTheSaveWithoutLosingTheChange()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        write(path, "{\"version\":1,\"pinned\":[\"kept\"]}");
        QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::ReadUser));
        Store store(path);
        QVERIFY(store.isPinned("kept"));
        store.setPinned("new", true);
        const bool saved = store.flush();
        if (saved) {
            // A system that lets a read-only file be replaced; nothing to check beyond the data being there.
            QVERIFY(QJsonDocument::fromJson(readAll(path)).object()["pinned"].toArray().size() == 2);
            return;
        }
        QVERIFY(store.isDirty());
        QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser));
        QVERIFY(store.flush());
        Store again(path);
        QVERIFY(again.isPinned("kept"));
        QVERIFY(again.isPinned("new"));
    }

    void forgetOnlyTouchesTheOneInstance()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        Store store(path);
        Store::Details details;
        details.mcVersion = "1.20.1";
        for (const QString& id : QStringList{ "a", "b" }) {
            store.setPinned(id, true);
            store.setCover(id, "art:ocean");
            store.setDetails(id, details);
        }
        store.forget("a");
        QVERIFY(!store.isPinned("a"));
        QVERIFY(store.cover("a").isEmpty());
        QVERIFY(!store.hasDetails("a"));
        QVERIFY(store.isPinned("b"));
        QCOMPARE(store.cover("b"), QStringLiteral("art:ocean"));
        QVERIFY(store.hasDetails("b"));
    }

    void anInstanceThatIsNotThereKeepsEverything()
    {
        // Nothing in the store removes an entry by itself: only forget() does, and
        // the library calls it for a delete the person asked for. Closing and
        // reopening the store with no mention of an instance keeps what it knew.
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        {
            Store store(path);
            store.setPinned("away", true);
            store.setCover("away", "art:nether");
            Store::Details details;
            details.mcVersion = "1.19.4";
            store.setDetails("away", details);
        }
        {
            Store store(path);  // a run in which the instance was never listed
            store.setPinned("other", true);
        }
        Store store(path);
        QVERIFY(store.isPinned("away"));
        QCOMPARE(store.cover("away"), QStringLiteral("art:nether"));
        QVERIFY(store.hasDetails("away"));
    }

    void entryAndRestoreGiveEverythingBack()
    {
        QTemporaryDir dir;
        Store store(dir.filePath("portal-library.json"));
        Store::Details details;
        details.mcVersion = "1.21";
        details.loader = "Quilt";
        store.setPinned("a", true);
        store.setCover("a", "art:savanna");
        store.setDetails("a", details);
        const Store::Entry entry = store.entry("a");
        store.forget("a");
        QVERIFY(!store.isPinned("a"));
        store.restore("a", entry);
        QVERIFY(store.isPinned("a"));
        QCOMPARE(store.cover("a"), QStringLiteral("art:savanna"));
        QCOMPARE(store.details("a").loader, QStringLiteral("Quilt"));
    }

    void renameGroupMovesTheStyle()
    {
        QTemporaryDir dir;
        Store store(dir.filePath("portal-library.json"));
        store.setGroupStyle("Old", { "star", "#ffffff" });
        store.renameGroup("Old", "New");
        QCOMPARE(store.groupStyle("New").icon, QStringLiteral("star"));
        QVERIFY(store.groupStyle("Old").icon.isEmpty());
        store.renameGroup("New", QString());
        QVERIFY(store.groupStyle("New").icon.isEmpty());
    }

    void changesAreWrittenAfterAMoment()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        Store store(path);
        store.setPinned("a", true);
        QVERIFY(!QFileInfo::exists(path));
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(path), 3000);
        QVERIFY(!store.isDirty());
    }
};

QTEST_GUILESS_MAIN(ShellStoreTest)

#include "ShellStore_test.moc"
