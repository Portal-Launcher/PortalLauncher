// SPDX-License-Identifier: GPL-3.0-only
// Housekeeping may only ever remove what Portal fetched, still is as it was fetched, and nothing has needed for two weeks.
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "care/GameLedger.h"
#include "care/TidyFiles.h"

using namespace Care;
using Thing = GameLedger::Thing;

class HousekeepingTest : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;

    QString at(const QString& path) const { return m_dir->path() + QLatin1Char('/') + path; }
    QString write(const QString& path, const QByteArray& bytes, int daysOld = 0) const
    {
        const QString full = at(path);
        QDir().mkpath(QFileInfo(full).path());
        QFile file(full);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size())
            return {};
        file.flush();
        if (daysOld > 0)
            file.setFileTime(QDateTime::currentDateTime().addDays(-daysOld), QFileDevice::FileModificationTime);
        return full;
    }
    static QString sha1(const QByteArray& bytes) { return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex()); }
    static Need need(const QString& path, const QByteArray& bytes = "x") { return { Need::Kind::File, path, {}, sha1(bytes), "https://example.org/x", 1 }; }
    static Home home(const QString& stamp, const QList<Need>& needs, const QList<int>& majors = { 21 }) { return { "An instance", stamp, needs, majors, {} }; }
    static Thing thing(Thing::Kind kind, const QString& path, const QString& sum) { return { kind, path, {}, sum, "https://example.org/x", 0, 0, QuietDays, 0 }; }
    static QStringList paths(const QList<Thing>& things)
    {
        QStringList out;
        for (const Thing& one : things)
            out.append(one.path);
        return out;
    }
    static QByteArray index(const QStringList& hashes)
    {
        QJsonObject objects;
        for (const QString& hash : hashes)
            objects.insert("sounds/" + hash, QJsonObject{ { "hash", hash }, { "size", 3 } });
        return QJsonDocument(QJsonObject{ { "objects", objects } }).toJson();
    }

   private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
    }

    // ---- What is needed

    void onlyAfterTwoWeeksOfLooking()
    {
        GameLedger ledger;
        ledger.saw("/a", home("1", { need("libraries/old.jar"), need("libraries/both.jar") }));
        ledger.saw("/a", home("2", { need("libraries/both.jar") }));
        for (int day = 1; day < QuietDays; day++) {
            ledger.looked(100 + day, {});
            ledger.looked(100 + day, {});  // a second look on the same day is no second day
            QVERIFY(ledger.due().isEmpty());
            QCOMPARE(paths(ledger.waiting()), QStringList{ "libraries/old.jar" });
        }
        // Portal was closed for a year: that is one day more, not 365.
        ledger.looked(100 + 365, {});
        QCOMPARE(paths(ledger.due()), QStringList{ "libraries/old.jar" });
        // Needed again on the last day.
        ledger.saw("/b", home("3", { need("libraries/old.jar") }));
        ledger.looked(100 + 366, {});
        QVERIFY(ledger.due().isEmpty());
        QVERIFY(ledger.waiting().isEmpty());
    }

    void aClockSetBackCountsNothing()
    {
        GameLedger ledger;
        ledger.saw("/a", home("1", { need("libraries/old.jar") }));
        ledger.saw("/a", home("2", {}));
        for (int i = 0; i < 40; i++)
            ledger.looked(500 - i, {});
        QVERIFY(ledger.due().isEmpty());
        QCOMPARE(ledger.waiting().first().quiet, 1);
    }

    // On a drive that is not plugged in: it still needs its files, for as long as it takes.
    void anInstanceThatIsNotThereStillCounts()
    {
        GameLedger ledger;
        ledger.saw("/usb/a", home("1", { need("libraries/a.jar") }, { 8 }));
        ledger.sawJava({ { Thing::Kind::Java, "java/eight", "Java 8", "p", {}, 1, 8, 0, 0 } });
        for (int day = 1; day < 60; day++)
            ledger.looked(day, {});
        QVERIFY(ledger.due().isEmpty());
        QCOMPARE(ledger.away({ "/c" }), QStringList{ "An instance" });
        // Deleted in Portal is something else.
        ledger.forget("/usb/a");
        for (int day = 60; day < 60 + QuietDays; day++)
            ledger.looked(day, {});
        QCOMPARE(paths(ledger.due()), QStringList({ "java/eight", "libraries/a.jar" }));
    }

    void aRenamedFolderIsTheSameInstance()
    {
        GameLedger ledger;
        ledger.saw("/a", home("1", { need("libraries/a.jar") }));
        ledger.settle({ { "/other", "2" } });
        QCOMPARE(ledger.away({ "/other" }).size(), 1);
        ledger.settle({ { "/renamed", "1" } });
        QVERIFY(ledger.away({ "/renamed" }).isEmpty());
    }

    void javaStaysWhileAnythingCouldUseIt()
    {
        const Thing java{ Thing::Kind::Java, "java/seventeen", "Java 17", "p", {}, 1, 17, 0, 0 };
        const auto quietAfter = [&java](const Home& one, const QStringList& chosen) {
            GameLedger ledger;
            ledger.saw("/a", one);
            ledger.sawJava({ java });
            for (int day = 1; day <= QuietDays; day++)
                ledger.looked(day, chosen);
            return !ledger.due().isEmpty();
        };
        QVERIFY(quietAfter(home("1", {}, { 21 }), {}));
        QVERIFY(!quietAfter(home("1", {}, { 17, 21 }), {}));
        QVERIFY(!quietAfter(home("1", {}, {}), {}));  // nobody says what it runs on
        QVERIFY(!quietAfter(home("1", {}, { 21 }), { "java/seventeen/bin/javaw.exe" }));
        QVERIFY(!quietAfter(home("1", {}, { 21 }), { "{\"/a\":\"C:/Portal/java/seventeen/bin/java\"}" }));
        Home picked = home("1", {}, { 21 });
        picked.java = "C:\\Portal\\java\\seventeen\\bin\\javaw.exe";
        QVERIFY(!quietAfter(picked, {}));
    }

    void itRemembers()
    {
        GameLedger ledger;
        ledger.saw("/a", home("1", { need("libraries/a.jar"), need("libraries/b.jar") }));
        ledger.saw("/b", home("2", { need("libraries/b.jar") }));
        ledger.forget("/a");
        ledger.looked(7, {});
        GameLedger later;
        const QJsonObject json = QJsonDocument::fromJson(QJsonDocument(ledger.toJson()).toJson()).object();
        QVERIFY(later.fromJson(json));
        QVERIFY(later.knows("/b", "2"));
        QCOMPARE(paths(later.waiting()), QStringList{ "libraries/a.jar" });
        later.looked(7, {});
        QCOMPARE(later.waiting().first().quiet, 1);
        // A list cut short would make needed files look unneeded: it is not taken.
        QJsonObject broken = json;
        broken["things"] = QJsonArray{};
        QVERIFY(!later.fromJson(broken));
        QVERIFY(later.knows("/b", "2"));
        QVERIFY(!later.fromJson({}));
    }

    // ---- What goes

    void onlyWhatItFetched()
    {
        Gate gate;
        Freed freed;
        write("libraries/org/a/1/a-1.jar", "as fetched");
        const Thing a = thing(Thing::Kind::File, "libraries/org/a/1/a-1.jar", sha1("as fetched"));
        // Somebody changed it.
        write("libraries/org/b/1/b-1.jar", "patched by hand");
        QCOMPARE(removeFile(m_dir->path(), thing(Thing::Kind::File, "libraries/org/b/1/b-1.jar", sha1("as fetched")), gate, freed), Outcome::NotOurs);
        // No address, no way back.
        Thing lost = a;
        lost.url.clear();
        QCOMPARE(removeFile(m_dir->path(), lost, gate, freed), Outcome::NotOurs);
        QCOMPARE(freed.files, 0);
        QCOMPARE(removeFile(m_dir->path(), a, gate, freed), Outcome::Removed);
        QCOMPARE(freed.bytes, 10);
        QVERIFY(!QDir(at("libraries/org/a")).exists());
        QVERIFY(QFile::exists(at("libraries/org/b/1/b-1.jar")));
        QVERIFY(QDir(at("libraries")).exists());
        QCOMPARE(removeFile(m_dir->path(), a, gate, freed), Outcome::NotThere);
    }

    void neverOutsideItsFolders()
    {
        Gate gate;
        Freed freed;
        write("instances/a/minecraft/mods/mine.jar", "mine");
        write("instances/a/minecraft/saves/World/level.dat", "mine");
        QVERIFY(QDir().mkpath(at("libraries")));
        for (const char* path : { "instances/a/minecraft/mods/mine.jar", "libraries/../instances/a/minecraft/mods/mine.jar", "libraries/./../instances/a/minecraft/saves/World/level.dat" })
            QCOMPARE(removeFile(m_dir->path(), thing(Thing::Kind::File, path, sha1("mine")), gate, freed), Outcome::NotOurs);
        QCOMPARE(removeFile(m_dir->path(), thing(Thing::Kind::File, at("instances/a/minecraft/mods/mine.jar"), sha1("mine")), gate, freed), Outcome::NotOurs);
        QVERIFY(QFile::exists(at("instances/a/minecraft/mods/mine.jar")));
        QVERIFY(QFile::exists(at("instances/a/minecraft/saves/World/level.dat")));
    }

    void neverThroughALink()
    {
        write("elsewhere/a.jar", "same bytes");
        QDir().mkpath(at("libraries"));
#ifdef Q_OS_WIN
        // A folder link needs no rights there.
        const int made = QProcess::execute("cmd", { "/c", "mklink", "/J", QDir::toNativeSeparators(at("libraries/org")), QDir::toNativeSeparators(at("elsewhere")) });
        QCOMPARE(made, 0);
#else
        QVERIFY(QFile::link(at("elsewhere"), at("libraries/org")));
#endif
        Gate gate;
        Freed freed;
        QCOMPARE(removeFile(m_dir->path(), thing(Thing::Kind::File, "libraries/org/a.jar", sha1("same bytes")), gate, freed), Outcome::NotOurs);
        // Nor when tidying a cache that leads somewhere else.
        write("elsewhere/old.png", "old", 400);
        QCOMPARE(trim(at("libraries/org"), 30, 0, gate).files, 0);
        QCOMPARE(trim(at("libraries"), 30, 0, gate).files, 0);
        QVERIFY(QFile::exists(at("elsewhere/a.jar")));
        QVERIFY(QFile::exists(at("elsewhere/old.png")));
        // The link itself is taken down before the folder it is in is cleared away.
        QVERIFY(QDir().rmdir(at("libraries/org")) || QFile::remove(at("libraries/org")));
    }

    void soundsOnAnotherListStay()
    {
        const QString one(40, QLatin1Char('a')), both(40, QLatin1Char('b')), stray(40, QLatin1Char('c'));
        for (const QString& hash : { one, both, stray })
            write("assets/objects/" + hash.left(2) + "/" + hash, "snd");
        const QByteArray old = index({ one, both });
        write("assets/indexes/5.json", old);
        write("assets/indexes/17.json", index({ both }));
        Gate gate;
        Freed freed;
        // A list that cannot be read may name any of them.
        write("assets/indexes/19.json", "{ cut sho");
        QCOMPARE(removeAssets(m_dir->path(), thing(Thing::Kind::Assets, "assets/indexes/5.json", sha1(old)), gate, freed), Outcome::Stuck);
        QCOMPARE(freed.files, 0);
        QVERIFY(QFile::remove(at("assets/indexes/19.json")));
        QCOMPARE(removeAssets(m_dir->path(), thing(Thing::Kind::Assets, "assets/indexes/5.json", sha1(old)), gate, freed), Outcome::Removed);
        QVERIFY(!QFile::exists(at("assets/objects/aa/" + one)));
        QVERIFY(QFile::exists(at("assets/objects/bb/" + both)));
        // On no list at all: Portal does not know where it is from.
        QVERIFY(QFile::exists(at("assets/objects/cc/" + stray)));
        QVERIFY(!QFile::exists(at("assets/indexes/5.json")));
    }

    void nothingGoesOnceAGameStarts()
    {
        write("libraries/a.jar", "a");
        write("cache/pictures/old", "old", 400);
        Gate gate;
        gate.close();
        Freed freed;
        QCOMPARE(removeFile(m_dir->path(), thing(Thing::Kind::File, "libraries/a.jar", sha1("a")), gate, freed), Outcome::Stopped);
        QCOMPARE(trim(at("cache"), 30, 0, gate).files, 0);
        QVERIFY(QFile::exists(at("libraries/a.jar")));
        QVERIFY(QFile::exists(at("cache/pictures/old")));
    }

    void oldDownloadsAndTheOldestPictures()
    {
        write("cache/a/old.zip", "12345", 40);
        write("cache/a/new.zip", "12345", 3);
        for (int i = 0; i < 5; i++)
            write("cache/b/" + QString::number(i), "1234567890", 10 - i);
        Gate gate;
        QCOMPARE(trim(at("cache/a"), 30, 0, gate).files, 1);
        QVERIFY(QFile::exists(at("cache/a/new.zip")));
        const Freed freed = trim(at("cache/b"), 30, 25, gate);
        QCOMPARE(freed.files, 3);
        QCOMPARE(freed.bytes, 30);
        QVERIFY(QFile::exists(at("cache/b/4")));
        QVERIFY(!QFile::exists(at("cache/b/0")));
        // Discover's last front page and the pages somebody opened stay, and only right where they are.
        write("cache/d/front-mod.json", "12345", 90);
        write("cache/d/projects/p_1.bin", "12345", 90);
        write("cache/d/other/front-1", "12345", 90);
        QCOMPARE(trim(at("cache/d"), 30, 0, gate, { "front", "projects" }).files, 1);
        QVERIFY(QFile::exists(at("cache/d/front-mod.json")));
        QVERIFY(QFile::exists(at("cache/d/projects/p_1.bin")));
    }

    void onlyAJavaNobodyChanged()
    {
        const auto java = [this](const QString& name) {
            write("java/" + name + "/bin/java.exe", "program");
            write("java/" + name + "/lib/security/cacerts", "certificates");
            write("java/" + name + "/release", "JAVA_VERSION=\"17.0.9\"\nIMPLEMENTOR=\"Eclipse Adoptium\"\n");
        };
        java("fetched");
        java("changed");
        java("put-there");
        markJava(at("java/fetched"));
        markJava(at("java/changed"));
        // A certificate of their own.
        write("java/changed/lib/security/cacerts", "certificates and mine");
        const QList<Thing> marked = markedJava(at("java"), "java");
        QCOMPARE(paths(marked), QStringList{ "java/fetched" });
        QCOMPARE(marked.first().major, 17);
        Gate gate;
        Freed freed;
        Thing changed = marked.first();
        changed.path = "java/changed";
        QCOMPARE(removeJava(m_dir->path(), changed, gate, freed), Outcome::NotOurs);
        QCOMPARE(removeJava(m_dir->path(), marked.first(), gate, freed), Outcome::Removed);
        QVERIFY(!QDir(at("java/fetched")).exists());
        QVERIFY(QFile::exists(at("java/changed/bin/java.exe")));
        QVERIFY(QFile::exists(at("java/put-there/bin/java.exe")));
    }

    void theStampFollowsWhatItIsMadeOf()
    {
        write("i/mmc-pack.json", R"({"components":[{"uid":"net.minecraft","version":"1.21"}]})");
        const QString first = stampOf(at("i"), at("meta"));
        QVERIFY(!first.isEmpty());
        QCOMPARE(stampOf(at("i"), at("meta")), first);
        write("meta/net.minecraft/1.21.json", "{}");
        const QString second = stampOf(at("i"), at("meta"));
        QVERIFY(second != first);
        write("i/patches/custom.json", "{}");
        QVERIFY(stampOf(at("i"), at("meta")) != second);
        QVERIFY(stampOf(at("nothing"), at("meta")).isEmpty());
        write("i/mmc-pack.json", "half a fi");
        QVERIFY(stampOf(at("i"), at("meta")).isEmpty());
    }
};

QTEST_GUILESS_MAIN(HousekeepingTest)

#include "Housekeeping_test.moc"
