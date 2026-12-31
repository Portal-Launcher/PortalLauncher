#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

#include <tasks/Task.h>

#include <FileSystem.h>
#include <InstanceCopyTask.h>
#include <StringUtils.h>

#include <filesystem>
#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif
namespace fs = std::filesystem;

class LinkTask : public Task {
    Q_OBJECT

    friend class FileSystemTest;

    LinkTask(QString src, QString dst)
    {
        m_lnk = new FS::create_link(src, dst, this);
        m_lnk->debug(true);
    }

    ~LinkTask() { delete m_lnk; }

    void matcher(Filter filter) { m_lnk->matcher(filter); }

    void linkRecursively(bool recursive)
    {
        m_lnk->linkRecursively(recursive);
        m_linkRecursive = recursive;
    }

    void whitelist(bool b) { m_lnk->whitelist(b); }

    void setMaxDepth(int depth) { m_lnk->setMaxDepth(depth); }

   private:
    void executeTask() override
    {
        // No privileged fallback here: a unit test must never ask for elevation.
        // Tests that need real symlinks check symlinksAllowed() first and skip.
        if (!(*m_lnk)()) {
            qDebug() << "Link Failed!" << m_lnk->getOSError().value() << m_lnk->getOSError().message().c_str();
            emitFailed(QString::fromStdString(m_lnk->getOSError().message()));
            return;
        }
        emitSucceeded();
    }

    FS::create_link* m_lnk;
    bool m_linkRecursive = true;
};

// Windows only lets a process create symlinks when Developer Mode is on or the
// process is elevated. Probe once with a throwaway link instead of guessing.
static bool symlinksAllowed()
{
#if defined Q_OS_WIN32
    static const bool s_allowed = [] {
        QTemporaryDir tempDir;
        if (!tempDir.isValid())
            return false;

        const QString target = tempDir.filePath("target.txt");
        QFile targetFile(target);
        if (!targetFile.open(QIODevice::WriteOnly))
            return false;
        targetFile.write("symlink probe");
        targetFile.close();

        const QString link = tempDir.filePath("link.txt");
        std::error_code err;
        fs::create_symlink(fs::path(StringUtils::toStdString(target)), fs::path(StringUtils::toStdString(link)), err);
        if (err)
            return false;

        fs::remove(fs::path(StringUtils::toStdString(link)), err);
        return true;
    }();
    return s_allowed;
#else
    return true;
#endif
}

class FileSystemTest : public QObject {
    Q_OBJECT

    const QString bothSlash = "/foo/";
    const QString trailingSlash = "foo/";
    const QString leadingSlash = "/foo";

   private slots:
    void test_pathCombine()
    {
        QCOMPARE(QString("/foo/foo"), FS::PathCombine(bothSlash, bothSlash));
        QCOMPARE(QString("foo/foo"), FS::PathCombine(trailingSlash, trailingSlash));
        QCOMPARE(QString("/foo/foo"), FS::PathCombine(leadingSlash, leadingSlash));

        QCOMPARE(QString("/foo/foo/foo"), FS::PathCombine(bothSlash, bothSlash, bothSlash));
        QCOMPARE(QString("foo/foo/foo"), FS::PathCombine(trailingSlash, trailingSlash, trailingSlash));
        QCOMPARE(QString("/foo/foo/foo"), FS::PathCombine(leadingSlash, leadingSlash, leadingSlash));
    }

    void test_PathCombine1_data()
    {
        QTest::addColumn<QString>("result");
        QTest::addColumn<QString>("path1");
        QTest::addColumn<QString>("path2");

        QTest::newRow("qt 1") << "/abc/def/ghi/jkl" << "/abc/def" << "ghi/jkl";
        QTest::newRow("qt 2") << "/abc/def/ghi/jkl" << "/abc/def/" << "ghi/jkl";
#if defined(Q_OS_WIN)
        QTest::newRow("win native, from C:") << "C:/abc" << "C:" << "abc";
        QTest::newRow("win native 1") << "C:/abc/def/ghi/jkl" << "C:\\abc\\def" << "ghi\\jkl";
        QTest::newRow("win native 2") << "C:/abc/def/ghi/jkl" << "C:\\abc\\def\\" << "ghi\\jkl";
#endif
    }

    void test_PathCombine1()
    {
        QFETCH(QString, result);
        QFETCH(QString, path1);
        QFETCH(QString, path2);

        QCOMPARE(FS::PathCombine(path1, path2), result);
    }

