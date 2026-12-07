// SPDX-License-Identifier: GPL-3.0-only
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "FileSystem.h"
#include "net/ContentCache.h"
#include "portalsettings/DiskScan.h"

// Why the instances on disk held 8.6 GB of repeats beside a store that was linked: these are the
// ways a file got into an instance as bytes of its own, or a stored copy got written into. Each one
// failed before the store was reworked and passes since.
class StoreCauseTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_oldCwd;

    static QString write(const QString& path, const QByteArray& bytes)
    {
        if (!FS::ensureFilePathExists(path))
            return {};
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return {};
        f.write(bytes);
        return path;
    }
    static QByteArray read(const QString& path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static QString hex(const QByteArray& bytes, QCryptographicHash::Algorithm algorithm)
    {
        return QString::fromLatin1(QCryptographicHash::hash(bytes, algorithm).toHex());
    }
    static PortalSettings::FileKey key(const QString& path)
    {
        const auto id = PortalSettings::identityOf(path);
        return id ? id->key : PortalSettings::FileKey{};
    }
    QString at(const QString& relative) const { return QDir(m_dir.path()).filePath(relative); }

   private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_oldCwd = QDir::currentPath();
        QVERIFY(QDir::setCurrent(m_dir.path()));
    }
    void cleanupTestCase() { QDir::setCurrent(m_oldCwd); }

    // A second instance downloads a mod the store has (another site, an update check that found
    // the same file, a pack whose entry was missed): the pipeline stores it afterwards. That left
    // the download as bytes of its own whenever an entry was there already.
    void secondDownloadBecomesTheStoredCopy()
    {
        const QByteArray bytes = QByteArrayLiteral("the same mod, fetched twice");
        const QString sha1 = hex(bytes, QCryptographicHash::Sha1);
        const QString a = write(at("instA/minecraft/mods/same.jar"), bytes);
        ContentCache::store("sha1", sha1, a);
        const QString entry = ContentCache::find("sha1", sha1);
        QVERIFY(!entry.isEmpty());

        const QString b = write(at("instB/minecraft/mods/same.jar"), bytes);
        ContentCache::store("sha1", sha1, b);
        QVERIFY(key(b) == key(entry));
        QVERIFY(key(a) == key(entry));
        QCOMPARE(read(b), bytes);
    }

    // Modrinth packs named their files by SHA-512, everything else by SHA-1: the same bytes got two
    // entries and an instance from a pack never met the one a Discover install had made.
    void oneEntryWhateverTheHash()
    {
        const QByteArray bytes = QByteArrayLiteral("one file, two hashes");
        const QString sha1 = hex(bytes, QCryptographicHash::Sha1);
        const QString sha512 = hex(bytes, QCryptographicHash::Sha512);
        const QString fromPack = write(at("packInst/minecraft/mods/m.jar"), bytes);
        ContentCache::store("sha512", sha512, fromPack);

        const QString bySha1 = ContentCache::find("sha1", sha1);
        QVERIFY(!bySha1.isEmpty());
        QCOMPARE(ContentCache::find("sha512", sha512), bySha1);
        QVERIFY(key(fromPack) == key(bySha1));
    }

    // A pack update copied the new version over the instance's folder. Copying over a file that is
    // a second name of the stored copy writes into that copy, so every instance sharing it changed.
    void packUpdateNeverWritesIntoTheStoredCopy()
    {
        const QByteArray old = QByteArrayLiteral("config-ish jar, version one");
        const QString sha1 = hex(old, QCryptographicHash::Sha1);
        const QString mine = write(at("updInst/minecraft/mods/lib.jar"), old);
        ContentCache::store("sha1", sha1, mine);
        const QString entry = ContentCache::find("sha1", sha1);
        QVERIFY(!entry.isEmpty());
        const QString other = at("updOther/minecraft/mods/lib.jar");
        QVERIFY(ContentCache::deploy(entry, other, "sha1", sha1));

        // The update brings a file of the same name with other bytes.
        write(at("staging/minecraft/mods/lib.jar"), QByteArrayLiteral("version two, same file name"));
        QVERIFY(FS::overrideFolder(at("updInst"), at("staging")));

        QCOMPARE(read(mine), QByteArrayLiteral("version two, same file name"));
        QCOMPARE(read(entry), old);
        QCOMPARE(read(other), old);
    }
};

QTEST_GUILESS_MAIN(StoreCauseTest)

#include "StoreCause_test.moc"
