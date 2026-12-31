// SPDX-License-Identifier: GPL-3.0-only
#include <QCryptographicHash>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <zlib.h>

#include "minecraft/WorldBackup.h"
#include "worldshrink/BackupVault.h"

using PortalSettings::BackupFile;
using WorldShrink::End;

namespace {

QByteArray packed(const QByteArray& raw, int level)
{
    uLongf size = compressBound(static_cast<uLong>(raw.size()));
    QByteArray out(static_cast<qsizetype>(size), Qt::Uninitialized);
    compress2(reinterpret_cast<Bytef*>(out.data()), &size, reinterpret_cast<const Bytef*>(raw.constData()), static_cast<uLong>(raw.size()), level);
    out.resize(static_cast<qsizetype>(size));
    return out;
}

// Something like a chunk: long runs, and noise so it does not pack to nothing.
QByteArray chunk(quint32 seed, int changed)
{
    QRandomGenerator random(seed);
    QByteArray out;
    while (out.size() < 24000) {
        out.append(QByteArray(static_cast<qsizetype>(random.bounded(8, 90)), static_cast<char>(random.bounded(6))));
        for (int i = 0; i < 12; i++)
            out.append(static_cast<char>(random.generate()));
    }
    for (int i = 0; i < changed; i++)
        out[100 + i * 40] = static_cast<char>(i + changed);
    return out;
}

QByteArray region(quint32 seed, int changed, int level = 6, quint8 kind = 2)
{
    QByteArray out(8192, '\0');
    for (int i = 0; i < 60; i++) {
        const QByteArray raw = chunk(seed + static_cast<quint32>(i), i % 7 == 0 ? changed : 0);
        const QByteArray data = kind == 2 ? packed(raw, level) : raw;
        const auto sectors = static_cast<quint32>((data.size() + 5 + 4095) / 4096);
        qToBigEndian<quint32>((static_cast<quint32>(out.size() / 4096) << 8) | sectors, out.data() + i * 4);
        const qsizetype at = out.size();
        out.resize(at + sectors * 4096, static_cast<char>(i));  // what was there before stays behind a chunk
        qToBigEndian<quint32>(static_cast<quint32>(data.size() + 1), out.data() + at);
        out[at + 4] = static_cast<char>(kind);
        std::copy(data.cbegin(), data.cend(), out.begin() + at + 5);
    }
    return out;
}

void put(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
}

QByteArray bytesIn(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

}  // namespace

class BackupVaultTest : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_root;
    QString m_world;
    QHash<QString, QByteArray> m_zips;

    void world(int changed)
    {
        put(m_world + "/level.dat", chunk(1, changed));
        put(m_world + "/region/r.0.0.mca", region(100, changed));
        put(m_world + "/region/r.0.1.mca", region(500, 0, 1));
        put(m_world + "/region/r.1.1.mca", region(900, changed, 6, 3));  // stored as they are
        put(m_world + "/region/r.2.2.mca", QByteArray(5000, 'x'));       // no region at all
        put(m_world + "/region/r.3.3.mca", {});
        put(m_world + "/DIM-1/region/r.0.0.mca", region(1300, changed, 9));
        for (int i = 0; i < 30; i++)
            put(m_world + QStringLiteral("/playerdata/%1.dat").arg(i), chunk(3000 + static_cast<quint32>(i), i == 3 ? changed : 0).first(900));
    }

    QList<BackupFile> backups() const { return PortalSettings::worldBackupsOf(m_root, QDateTime::currentMSecsSinceEpoch()); }

    // Three backups of a world that goes on.
    void play()
    {
        for (int day = 1; day <= 3; day++) {
            world(day * 5);
            QString error;
            QVERIFY2(WorldBackup::backupOneWorld(m_root, m_world, WorldBackup::KeepAll, &error), qPrintable(error));
            for (const BackupFile& one : backups()) {
                if (m_zips.contains(one.path))
                    continue;
                m_zips.insert(one.path, bytesIn(one.path));
                QFile file(one.path);
                QVERIFY(file.open(QIODevice::ReadWrite));
                QVERIFY(file.setFileTime(QDateTime::currentDateTime().addDays(day - 10), QFileDevice::FileModificationTime));
            }
        }
        QCOMPARE(m_zips.size(), 3);
    }

    void shrinkAll()
    {
        const auto all = WorldShrink::shrinkable(backups());
        QCOMPARE(all.size(), 2);
        for (const BackupFile& one : all)
            QCOMPARE(WorldShrink::shrink(m_root, one), End::Done);
    }