    void test_PathCombine2_data()
    {
        QTest::addColumn<QString>("result");
        QTest::addColumn<QString>("path1");
        QTest::addColumn<QString>("path2");
        QTest::addColumn<QString>("path3");

        QTest::newRow("qt 1") << "/abc/def/ghi/jkl" << "/abc" << "def" << "ghi/jkl";
        QTest::newRow("qt 2") << "/abc/def/ghi/jkl" << "/abc/" << "def" << "ghi/jkl";
        QTest::newRow("qt 3") << "/abc/def/ghi/jkl" << "/abc" << "def/" << "ghi/jkl";
        QTest::newRow("qt 4") << "/abc/def/ghi/jkl" << "/abc/" << "def/" << "ghi/jkl";
#if defined(Q_OS_WIN)
        QTest::newRow("win 1") << "C:/abc/def/ghi/jkl" << "C:\\abc" << "def" << "ghi\\jkl";
        QTest::newRow("win 2") << "C:/abc/def/ghi/jkl" << "C:\\abc\\" << "def" << "ghi\\jkl";
        QTest::newRow("win 3") << "C:/abc/def/ghi/jkl" << "C:\\abc" << "def\\" << "ghi\\jkl";
        QTest::newRow("win 4") << "C:/abc/def/ghi/jkl" << "C:\\abc\\" << "def" << "ghi\\jkl";
#endif
    }

    void test_PathCombine2()
    {
        QFETCH(QString, result);
        QFETCH(QString, path1);
        QFETCH(QString, path2);
        QFETCH(QString, path3);

        QCOMPARE(FS::PathCombine(path1, path2, path3), result);
    }

    void test_copy()
    {
        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        auto f = [&folder]() {
            QTemporaryDir tempDir;
            tempDir.setAutoRemove(true);
            qDebug() << "From:" << folder << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();
            FS::copy c(folder, target_dir.path());
            c();

            for (auto entry : target_dir.entryList()) {
                qDebug() << entry;
            }
            QVERIFY(target_dir.entryList().contains("pack.mcmeta"));
            QVERIFY(target_dir.entryList().contains("assets"));
        };

        // first try variant without trailing /
        QVERIFY(!folder.endsWith('/'));
        f();

        // then variant with trailing /
        folder.append('/');
        QVERIFY(folder.endsWith('/'));
        f();
    }

