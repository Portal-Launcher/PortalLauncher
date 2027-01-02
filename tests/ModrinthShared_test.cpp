// SPDX-License-Identifier: GPL-3.0-only
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "archive/ArchiveWriter.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "modplatform/modrinth/shared/ModrinthSharedSettle.h"
#include "modplatform/modrinth/shared/PackQuestion.h"
#include "minecraft/FolderSwap.h"
#include "modplatform/modrinth/shared/ModrinthSharedTurn.h"

using namespace ModrinthShared;

class ModrinthSharedTest : public QObject {
    Q_OBJECT

    static QString sha1(const QByteArray& bytes) { return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex()); }
    static void put(const QString& path, const QByteArray& bytes)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(bytes);
    }
    static void jar(const QString& path, const QByteArray& id, const QByteArray& name)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        MMCZip::ArchiveWriter zip(path);
        QVERIFY(zip.open());
        QVERIFY(zip.addFile("fabric.mod.json", R"({"schemaVersion":1,"id":")" + id + R"(","name":")" + name + R"(","version":"1"})"));
        QVERIFY(zip.close());
    }

   private slots:
    void test_parseInviteRef_data()
    {
        QTest::addColumn<QString>("ref");
        QTest::addColumn<QString>("expected");

        QTest::newRow("bare id") << "abc123" << "abc123";
        QTest::newRow("bare id trimmed") << "  abc123  " << "abc123";
        QTest::newRow("full link") << "https://modrinth.com/share/xYz09" << "xYz09";
        QTest::newRow("schemeless link") << "modrinth.com/share/abc" << "abc";
        QTest::newRow("www subdomain") << "https://www.modrinth.com/share/abc" << "abc";
        QTest::newRow("trailing slash") << "https://modrinth.com/share/abc/" << "abc";
        QTest::newRow("portal's own link") << "https://portallauncher.com/join/xYz09" << "xYz09";
        QTest::newRow("portal's link, schemeless") << "portallauncher.com/join/abc" << "abc";
        QTest::newRow("portal's link, www") << "https://www.portallauncher.com/join/abc" << "abc";
        QTest::newRow("portal's site, another page") << "https://portallauncher.com/help/abc" << "";
        QTest::newRow("portal's site, too deep") << "https://portallauncher.com/join/abc/def" << "";
        QTest::newRow("portal host suffix trick") << "https://portallauncher.com.evil.example/join/abc" << "";
        QTest::newRow("other host") << "https://example.com/share/abc" << "";
        QTest::newRow("host suffix trick") << "https://notmodrinth.com/share/abc" << "";
        QTest::newRow("host prefix trick") << "https://modrinth.com.evil.example/share/abc" << "";
        QTest::newRow("no id after share") << "https://modrinth.com/share/" << "";
        QTest::newRow("no share segment") << "https://modrinth.com/mod/sodium" << "";
        QTest::newRow("bad characters") << "abc$123" << "";
        QTest::newRow("path traversal") << "../abc" << "";
        QTest::newRow("too long") << QString(65, 'a') << "";
        QTest::newRow("empty") << "" << "";
    }

    void test_parseInviteRef()
    {
        QFETCH(QString, ref);
        QFETCH(QString, expected);
        QCOMPARE(parseInviteRef(ref), expected);
    }

    void test_isTrustedDownloadUrl_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("trusted");

        QTest::newRow("modrinth cdn") << "https://cdn.modrinth.com/data/AANobbMI/versions/x/sodium.jar" << true;
        QTest::newRow("modrinth apex") << "https://modrinth.com/x.jar" << true;
        QTest::newRow("service bucket")
            << "https://shared-instances.9ddae624c98677d68d93df6e524a6061.r2.cloudflarestorage.com/pKjQg68h/0/AE2-Things.jar?"
               "x-id=GetObject&X-Amz-Algorithm=AWS4-HMAC-SHA256&X-Amz-Signature=abc"
            << true;
        QTest::newRow("plain http") << "http://cdn.modrinth.com/x.jar" << false;
        QTest::newRow("host suffix trick") << "https://notmodrinth.com/x.jar" << false;
        QTest::newRow("host prefix trick") << "https://cdn.modrinth.com.evil.example/x.jar" << false;
        QTest::newRow("other bucket") << "https://evil.9ddae624c98677d68d93df6e524a6061.r2.cloudflarestorage.com/x.jar" << false;
        QTest::newRow("bucket without account") << "https://shared-instances.r2.cloudflarestorage.com/x.jar" << false;
        QTest::newRow("bucket prefix trick") << "https://shared-instances.abcdef0123456789.r2.cloudflarestorage.com.evil.example/x.jar"
                                             << false;
        QTest::newRow("empty") << "" << false;
    }

    void test_isTrustedDownloadUrl()
    {
        QFETCH(QString, url);
        QFETCH(bool, trusted);
        QCOMPARE(isTrustedDownloadUrl(QUrl(url)), trusted);
    }

    void test_attachmentRoundTrip()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());

        Attachment att;
        att.id = "a1B2c3";
        att.role = "owner";
        att.appliedVersion = 7;
        att.configSpec = "config/,options.txt";
        att.autoPush = true;
        att.iconSha1 = "0123456789abcdef0123456789abcdef01234567";
        att.iconCheckedAt = 1755000000;
        att.lastChangeLog = QStringList{ "Added Sodium", "Removed OptiFine" };
        att.lastChangeVersion = 6;
        att.lastInviteLink = "https://modrinth.com/share/xYz09";
        att.optionalProjects = QStringList{ "AANobbMI" };
        att.optionalFiles = QStringList{ "extra-mod.jar" };
        att.leftOut = QStringList{ "gu7yAYhd", "backups.jar" };
        att.disabledOptional = QStringList{ "AANobbMI" };
        ManagedFile mf;
        mf.rel = "mods/sodium.jar";
        mf.sha1 = "da39a3ee5e6b4b0d3255bfef95601890afd80709";
        mf.size = 12345;
        mf.source = "modrinth:abcd1234";
        mf.optionalKey = "AANobbMI";
        mf.modId = "sodium";
        mf.link = "https://cdn.modrinth.com/shared/1/sodium.jar";
        att.managedFiles.append(mf);
        att.configHashes.insert("sodium.json", mf.sha1);
        att.managedConfigs.append("config/sodium.json");

        QVERIFY(att.save(root.path()));
        auto loaded = Attachment::load(root.path());
        QVERIFY(loaded.has_value());

        QCOMPARE(loaded->id, att.id);
        QCOMPARE(loaded->role, att.role);
        QCOMPARE(loaded->appliedVersion, att.appliedVersion);
        QCOMPARE(loaded->configSpec, att.configSpec);
        QCOMPARE(loaded->autoPush, att.autoPush);
        QCOMPARE(loaded->iconSha1, att.iconSha1);
        QCOMPARE(loaded->iconCheckedAt, att.iconCheckedAt);
        QCOMPARE(loaded->lastChangeLog, att.lastChangeLog);
        QCOMPARE(loaded->lastChangeVersion, att.lastChangeVersion);
        QCOMPARE(loaded->lastInviteLink, att.lastInviteLink);
        QCOMPARE(loaded->optionalProjects, att.optionalProjects);
        QCOMPARE(loaded->optionalFiles, att.optionalFiles);
        QCOMPARE(loaded->leftOut, att.leftOut);
        QCOMPARE(loaded->disabledOptional, att.disabledOptional);
        QCOMPARE(loaded->managedConfigs, att.managedConfigs);
        QCOMPARE(loaded->managedFiles.size(), 1);
        QCOMPARE(loaded->managedFiles[0].rel, mf.rel);
        QCOMPARE(loaded->managedFiles[0].sha1, mf.sha1);
        QCOMPARE(loaded->managedFiles[0].size, mf.size);
        QCOMPARE(loaded->managedFiles[0].source, mf.source);
        QCOMPARE(loaded->managedFiles[0].optionalKey, mf.optionalKey);
        QCOMPARE(loaded->managedFiles[0].modId, mf.modId);
        QCOMPARE(loaded->managedFiles[0].link, mf.link);
        QCOMPARE(loaded->configHashes, att.configHashes);
    }

    void test_whoseConfigIsPlayed()
    {
        // never touched here, or never there: the pack's
        QCOMPARE(chooseConfig("a", "a", "b"), ConfigChoice::Pack);
        QCOMPARE(chooseConfig("a", "", "b"), ConfigChoice::Pack);
        QCOMPARE(chooseConfig("", "", "b"), ConfigChoice::Pack);
        // from a Portal that did not note what the pack wrote: it may be the player's, so it is not lost
        QCOMPARE(chooseConfig("", "x", "b"), ConfigChoice::PackOverOwn);
        QCOMPARE(chooseConfig("", "b", "b"), ConfigChoice::Same);
        // changed or deleted by the player, and the owner left it alone
        QCOMPARE(chooseConfig("a", "mine", "a"), ConfigChoice::Player);
        QCOMPARE(chooseConfig("a", "", "a"), ConfigChoice::Player);
        // changed by both
        QCOMPARE(chooseConfig("a", "mine", "b"), ConfigChoice::PackOverOwn);
        // both made the same change
        QCOMPARE(chooseConfig("a", "b", "b"), ConfigChoice::Same);
    }

    void test_settlesWithWhatThePlayerDid()
    {
        QTemporaryDir dir;
        const QString root = dir.path() + "/game";
        const QString in = dir.path() + "/in";
        // the pack has Sodium 0.6 now; the player had put 0.5 in themselves, and a minimap
        jar(in + "/sodium-0.6.jar", "sodium", "Sodium");
        jar(root + "/mods/sodium-0.5.jar", "Sodium", "Sodium");
        jar(root + "/mods/minimap.jar", "xaerominimap", "Xaero's Minimap");
        // an optional mod that is switched off, with the player's own build of it beside it
        jar(root + "/mods/iris.jar.disabled", "iris", "Iris");
        jar(root + "/mods/iris-mine.jar", "iris", "Iris");
        // two that leave: one as the pack wrote it, one the player swapped for something else
        put(root + "/mods/gone.jar", "gone");
        put(root + "/mods/kept.jar", "not what the pack wrote");
        // an upload under a name that was there before, with other bytes, and one that is the same
        put(root + "/mods/custom.jar", "old bytes");
        put(in + "/custom.jar", "new bytes");
        put(root + "/mods/same.jar", "same bytes");
        put(in + "/same.jar", "same bytes");
        put(in + "/config/deep/a.toml", "owner's new");
        put(in + "/config/b.toml", "b");
        put(root + "/config/deep/a.toml", "owner's old");
        put(root + "/config/b.toml", "mine");

        SettleQuestion question;
        question.gameRoot = root;
        question.mods = { { "mods/sodium-0.6.jar", in + "/sodium-0.6.jar", "", false, true, false },
                          { "mods/iris.jar", root + "/mods/iris.jar.disabled", "iris", false, false, true },
                          { "mods/custom.jar", in + "/custom.jar", "", true, true, false },
                          { "mods/same.jar", in + "/same.jar", "", true, true, false } };
        question.leaving = { { "mods/gone.jar", sha1("gone") }, { "mods/kept.jar", sha1("kept") } };
        question.configFolder = in + "/config";
        question.configBefore = { { "deep/a.toml", sha1("owner's old") }, { "b.toml", sha1("b") } };

        const SettleAnswer answer = settle(question);
        QCOMPARE(answer.modIds.value("mods/sodium-0.6.jar"), QStringLiteral("sodium"));
        QCOMPARE(answer.doubles.size(), 1);
        QCOMPARE(answer.doubles[0].rel, QStringLiteral("mods/sodium-0.5.jar"));
        QCOMPARE(answer.doubles[0].name, QStringLiteral("Sodium"));
        QCOMPARE(answer.keep, QStringList{ "mods/kept.jar" });
        QCOMPARE(answer.unverified, QStringList{ "mods/custom.jar" });
        QCOMPARE(answer.sha1s.value("mods/custom.jar"), sha1("new bytes"));
        QCOMPARE(answer.configs.size(), 2);
        QCOMPARE(answer.configs[0].rel, QStringLiteral("b.toml"));
        QCOMPARE(answer.configs[0].choice, ConfigChoice::Player);
        QCOMPARE(answer.configs[1].rel, QStringLiteral("deep/a.toml"));
        QCOMPARE(answer.configs[1].choice, ConfigChoice::Pack);

        // The player opens a settings file while they are being asked: what was decided about it is no longer so.
        QVERIFY(stillSo(root, answer));
        put(root + "/config/deep/a.toml", "changed while asked");
        QVERIFY(!stillSo(root, answer));
        const SettleAnswer again = settle(question);
        QCOMPARE(again.configs[1].choice, ConfigChoice::PackOverOwn);
        QVERIFY(stillSo(root, again));
        // Also a file that was not there before, and one that is switched off.
        put(root + "/config/b.toml", "mine, and longer");
        QVERIFY(!stillSo(root, again));
        const SettleAnswer third = settle(question);
        QVERIFY(QFile::rename(root + "/mods/custom.jar", root + "/mods/custom.jar.disabled"));
        QVERIFY(!stillSo(root, third));
    }

    // Whatever a new version does that nobody has checked, or to the player's own files, is in the question.
    void test_theQuestionNamesEverything()
    {
        PackQuestion question;
        question.changes = { "Updated: Sodium" };
        QVERIFY(question.nothing());
        question.settings = 2;
        QVERIFY(!question.nothing());
        QVERIFY(question.title().contains("config files"));
        QVERIFY(question.detail().contains("2 config files"));
        question.ownSettings = 1;
        QVERIFY(question.detail().contains("backups"));
        question.files = { "secret.jar" };
        question.own = { "mine.jar" };
        question.doubles = { "Sodium" };
        QVERIFY(question.title().contains("1 file"));
        QVERIFY(question.detail().contains("config files"));
        QCOMPARE(question.rows().size(), 3);
        QCOMPARE(question.lines().first(), QStringLiteral("secret.jar"));
        for (const QStringList& one : { QStringList{ "mine.jar" }, QStringList{ "other.jar" } }) {
            PackQuestion alone;
            alone.own = one;
            QVERIFY(!alone.nothing());
            PackQuestion twice;
            twice.doubles = one;
            QVERIFY(!twice.nothing());
        }
    }

    void test_readsTheUploadHashes()
    {
        const QString good(40, 'a');
        const QByteArray meta = QString(R"({"format":1,"hashes":{"mod/x.jar":"%1","mod/y.jar":"short","mod/z.jar":5}})").arg(good).toUtf8();
        QCOMPARE(uploadHashes(meta), (QHash<QString, QString>{ { "mod/x.jar", good } }));
        QVERIFY(uploadHashes("not json").isEmpty());
        QVERIFY(uploadHashes(R"({"format":1})").isEmpty());
    }

    void test_settlesWhatIsOffReplacedOrGone()
    {
        QTemporaryDir dir;
        const QString root = dir.path() + "/game";
        const QString in = dir.path() + "/in";
        // switched off by the player, and the pack has the next version under another name
        jar(root + "/mods/heavy-1.jar.disabled", "heavy", "Heavy");
        jar(in + "/heavy-2.jar", "heavy", "Heavy");
        // the same mod in a new file is no loss for a world; one the pack drops is, unless it was off
        jar(root + "/mods/create-5.jar", "create", "Create");
        jar(in + "/create-6.jar", "create", "Create");
        jar(root + "/mods/farmers.jar", "farmers", "Farmers");
        jar(root + "/mods/unused.jar.disabled", "unused", "Unused");
        // under the pack's name: something of the player's own, what the pack wrote, and what nobody can tell
        put(root + "/mods/swapped.jar", "the player's build");
        put(in + "/swapped.jar", "the owner's next");
        put(root + "/mods/plain.jar", "the owner's last");
        put(in + "/plain.jar", "the owner's next");
        put(root + "/mods/older.jar", "who knows");
        put(in + "/older.jar", "the owner's next");
        // never in the pack until now, and the player has one of that name
        put(root + "/resourcepacks/mine.zip", "mine");
        put(in + "/mine.zip", "theirs");
        // no id to know it by, and off under the same name
        put(root + "/resourcepacks/dark.zip.disabled", "dark 1");
        put(in + "/dark.zip", "dark 2");
        put(in + "/config/run.bat", "no");
        put(in + "/config/ok.toml", "yes");

        SettleQuestion question;
        question.gameRoot = root;
        question.mods = { { "mods/heavy-2.jar", in + "/heavy-2.jar", "", false, true, false },
                          { "mods/create-6.jar", in + "/create-6.jar", "", false, true, false },
                          { "mods/swapped.jar", in + "/swapped.jar", "", false, true, false },
                          { "mods/plain.jar", in + "/plain.jar", "", false, true, false },
                          { "mods/older.jar", in + "/older.jar", "", false, true, false },
                          { "resourcepacks/mine.zip", in + "/mine.zip", "", false, true, false },
                          { "resourcepacks/dark.zip", in + "/dark.zip", "", false, true, false } };
        question.idsBefore = { { "mods/heavy-1.jar", "" },   { "mods/create-5.jar", "create" }, { "mods/farmers.jar", "farmers" }, { "mods/unused.jar", "unused" },
                               { "mods/swapped.jar", "" }, { "mods/plain.jar", "" },          { "mods/older.jar", "" },
                               { "resourcepacks/dark.zip", "" } };
        question.sha1Before = { { "mods/swapped.jar", sha1("the owner's last") }, { "mods/plain.jar", sha1("the owner's last") }, { "resourcepacks/dark.zip", sha1("dark 1") } };
        question.leaving = { { "mods/heavy-1.jar", "" }, { "mods/create-5.jar", "" }, { "mods/farmers.jar", "" }, { "mods/unused.jar", "" } };
        question.configFolder = in + "/config";

        const SettleAnswer answer = settle(question);
        QCOMPARE(answer.keepOff, (QStringList{ "mods/heavy-2.jar", "resourcepacks/dark.zip" }));
        QCOMPARE(answer.gone, QStringList{ "mods/farmers.jar" });
        QCOMPARE(answer.own, (QStringList{ "mods/swapped.jar", "resourcepacks/mine.zip" }));
        QCOMPARE(answer.refused, QStringList{ "run.bat" });
        QCOMPARE(answer.configs.size(), 1);
    }

    // Play pressed while the Friends page updates the pack.
    void test_oneAtATimeOnAPack()
    {
        PackTurn* turn = PackTurn::get();
        QStringList went;
        auto* first = new QObject(this);
        auto* second = new QObject(this);
        auto* gone = new QObject(this);
        QObject other;
        QObject third;
        QVERIFY(!turn->take("C:/packs/a", first, [&] { went << "first"; }));
        QVERIFY(turn->busy("C:/packs/a/"));
        QVERIFY(turn->take("C:/packs/a/", gone, [&] { went << "gone"; }));
        QVERIFY(turn->take("C:/packs/a", second, [&] { went << "second"; }));
        QVERIFY(turn->take("C:/packs/a", &third, [&] { went << "third"; }));
        // another pack is nobody's business here
        QVERIFY(!turn->take("C:/packs/b", &other, [&] { went << "other"; }));
        delete gone;
        QCOMPARE(went, (QStringList{ "first", "other" }));

        turn->done(first);
        QTRY_COMPARE(went, (QStringList{ "first", "other", "second" }));
        // cancelled without a word
        delete second;
        QTRY_COMPARE(went, (QStringList{ "first", "other", "second", "third" }));
        turn->done(&third);
        turn->done(&other);
        QTRY_VERIFY(!turn->busy("C:/packs/a"));
        delete first;
    }

    // An update of the whole instance is putting its files in place while the shared pack wants to.
    void test_waitsWhileTheFilesAreBeingSwapped()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        PackTurn* turn = PackTurn::get();
        QVERIFY(FolderSwap::claim(root));
        QStringList went;
        auto* who = new QObject(this);
        QVERIFY(turn->take(root, who, [&] { went << "pack"; }));
        QTest::qWait(400);
        QVERIFY(went.isEmpty());
        FolderSwap::release(root);
        QTRY_COMPARE_WITH_TIMEOUT(went, QStringList{ "pack" }, 5000);
        QVERIFY(turn->busy(root));
        turn->done(who);
        QTRY_VERIFY(!turn->busy(root));
        // Given up while it waited: nothing starts later.
        QVERIFY(FolderSwap::claim(root));
        QVERIFY(turn->take(root, who, [&] { went << "late"; }));
        delete who;
        FolderSwap::release(root);
        QTest::qWait(1500);
        QCOMPARE(went, QStringList{ "pack" });
        QVERIFY(!turn->busy(root));
    }

    void test_attachmentRejectsBadId()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());

        // A hand-edited or malicious id must never load: it ends up in
        // service URL paths and an icon filename.
        Attachment att;
        att.id = "../../etc";
        att.role = "member";
        QVERIFY(att.save(root.path()));
        QVERIFY(!Attachment::load(root.path()).has_value());
    }

    // Cut short by a power cut or a bad disk. Taken for "not shared", the next push would make a second pack.
    void test_attachmentDamaged()
    {
        QTemporaryDir root;
        Attachment att;
        att.id = "abcd1234";
        att.role = "owner";
        att.appliedVersion = 4;
        QVERIFY(att.save(root.path()));
        put(Attachment::filePath(root.path()), "{ \"id\": \"abc");
        QVERIFY(!Attachment::load(root.path()).has_value());
        QVERIFY(Attachment::unreadable(root.path()));

        // with one more save there is the one from before
        QFile::remove(Attachment::filePath(root.path()));
        QVERIFY(!Attachment::unreadable(root.path()));
        QVERIFY(att.save(root.path()));
        att.appliedVersion = 5;
        att.ended = true;
        QVERIFY(att.save(root.path()));
        QVERIFY(Attachment::load(root.path())->ended);
        put(Attachment::filePath(root.path()), QByteArray(200, '\0'));
        const auto back = Attachment::load(root.path());
        QVERIFY(back.has_value());
        QCOMPARE(back->id, att.id);
        QCOMPARE(back->appliedVersion, 4);
        // let go of, and not back by itself
        Attachment::remove(root.path());
        QVERIFY(!Attachment::load(root.path()).has_value());
    }

    void test_attachmentMissing()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QVERIFY(!Attachment::load(root.path()).has_value());
    }
};

QTEST_GUILESS_MAIN(ModrinthSharedTest)

#include "ModrinthShared_test.moc"