   private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_root = m_dir->path();
        m_world = m_root + "/minecraft/saves/World";
        m_zips.clear();
    }

    void comesBackToTheByte()
    {
        play();
        if (QTest::currentTestFailed())
            return;
        shrinkAll();
        const auto left = backups();
        QCOMPARE(left.size(), 1);
        const auto shrunk = WorldShrink::shrunkOf(m_root);
        QCOMPARE(shrunk.size(), 2);
        QVERIFY(!shrunk.first().both);
        QVERIFY(shrunk.first().madeMs < left.first().madeMs);
        qint64 were = 0;
        for (const auto& one : shrunk)
            were += one.zipBytes;
        // Two of them take less than one did.
        QVERIFY2(WorldShrink::bytesOf(m_root) * 2 < were, qPrintable(QStringLiteral("%1 of %2").arg(WorldShrink::bytesOf(m_root)).arg(were)));

        for (const auto& one : shrunk) {
            QCOMPARE(WorldShrink::putBack(m_root, one), End::Done);
            QCOMPARE(bytesIn(one.origin), m_zips.value(one.origin));
            QCOMPARE(QFileInfo(one.origin).lastModified().toMSecsSinceEpoch(), one.madeMs);
        }
        QVERIFY(WorldShrink::shrunkOf(m_root).isEmpty());
        QVERIFY(!QFileInfo::exists(WorldShrink::folderOf(m_root)));
    }

    // The older one goes first, and what the newer one needs of it has to stay.
    void anyOneCanGoFirst()
    {
        play();
        shrinkAll();
        if (QTest::currentTestFailed())
            return;
        const auto shrunk = WorldShrink::shrunkOf(m_root);
        QCOMPARE(WorldShrink::putBack(m_root, shrunk.last()), End::Done);
        WorldShrink::clearUnfinished(m_root);
        QCOMPARE(WorldShrink::putBack(m_root, shrunk.first()), End::Done);
        QCOMPARE(bytesIn(shrunk.first().origin), m_zips.value(shrunk.first().origin));
    }

    void damageIsNoticed()
    {
        play();
        shrinkAll();
        if (QTest::currentTestFailed())
            return;
        const QDir folder(WorldShrink::folderOf(m_root));
        for (const QString& name : folder.entryList({ "*.pack" }, QDir::Files)) {
            QByteArray bytes = bytesIn(folder.filePath(name));
            bytes[bytes.size() / 2] = static_cast<char>(~bytes.at(bytes.size() / 2));
            put(folder.filePath(name), bytes);
        }
        const auto shrunk = WorldShrink::shrunkOf(m_root);
        QCOMPARE(WorldShrink::putBack(m_root, shrunk.last()), End::NotTheSame);
        // Nothing half made, and what there is stays.
        QVERIFY(!QFileInfo::exists(shrunk.last().origin));
        QVERIFY(!QFileInfo::exists(shrunk.last().origin + ".new"));
        QCOMPARE(WorldShrink::shrunkOf(m_root).size(), 2);
    }

    // A list that cannot be read may need any of the packs.
    void aBrokenListKeepsThePacks()
    {
        play();
        shrinkAll();
        if (QTest::currentTestFailed())
            return;
        const auto shrunk = WorldShrink::shrunkOf(m_root);
        put(shrunk.last().list, "not a list");
        const auto packs = QDir(WorldShrink::folderOf(m_root)).entryList({ "*.pack" });
        QCOMPARE(WorldShrink::putBack(m_root, shrunk.first()), End::Done);
        WorldShrink::clearUnfinished(m_root);
        QCOMPARE(QDir(WorldShrink::folderOf(m_root)).entryList({ "*.pack" }), packs);
    }

    void stoppedAnywhereKeepsTheZip()
    {
        play();
        if (QTest::currentTestFailed())
            return;
        const BackupFile one = WorldShrink::shrinkable(backups()).first();
        for (int after = 0; after < 400; after = after * 2 + 1) {
            std::atomic_int asked{ 0 };
            WorldShrink::Watch watch;
            watch.stop = [&asked, after] { return asked++ >= after; };
            const End end = WorldShrink::shrink(m_root, one, watch);
            if (end == End::Done)
                break;
            QCOMPARE(end, End::Stopped);
            QCOMPARE(bytesIn(one.path), m_zips.value(one.path));
            WorldShrink::clearUnfinished(m_root);
            QCOMPARE(WorldShrink::bytesOf(m_root), 0);
        }
    }

    // The power went between the last two steps.
    void finishesWhatWasCutOff()
    {
        play();
        shrinkAll();
        if (QTest::currentTestFailed())
            return;
        const auto shrunk = WorldShrink::shrunkOf(m_root);
        BackupFile again;
        again.path = shrunk.first().origin;
        again.world = "World";
        put(again.path, m_zips.value(again.path));
        QVERIFY(WorldShrink::shrunkOf(m_root).first().both);
        QCOMPARE(WorldShrink::shrink(m_root, again), End::Done);
        QVERIFY(!QFileInfo::exists(again.path));
        QCOMPARE(WorldShrink::shrunkOf(m_root).size(), 2);
    }

    // Another file has the name now. Neither is lost.
    void anotherFileOfTheSameName()
    {
        play();
        shrinkAll();
        if (QTest::currentTestFailed())
            return;
        const auto shrunk = WorldShrink::shrunkOf(m_root);
        const QByteArray other = m_zips.value(backups().first().path);
        put(shrunk.first().origin, other);
        QCOMPARE(WorldShrink::putBack(m_root, shrunk.first()), End::Busy);
        QCOMPARE(bytesIn(shrunk.first().origin), other);
        BackupFile it;
        it.path = shrunk.first().origin;
        QCOMPARE(WorldShrink::shrink(m_root, it), End::Done);
        QCOMPARE(WorldShrink::shrunkOf(m_root).size(), 3);
    }

    // The way the Worlds page does it: a zip for the moment, and the world out of that.
    void aWorldComesOutOfIt()
    {
        play();
        shrinkAll();
        if (QTest::currentTestFailed())
            return;
        const auto oldest = WorldShrink::shrunkOf(m_root).last();
        const QString zip = WorldShrink::folderOf(m_root) + "/restoring.zip";
        QCOMPARE(WorldShrink::writeZip(m_root, oldest, zip), End::Done);
        QString error;
        QVERIFY2(WorldBackup::restoreBackup(m_root, m_root + "/minecraft/saves", "World", zip, &error), qPrintable(error));
        QCOMPARE(bytesIn(m_world + "/region/r.0.0.mca"), region(100, 5));
        QCOMPARE(bytesIn(m_world + "/region/r.1.1.mca"), region(900, 5, 6, 3));
        QCOMPARE(bytesIn(m_world + "/DIM-1/region/r.0.0.mca"), region(1300, 5, 9));
        QCOMPARE(bytesIn(m_world + "/playerdata/3.dat"), chunk(3003, 5).first(900));
        QCOMPARE(WorldShrink::shrunkOf(m_root).size(), 2);
    }

    void noZipIsLeftAlone()
    {
        const QString path = m_root + "/backups/worlds/World/a.zip";
        put(path, QByteArray(100000, 'z'));
        BackupFile one;
        one.path = path;
        QCOMPARE(WorldShrink::shrink(m_root, one), End::Unreadable);
        QVERIFY(QFileInfo::exists(path));
    }

    void theModsListGoesAlong()
    {
        play();
        if (QTest::currentTestFailed())
            return;
        const QString folder = m_root + "/minecraft/ftbbackups3";
        QJsonArray list;
        QStringList names;
        for (const auto& [path, bytes] : m_zips.asKeyValueRange()) {
            const QString name = QFileInfo(path).fileName();
            names.append(name);
            put(folder + "/" + name, bytes);
            list.append(QJsonObject{ { "file", name }, { "world_name", "World" }, { "time", 1000 + static_cast<int>(names.size()) } });
            QFile::remove(path);
        }
        put(folder + "/backups.json", QJsonDocument(list).toJson());
        for (const BackupFile& one : WorldShrink::shrinkable(backups()))
            QCOMPARE(WorldShrink::shrink(m_root, one), End::Done);
        QCOMPARE(QJsonDocument::fromJson(bytesIn(folder + "/backups.json")).array().size(), 1);
        for (const auto& one : WorldShrink::shrunkOf(m_root)) {
            QCOMPARE(one.maker, BackupFile::Maker::Ftb);
            QCOMPARE(WorldShrink::putBack(m_root, one), End::Done);
        }
        QCOMPARE(QJsonDocument::fromJson(bytesIn(folder + "/backups.json")).array(), list);
    }

    // PORTAL_SHRINK_TRY=<folder made like an instance>: real backups, on a copy. Says what it saved and how long it took.
    void realOnes()
    {
        const QString root = qEnvironmentVariable("PORTAL_SHRINK_TRY");
        if (root.isEmpty())
            QSKIP("Only by hand");
        QHash<QString, QByteArray> sums;
        const auto sumOf = [](const QString& path) {
            QFile file(path);
            QCryptographicHash sum(QCryptographicHash::Sha256);
            return file.open(QIODevice::ReadOnly) && sum.addData(&file) ? sum.result() : QByteArray();
        };
        const auto all = WorldShrink::shrinkable(PortalSettings::worldBackupsOf(root, QDateTime::currentMSecsSinceEpoch()));
        QElapsedTimer clock;
        qint64 were = 0;
        for (const BackupFile& one : all) {
            sums.insert(one.path, sumOf(one.path));
            clock.start();
            const End end = WorldShrink::shrink(root, one);
            were += one.bytes;
            qInfo("%s: %.0f MB, end %d, %.1f s, all shrunk now %.0f of %.0f MB", qPrintable(QFileInfo(one.path).fileName()), double(one.bytes) / 1e6, int(end),
                  double(clock.elapsed()) / 1000, double(WorldShrink::bytesOf(root)) / 1e6, double(were) / 1e6);
            QCOMPARE(end, End::Done);
        }
        for (const auto& one : WorldShrink::shrunkOf(root)) {
            clock.start();
            QCOMPARE(WorldShrink::putBack(root, one), End::Done);
            qInfo("%s back in %.1f s", qPrintable(QFileInfo(one.origin).fileName()), double(clock.elapsed()) / 1000);
            QCOMPARE(sumOf(one.origin), sums.value(one.origin));
        }
    }
};

QTEST_GUILESS_MAIN(BackupVaultTest)

#include "BackupVault_test.moc"