    // A copy that was stopped part way is run again: what is already there is kept and counted, the rest is copied,
    // and nothing fails because a file exists. A dry run says how many bytes it would copy.
    void test_copy_picks_up_where_it_stopped()
    {
        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        QTemporaryDir tempDir;
        QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));

        FS::copy dry(folder, target_dir.path());
        QVERIFY(dry(true));
        const auto files = dry.totalCopied();
        QVERIFY(files > 1);
        QVERIFY(dry.totalBytes() > 0);
        QVERIFY(!target_dir.exists());

        // the first run stops after one file: copy only pack.mcmeta
        FS::copy first(folder, target_dir.path());
        first.matcher(Filters::equals("pack.mcmeta")).whitelist(true);
        QVERIFY(first());
        QCOMPARE(first.totalCopied(), 1);

        FS::copy again(folder, target_dir.path());
        again.skipSame(true);
        QVERIFY(again());
        QCOMPARE(again.totalFailed(), 0);
        QCOMPARE(again.totalCopied(), files);
        QVERIFY(target_dir.entryList().contains("pack.mcmeta"));
        QVERIFY(target_dir.entryList().contains("assets"));

        // what 2.1.0 did: run again without skipSame, every file that is there fails
        FS::copy plain(folder, target_dir.path());
        plain();
        QCOMPARE(plain.totalFailed(), files);
    }

    // Windows gives a copy its full size before its bytes are in it: a file cut off by a crash has the right size and
    // another time, and is copied again. One the player has changed since stays when that is asked for.
    void test_copy_again_over_a_file_that_was_cut_off()
    {
        QTemporaryDir from, to;
        auto write = [](const QString& path, const QByteArray& data) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(data);
        };
        write(from.filePath("world.mca"), "the whole region");
        QFile dated(from.filePath("world.mca"));
        QVERIFY(dated.open(QIODevice::ReadWrite));
        QVERIFY(dated.setFileTime(QDateTime::currentDateTime().addDays(-30), QFileDevice::FileModificationTime));
        dated.close();
        write(to.filePath("world.mca"), QByteArray(16, '\0'));

        FS::copy keep(from.path(), to.path());
        keep.skipSame(true).keepExisting(true);
        QVERIFY(keep());
        QCOMPARE(FS::read(to.filePath("world.mca")).value_or("?"), QByteArray(16, '\0'));

        FS::copy again(from.path(), to.path());
        again.skipSame(true).overwrite(true);
        QVERIFY(again(true));
        QCOMPARE(again.totalBytes(), 16);
        QVERIFY(again());
        QCOMPARE(FS::read(to.filePath("world.mca")).value_or("?"), QByteArray("the whole region"));
        QCOMPARE(QDir(to.path()).entryList(QDir::Files).size(), 1);
        // And now it is the same file.
        QVERIFY(again(true));
        QCOMPARE(again.totalBytes(), 0);
    }

    // Used to answer for the last file only.
    void test_copy_says_when_a_file_was_left_out()
    {
        QTemporaryDir from, to;
        for (const char* name : { "a.txt", "b.txt", "c.txt" }) {
            QFile file(from.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(name);
        }
        // A folder in the way of the first one: that file cannot be written, the others can.
        QVERIFY(QDir(to.path()).mkpath("a.txt/inside"));
        FS::copy copy(from.path(), to.path());
        QVERIFY(!copy());
        QCOMPARE(copy.totalFailed(), 1);
        QVERIFY(QFile::exists(to.filePath("c.txt")));
    }

    // Portal saves the settings of an instance while it is being copied: for a moment they lie there under another name.
    void test_a_file_that_was_being_saved_is_not_missed_data()
    {
        QTest::addColumn<QString>("way");
        QTest::newRow("copied") << "copy";
        QTest::newRow("hard links") << "link";
        QTest::newRow("cloned") << "clone";
    }
    void test_a_file_that_was_being_saved_is_not_missed()
    {
        QFETCH(QString, way);
        QTemporaryDir from, to;
        for (const char* name : { "instance.cfg", "instance.cfg.EckTef", "notes.backup" }) {
            QFile file(from.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(name);
        }
        // Listed, and gone before its turn comes.
        const Filter gone = [&from](const QString& name) {
            if (name == "instance.cfg.EckTef" || name == "notes.backup")
                QFile::remove(from.filePath(name));
            return false;
        };
        const auto run = [&](const Filter& filter) {
            if (way == "link") {
                FS::create_link link(from.path(), to.path());
                link.linkRecursively(true).useHardLinks(true).matcher(filter);
                return link();
            }
            if (way == "clone") {
                FS::clone clone(from.path(), to.path());
                clone.matcher(filter);
                return clone();
            }
            FS::copy copy(from.path(), to.path());
            copy.matcher(filter);
            return copy();
        };
        if (way == "clone" && !FS::canClone(from.path(), to.path()))
            QSKIP("Files cannot be cloned on this drive");
        // A file of the player's that disappears is still said, whatever its ending.
        QVERIFY(!run(gone));
        QVERIFY(!QFile::exists(to.filePath("instance.cfg.EckTef")));

        QVERIFY(QDir(to.path()).removeRecursively());
        QVERIFY(QDir().mkpath(to.path()));
        QFile passing(from.filePath("instance.cfg.EckTef"));
        QVERIFY(passing.open(QIODevice::WriteOnly));
        passing.close();
        QVERIFY(run(gone));
        QCOMPARE(QDir(to.path()).entryList(QDir::Files | QDir::Hidden), QStringList{ "instance.cfg" });
    }

    void test_copy_whole_or_nothing()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("from/deep/empty"));
        QFile file(dir.filePath("from/deep/file"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
        file.close();
        QVERIFY(FS::copyWhole(dir.filePath("from"), dir.filePath("to")));
        QVERIFY(QFile::exists(dir.filePath("to/deep/file")));
        QVERIFY(QDir(dir.filePath("to/deep/empty")).exists());
        // Never over something, and nothing half done stays.
        QVERIFY(!FS::copyWhole(dir.filePath("from"), dir.filePath("to")));
        QVERIFY(!FS::copyWhole(dir.filePath("nothing"), dir.filePath("new")));
        QCOMPARE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList({ "from", "to" }));
    }

#ifdef Q_OS_WIN
    // A file somebody holds open cannot be taken away. Copying the folder and clearing what could be cleared left two halves.
    void test_move_with_a_file_in_use_changes_nothing()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("from"));
        for (const char* name : { "from/a", "from/b", "from/c" }) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(name);
        }
        QFile held(dir.filePath("from/b"));
        QVERIFY(held.open(QIODevice::ReadOnly));
        QVERIFY(!FS::move(dir.filePath("from"), dir.filePath("to")));
        QVERIFY(!QFileInfo::exists(dir.filePath("to")));
        QCOMPARE(QDir(dir.filePath("from")).entryList(QDir::Files), QStringList({ "a", "b", "c" }));
        held.close();
        QVERIFY(FS::move(dir.filePath("from"), dir.filePath("to")));
        QVERIFY(!QFileInfo::exists(dir.filePath("from")));
        QCOMPARE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList({ "to" }));
    }
#endif

#ifndef Q_OS_WIN
    // Somebody keeps their worlds in one place and links to it: the copy of the instance has the link too, and what the
    // link leads to is neither copied nor lost.
    void test_copy_keeps_links_to_folders()
    {
        QTemporaryDir dir;
        const QDir root(dir.path());
        QVERIFY(root.mkpath("shared/World") && root.mkpath("from/minecraft/config"));
        for (const char* const name : { "shared/World/level.dat", "from/minecraft/options.txt", "shared/one.txt" }) {
            QFile file(root.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(name) > 0);
        }
        QVERIFY(QFile::link(root.filePath("shared"), root.filePath("from/minecraft/saves")));
        QVERIFY(QFile::link(root.filePath("shared/one.txt"), root.filePath("from/minecraft/linked.txt")));

        // A pipe some program left there: nothing to copy, and nothing to wait for
        QCOMPARE(::mkfifo(QFile::encodeName(root.filePath("from/minecraft/pipe")).constData(), 0600), 0);

        FS::copy copier(root.filePath("from"), root.filePath("to"));
        copier.keepFolderLinks(true);
        QVERIFY(copier(true));
        QCOMPARE(copier.totalCopied(), 3);
        QVERIFY(copier());
        QCOMPARE(copier.totalCopied(), 3);
        const QFileInfo saves(root.filePath("to/minecraft/saves"));
        QVERIFY(saves.isSymLink());
        QCOMPARE(saves.symLinkTarget(), root.filePath("shared"));
        QVERIFY(QFileInfo(root.filePath("to/minecraft/saves/World/level.dat")).isFile());
        // A link to a file is followed as before: the copy has a file of its own.
        QVERIFY(QFileInfo(root.filePath("to/minecraft/linked.txt")).isFile());
        QVERIFY(!QFileInfo(root.filePath("to/minecraft/linked.txt")).isSymLink());
        QVERIFY(QFileInfo(root.filePath("shared/World/level.dat")).isFile());
        QVERIFY(!QFileInfo::exists(root.filePath("to/minecraft/pipe")));
        // And whoever made the copy hears that it is not on its own there.
        QCOMPARE(InstanceCopyTask::linkedFolders(root.filePath("to/minecraft")), QStringList{ "saves" });
    }
#endif

    void test_copy_with_blacklist()
    {
        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        auto f = [&folder]() {
            QTemporaryDir tempDir;
            tempDir.setAutoRemove(true);
            qDebug() << "From:" << folder << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();
            FS::copy c(folder, target_dir.path());
            auto re = Filters::regexp(QRegularExpression("[.]?mcmeta"));
            c.matcher(re);
            c();

            for (auto entry : target_dir.entryList()) {
                qDebug() << entry;
            }
            QVERIFY(!target_dir.entryList().contains("pack.mcmeta"));
            QVERIFY(target_dir.entryList().contains("assets"));
        };

        // first try variant without trailing /
        QVERIFY(!folder.endsWith('/'));
        f();

        // then variant with trailing /
        folder.append('/');
        QVERIFY(folder.endsWith('/'));
        f();
    }

    void test_copy_with_whitelist()
    {
        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        auto f = [&folder]() {
            QTemporaryDir tempDir;
            tempDir.setAutoRemove(true);
            qDebug() << "From:" << folder << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();
            FS::copy c(folder, target_dir.path());
            auto re = Filters::regexp(QRegularExpression("[.]?mcmeta"));
            c.matcher(re);
            c.whitelist(true);
            c();

            for (auto entry : target_dir.entryList()) {
                qDebug() << entry;
            }
            QVERIFY(target_dir.entryList().contains("pack.mcmeta"));
            QVERIFY(!target_dir.entryList().contains("assets"));
        };

        // first try variant without trailing /
        QVERIFY(!folder.endsWith('/'));
        f();

        // then variant with trailing /
        folder.append('/');
        QVERIFY(folder.endsWith('/'));
        f();
    }

    void test_copy_with_dot_hidden()
    {
        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        auto f = [&folder]() {
            QTemporaryDir tempDir;
            tempDir.setAutoRemove(true);
            qDebug() << "From:" << folder << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();
            FS::copy c(folder, target_dir.path());
            c();

            auto filter = QDir::Filter::Files | QDir::Filter::Dirs | QDir::Filter::Hidden;

            for (auto entry : target_dir.entryList(filter)) {
                qDebug() << entry;
            }

            QVERIFY(target_dir.entryList(filter).contains(".secret_folder"));
            target_dir.cd(".secret_folder");
            QVERIFY(target_dir.entryList(filter).contains(".secret_file.txt"));
        };

        // first try variant without trailing /
        QVERIFY(!folder.endsWith('/'));
        f();

        // then variant with trailing /
        folder.append('/');
        QVERIFY(folder.endsWith('/'));
        f();
    }

    void test_copy_single_file()
    {
        QTemporaryDir tempDir;
        tempDir.setAutoRemove(true);

        {
            QString file = QFINDTESTDATA("testdata/FileSystem/test_folder/pack.mcmeta");

            qDebug() << "From:" << file << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "pack.mcmeta"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();
            FS::copy c(file, target_dir.filePath("pack.mcmeta"));
            c();

            auto filter = QDir::Filter::Files;

            for (auto entry : target_dir.entryList(filter)) {
                qDebug() << entry;
            }

            QVERIFY(target_dir.entryList(filter).contains("pack.mcmeta"));
        }
    }

    void test_getDesktop() { QCOMPARE(FS::getDesktopDir(), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)); }

    void test_link()
    {
        if (!symlinksAllowed())
            QSKIP("Creating symlinks needs Developer Mode or elevation on Windows");

        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        auto f = [&folder]() {
            QTemporaryDir tempDir;
            tempDir.setAutoRemove(true);
            qDebug() << "From:" << folder << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();

            LinkTask lnk_tsk(folder, target_dir.path());
            lnk_tsk.linkRecursively(false);
            connect(&lnk_tsk, &Task::finished, &lnk_tsk,
                    [&lnk_tsk] { QVERIFY2(lnk_tsk.wasSuccessful(), "Task finished but was not successful when it should have been."); });
            lnk_tsk.start();

            QVERIFY2(QTest::qWaitFor([&lnk_tsk]() { return lnk_tsk.isFinished(); }, 100000), "Task didn't finish as it should.");

            for (auto entry : target_dir.entryList()) {
                qDebug() << entry;
                QFileInfo entry_lnk_info(target_dir.filePath(entry));
                if (!entry_lnk_info.isDir())
                    QVERIFY(!entry_lnk_info.isSymLink());
            }

            QFileInfo lnk_info(target_dir.path());
            QVERIFY(lnk_info.exists());
            QVERIFY(lnk_info.isSymLink());

            QVERIFY(target_dir.entryList().contains("pack.mcmeta"));
            QVERIFY(target_dir.entryList().contains("assets"));
        };

        // first try variant without trailing /
        QVERIFY(!folder.endsWith('/'));
        f();

        // then variant with trailing /
        folder.append('/');
        QVERIFY(folder.endsWith('/'));
        f();
    }

    void test_hard_link()
    {
        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        auto f = [&folder]() {
            // use working dir to prevent makeing a hard link to a tmpfs or across devices
            QTemporaryDir tempDir("./tmp");
            tempDir.setAutoRemove(true);
            qDebug() << "From:" << folder << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();
            FS::create_link lnk(folder, target_dir.path());
            lnk.useHardLinks(true);
            lnk.debug(true);
            if (!lnk()) {
                qDebug() << "Link Failed!" << lnk.getOSError().value() << lnk.getOSError().message().c_str();
            }

            for (auto entry : target_dir.entryList()) {
                qDebug() << entry;
                QFileInfo entry_lnk_info(target_dir.filePath(entry));
                QVERIFY(!entry_lnk_info.isSymLink());
                QFileInfo entry_orig_info(QDir(folder).filePath(entry));
                if (!entry_lnk_info.isDir()) {
                    qDebug() << "hard link equivalency?" << entry_lnk_info.absoluteFilePath() << "vs" << entry_orig_info.absoluteFilePath();
                    QVERIFY(fs::equivalent(fs::path(StringUtils::toStdString(entry_lnk_info.absoluteFilePath())),
                                           fs::path(StringUtils::toStdString(entry_orig_info.absoluteFilePath()))));
                }
            }

            QFileInfo lnk_info(target_dir.path());
            QVERIFY(lnk_info.exists());
            QVERIFY(!lnk_info.isSymLink());

            QVERIFY(target_dir.entryList().contains("pack.mcmeta"));
            QVERIFY(target_dir.entryList().contains("assets"));
        };

        // first try variant without trailing /
        QVERIFY(!folder.endsWith('/'));
        f();

        // then variant with trailing /
        folder.append('/');
        QVERIFY(folder.endsWith('/'));
        f();
    }

    void test_link_with_blacklist()
    {
        if (!symlinksAllowed())
            QSKIP("Creating symlinks needs Developer Mode or elevation on Windows");

        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        auto f = [&folder]() {
            QTemporaryDir tempDir;
            tempDir.setAutoRemove(true);
            qDebug() << "From:" << folder << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();

            LinkTask lnk_tsk(folder, target_dir.path());
            auto re = Filters::regexp(QRegularExpression("[.]?mcmeta"));
            lnk_tsk.matcher(re);
            lnk_tsk.linkRecursively(true);
            connect(&lnk_tsk, &Task::finished, &lnk_tsk,
                    [&lnk_tsk] { QVERIFY2(lnk_tsk.wasSuccessful(), "Task finished but was not successful when it should have been."); });
            lnk_tsk.start();

            QVERIFY2(QTest::qWaitFor([&lnk_tsk]() { return lnk_tsk.isFinished(); }, 100000), "Task didn't finish as it should.");

            for (auto entry : target_dir.entryList()) {
                qDebug() << entry;
                QFileInfo entry_lnk_info(target_dir.filePath(entry));
                if (!entry_lnk_info.isDir())
                    QVERIFY(entry_lnk_info.isSymLink());
            }

            QFileInfo lnk_info(target_dir.path());
            QVERIFY(lnk_info.exists());

            QVERIFY(!target_dir.entryList().contains("pack.mcmeta"));
            QVERIFY(target_dir.entryList().contains("assets"));
        };

        // first try variant without trailing /
        QVERIFY(!folder.endsWith('/'));
        f();

        // then variant with trailing /
        folder.append('/');
        QVERIFY(folder.endsWith('/'));
        f();
    }

    void test_link_with_whitelist()
    {
        if (!symlinksAllowed())
            QSKIP("Creating symlinks needs Developer Mode or elevation on Windows");

        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        auto f = [&folder]() {
            QTemporaryDir tempDir;
            tempDir.setAutoRemove(true);
            qDebug() << "From:" << folder << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();

            LinkTask lnk_tsk(folder, target_dir.path());
            auto re = Filters::regexp(QRegularExpression("[.]?mcmeta"));
            lnk_tsk.matcher(re);
            lnk_tsk.linkRecursively(true);
            lnk_tsk.whitelist(true);
            connect(&lnk_tsk, &Task::finished, &lnk_tsk,
                    [&lnk_tsk] { QVERIFY2(lnk_tsk.wasSuccessful(), "Task finished but was not successful when it should have been."); });
            lnk_tsk.start();

            QVERIFY2(QTest::qWaitFor([&lnk_tsk]() { return lnk_tsk.isFinished(); }, 100000), "Task didn't finish as it should.");

            for (auto entry : target_dir.entryList()) {
                qDebug() << entry;
                QFileInfo entry_lnk_info(target_dir.filePath(entry));
                if (!entry_lnk_info.isDir())
                    QVERIFY(entry_lnk_info.isSymLink());
            }

            QFileInfo lnk_info(target_dir.path());
            QVERIFY(lnk_info.exists());

            QVERIFY(target_dir.entryList().contains("pack.mcmeta"));
            QVERIFY(!target_dir.entryList().contains("assets"));
        };

        // first try variant without trailing /
        QVERIFY(!folder.endsWith('/'));
        f();

        // then variant with trailing /
        folder.append('/');
        QVERIFY(folder.endsWith('/'));
        f();
    }

    void test_link_with_dot_hidden()
    {
        if (!symlinksAllowed())
            QSKIP("Creating symlinks needs Developer Mode or elevation on Windows");

        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        auto f = [&folder]() {
            QTemporaryDir tempDir;
            tempDir.setAutoRemove(true);
            qDebug() << "From:" << folder << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();

            LinkTask lnk_tsk(folder, target_dir.path());
            lnk_tsk.linkRecursively(true);
            connect(&lnk_tsk, &Task::finished, &lnk_tsk,
                    [&lnk_tsk] { QVERIFY2(lnk_tsk.wasSuccessful(), "Task finished but was not successful when it should have been."); });
            lnk_tsk.start();

            QVERIFY2(QTest::qWaitFor([&lnk_tsk]() { return lnk_tsk.isFinished(); }, 100000), "Task didn't finish as it should.");

            auto filter = QDir::Filter::Files | QDir::Filter::Dirs | QDir::Filter::Hidden;

            for (auto entry : target_dir.entryList(filter)) {
                qDebug() << entry;
                QFileInfo entry_lnk_info(target_dir.filePath(entry));
                if (!entry_lnk_info.isDir())
                    QVERIFY(entry_lnk_info.isSymLink());
            }

            QFileInfo lnk_info(target_dir.path());
            QVERIFY(lnk_info.exists());

            QVERIFY(target_dir.entryList(filter).contains(".secret_folder"));
            target_dir.cd(".secret_folder");
            QVERIFY(target_dir.entryList(filter).contains(".secret_file.txt"));
        };

        // first try variant without trailing /
        QVERIFY(!folder.endsWith('/'));
        f();

        // then variant with trailing /
        folder.append('/');
        QVERIFY(folder.endsWith('/'));
        f();
    }

    void test_link_single_file()
    {
        if (!symlinksAllowed())
            QSKIP("Creating symlinks needs Developer Mode or elevation on Windows");

        QTemporaryDir tempDir;
        tempDir.setAutoRemove(true);

        {
            QString file = QFINDTESTDATA("testdata/FileSystem/test_folder/pack.mcmeta");

            qDebug() << "From:" << file << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "pack.mcmeta"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();

            LinkTask lnk_tsk(file, target_dir.filePath("pack.mcmeta"));
            connect(&lnk_tsk, &Task::finished, &lnk_tsk,
                    [&lnk_tsk] { QVERIFY2(lnk_tsk.wasSuccessful(), "Task finished but was not successful when it should have been."); });
            lnk_tsk.start();

            QVERIFY2(QTest::qWaitFor([&lnk_tsk]() { return lnk_tsk.isFinished(); }, 100000), "Task didn't finish as it should.");

            auto filter = QDir::Filter::Files;

            for (auto entry : target_dir.entryList(filter)) {
                qDebug() << entry;
            }

            QFileInfo lnk_info(target_dir.filePath("pack.mcmeta"));
            QVERIFY(lnk_info.exists());
            QVERIFY(lnk_info.isSymLink());

            QVERIFY(target_dir.entryList(filter).contains("pack.mcmeta"));
        }
    }

    void test_link_with_max_depth()
    {
        if (!symlinksAllowed())
            QSKIP("Creating symlinks needs Developer Mode or elevation on Windows");

        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        auto f = [&folder]() {
            QTemporaryDir tempDir;
            tempDir.setAutoRemove(true);
            qDebug() << "From:" << folder << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();

            LinkTask lnk_tsk(folder, target_dir.path());
            lnk_tsk.linkRecursively(true);
            lnk_tsk.setMaxDepth(0);
            connect(&lnk_tsk, &Task::finished, &lnk_tsk,
                    [&lnk_tsk] { QVERIFY2(lnk_tsk.wasSuccessful(), "Task finished but was not successful when it should have been."); });
            lnk_tsk.start();

            QVERIFY2(QTest::qWaitFor([&lnk_tsk]() { return lnk_tsk.isFinished(); }, 100000), "Task didn't finish as it should.");

            QVERIFY(!QFileInfo(target_dir.path()).isSymLink());

            auto filter = QDir::Filter::Files | QDir::Filter::Dirs | QDir::Filter::Hidden;
            for (auto entry : target_dir.entryList(filter)) {
                qDebug() << entry;
                if (entry == "." || entry == "..")
                    continue;
                QFileInfo entry_lnk_info(target_dir.filePath(entry));
                QVERIFY(entry_lnk_info.isSymLink());
            }

            QFileInfo lnk_info(target_dir.path());
            QVERIFY(lnk_info.exists());
            QVERIFY(!lnk_info.isSymLink());

            QVERIFY(target_dir.entryList().contains("pack.mcmeta"));
            QVERIFY(target_dir.entryList().contains("assets"));
        };

        // first try variant without trailing /
        QVERIFY(!folder.endsWith('/'));
        f();

        // then variant with trailing /
        folder.append('/');
        QVERIFY(folder.endsWith('/'));
        f();
    }

    void test_link_with_no_max_depth()
    {
        if (!symlinksAllowed())
            QSKIP("Creating symlinks needs Developer Mode or elevation on Windows");

        QString folder = QFINDTESTDATA("testdata/FileSystem/test_folder");
        auto f = [&folder]() {
            QTemporaryDir tempDir;
            tempDir.setAutoRemove(true);
            qDebug() << "From:" << folder << "To:" << tempDir.path();

            QDir target_dir(FS::PathCombine(tempDir.path(), "test_folder"));
            qDebug() << tempDir.path();
            qDebug() << target_dir.path();

            LinkTask lnk_tsk(folder, target_dir.path());
            lnk_tsk.linkRecursively(true);
            lnk_tsk.setMaxDepth(-1);
            connect(&lnk_tsk, &Task::finished, &lnk_tsk,
                    [&lnk_tsk] { QVERIFY2(lnk_tsk.wasSuccessful(), "Task finished but was not successful when it should have been."); });
            lnk_tsk.start();

            QVERIFY2(QTest::qWaitFor([&lnk_tsk]() { return lnk_tsk.isFinished(); }, 100000), "Task didn't finish as it should.");

            std::function<void(QString)> verify_check = [&verify_check](QString check_path) {
                QDir check_dir(check_path);
                auto filter = QDir::Filter::Files | QDir::Filter::Dirs | QDir::Filter::Hidden;
                for (auto entry : check_dir.entryList(filter)) {
                    QFileInfo entry_lnk_info(check_dir.filePath(entry));
                    qDebug() << entry << check_dir.filePath(entry);
                    if (!entry_lnk_info.isDir()) {
                        QVERIFY(entry_lnk_info.isSymLink());
                    } else if (entry != "." && entry != "..") {
                        qDebug() << "Decending tree to verify symlinks:" << check_dir.filePath(entry);
                        verify_check(entry_lnk_info.filePath());
                    }
                }
            };

            verify_check(target_dir.path());

            QFileInfo lnk_info(target_dir.path());
            QVERIFY(lnk_info.exists());

            QVERIFY(target_dir.entryList().contains("pack.mcmeta"));
            QVERIFY(target_dir.entryList().contains("assets"));
        };

        // first try variant without trailing /
        QVERIFY(!folder.endsWith('/'));
        f();

        // then variant with trailing /
        folder.append('/');
        QVERIFY(folder.endsWith('/'));
        f();
    }

    void test_path_depth()
    {
        QCOMPARE(FS::pathDepth(""), 0);
        QCOMPARE(FS::pathDepth("."), 0);
        QCOMPARE(FS::pathDepth("foo.txt"), 0);
        QCOMPARE(FS::pathDepth("./foo.txt"), 0);
        QCOMPARE(FS::pathDepth("./bar/foo.txt"), 1);
        QCOMPARE(FS::pathDepth("../bar/foo.txt"), 0);
        QCOMPARE(FS::pathDepth("/bar/foo.txt"), 1);
        QCOMPARE(FS::pathDepth("baz/bar/foo.txt"), 2);
        QCOMPARE(FS::pathDepth("/baz/bar/foo.txt"), 2);
        QCOMPARE(FS::pathDepth("./baz/bar/foo.txt"), 2);
        QCOMPARE(FS::pathDepth("/baz/../bar/foo.txt"), 1);
    }

    void test_path_trunc()
    {
        QCOMPARE(FS::pathTruncate("", 0), QDir::toNativeSeparators(""));
        QCOMPARE(FS::pathTruncate("foo.txt", 0), QDir::toNativeSeparators(""));
        QCOMPARE(FS::pathTruncate("foo.txt", 1), QDir::toNativeSeparators(""));
        QCOMPARE(FS::pathTruncate("./bar/foo.txt", 0), QDir::toNativeSeparators("./bar"));
        QCOMPARE(FS::pathTruncate("./bar/foo.txt", 1), QDir::toNativeSeparators("./bar"));
        QCOMPARE(FS::pathTruncate("/bar/foo.txt", 1), QDir::toNativeSeparators("/bar"));
        QCOMPARE(FS::pathTruncate("bar/foo.txt", 1), QDir::toNativeSeparators("bar"));
        QCOMPARE(FS::pathTruncate("baz/bar/foo.txt", 2), QDir::toNativeSeparators("baz/bar"));
#if defined(Q_OS_WIN)
        QCOMPARE(FS::pathTruncate("C:\\bar\\foo.txt", 1), QDir::toNativeSeparators("C:\\bar"));
#endif
    }

    // The folder has to be called what the instance list is told, and Windows takes dots and
    // spaces off the end of a folder name.
    void test_dir_name_from_string()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QStringList dirs{ root.path() };
        QCOMPARE(FS::DirNameFromString("Minimalist Mangrove SMP Season 3: Modded.", dirs), QString("Minimalist Mangrove SMP Season 3- Modded"));
        QCOMPARE(FS::DirNameFromString("Feather | Lightweight Vanilla+ Modpack", dirs), QString("Feather - Lightweight Vanilla+ Modpack"));
        QCOMPARE(FS::DirNameFromString("Pack . . ", dirs), QString("Pack"));
        QCOMPARE(FS::DirNameFromString("...", dirs), QString("instance"));
        QVERIFY(QDir(root.path()).mkdir("Pack"));
        QCOMPARE(FS::DirNameFromString("Pack.", dirs), QString("Pack(1)"));
    }

    // Longer than a folder may be called; on Linux it is the bytes that count.
    void test_dir_name_from_a_very_long_string()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QStringList dirs{ root.path() };
        for (const QString& name : { QString(300, QLatin1Char('a')), QString(200, QChar(0x6a21)), QString("a. ").repeated(100) }) {
            const QString folder = FS::DirNameFromString(name, dirs);
            QVERIFY(name.startsWith(folder));
            QVERIFY(folder.size() >= 40);
            QVERIFY(folder.toUtf8().size() <= 120);
            QVERIFY(!folder.endsWith(' ') && !folder.endsWith('.'));
            QVERIFY(QDir(root.path()).mkdir(folder));
            QCOMPARE(FS::DirNameFromString(name, dirs), folder + "(1)");
        }
    }
};

QTEST_GUILESS_MAIN(FileSystemTest)

#include "FileSystem_test.moc"
