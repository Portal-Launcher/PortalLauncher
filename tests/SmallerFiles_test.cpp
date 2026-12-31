// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <filesystem>

#include "diskpress/Press.h"
#include "diskpress/Smaller.h"
#include "store/StoreGuard.h"
#include "worldspace/PackTighter.h"

using namespace DiskPress;

namespace {

void write(const QString& path, const QByteArray& bytes, int daysOld = 3)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush());
    QVERIFY(file.setFileTime(QDateTime::currentDateTime().addDays(-daysOld), QFileDevice::FileModificationTime));
}

QByteArray read(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QByteArray text(int size)
{
    QByteArray out;
    for (int i = 0; out.size() < size; i++)
        out += "key." + QByteArray::number(i) + " = some setting of a mod\n";
    return out;
}

QByteArray noise(int size, quint32 seed)
{
    QRandomGenerator random(seed);
    QByteArray out(size, '\0');
    for (char& c : out)
        c = static_cast<char>(random.generate());
    return out;
}

// Chunks close together, and behind the end of each the old text Minecraft leaves there.
QByteArray region()
{
    QByteArray out(8192, '\0');
    const QByteArray junk = text(4096);
    for (int i = 0; i < 200; i++) {
        const QByteArray stored = noise(700 + i, static_cast<quint32>(i));
        qToBigEndian<quint32>(static_cast<quint32>((out.size() / 4096) << 8 | 1), out.data() + i * 4);
        qToBigEndian<quint32>(static_cast<quint32>(1700000000 + i), out.data() + 4096 + i * 4);
        QByteArray sector(5, '\2');
        qToBigEndian<quint32>(static_cast<quint32>(stored.size() + 1), sector.data());
        sector += stored;
        out += sector + junk.first(4096 - sector.size());
    }
    return out;
}

}  // namespace

class SmallerFilesTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    Places m_places;
    QString m_root;
    std::atomic_bool m_go{ false };

    Run all(bool press)
    {
        Run sum;
        for (int kind = 0; kind < KINDS; kind++) {
            const Watch watch{ m_go, {}, true };
            const Run run = press ? DiskPress::press(m_places, static_cast<Kind>(kind), watch) : unpress(m_places, static_cast<Kind>(kind), watch);
            sum.count += run.count;
            sum.saved += run.saved;
            sum.busy += run.busy;
        }
        return sum;
    }

   private slots:
    void initTestCase()
    {
        if (!possible(m_dir.path()))
            QSKIP("Only Windows on an NTFS drive can do this");
        m_root = m_dir.filePath("instances/A pack with a rather long name 1.20.1");
        m_places.homes = { { m_root, m_root + "/minecraft/saves" } };
        m_places.stores = { m_dir.filePath("cache/content") };
        m_places.game = { m_dir.filePath("libraries") };
        m_places.notes = m_dir.filePath("portal/packed-files");
    }

    void everythingIsSmallerAndTheSame()
    {
        const QString world = m_root + "/minecraft/saves/World";
        const QString land = world + "/region/r.0.0.mca";
        const QString config = m_root + "/minecraft/config/mod.toml";
        const QString mod = m_root + "/minecraft/mods/packed.jar";
        const QString library = m_dir.filePath("libraries/big.jar");
        const QString stored = m_dir.filePath("cache/content/shared.jar");
        const QString shared = m_root + "/minecraft/mods/shared.jar";
        write(land, region());
        write(world + "/level.dat", text(20000));
        write(world + "/session.lock", "x");
        write(config, text(60000));
        write(mod, noise(90000, 7));
        write(library, text(300000));
        write(stored, text(200000));
        std::filesystem::create_hard_link(stored.toStdWString(), shared.toStdWString());
        QVERIFY(StoreGuard::close(stored));
        const QStringList files{ config, mod, library, stored, shared, world + "/level.dat", world + "/session.lock" };
        QHash<QString, std::pair<QByteArray, QDateTime>> before;
        for (const QString& file : files)
            before.insert(file, { read(file), QFileInfo(file).lastModified() });
        const QByteArray oldLand = read(land);
        const QDateTime landTime = QFileInfo(land).lastModified();
        const auto same = [&] {
            for (const QString& file : files) {
                QVERIFY2(read(file) == before[file].first, qPrintable(file));
                QCOMPARE(QFileInfo(file).lastModified(), before[file].second);
            }
            QVERIFY(WorldSpace::sameChunks(oldLand, read(land)));
            QCOMPARE(QFileInfo(land).lastModified(), landTime);
        };

        const Run run = all(true);
        same();
        QCOMPARE(run.count, 4);
        QCOMPARE(run.busy, 0);
        QVERIFY(isPressed(land) && isPressed(config) && isPressed(library) && isPressed(stored) && isPressed(shared));
        // The rest of a world is not touched, and a mod that is packed already stays as it is.
        QVERIFY(!isPressed(world + "/level.dat") && !isPressed(mod));
        QVERIFY(StoreGuard::isClosed(stored));
        QVERIFY(takenBy(land) * 2 < oldLand.size());
        QCOMPARE(QDir(world + "/region").entryList(QDir::Files).size(), 1);
        const Tally tally = tallyOf(m_places, Kind::Worlds, m_go);
        QCOMPARE(tally.pressed, 1);
        QVERIFY(tally.are < tally.were);
        // The shared one is one file, whatever number of names it has.
        QCOMPARE(tallyOf(m_places, Kind::Mods, m_go).files, 2);
        // Nothing left to do
        QCOMPARE(all(true).count, 0);

        // The way the game opens a region: it can write, and what it wrote is packed the next time.
        {
            QFile game(land);
            QVERIFY(game.open(QIODevice::ReadWrite) && game.seek(4096) && game.write(oldLand.mid(4096, 4)) == 4);
            QVERIFY(game.setFileTime(landTime, QFileDevice::FileModificationTime));
        }
        QVERIFY(!isPressed(land));
        same();
        QCOMPARE(all(true).count, 1);
        QVERIFY(isPressed(land));

        QCOMPARE(all(false).count, 4);
        same();
        QVERIFY(!isPressed(land) && !isPressed(config) && !isPressed(library) && !isPressed(stored));
        QVERIFY(StoreGuard::isClosed(stored));
        QVERIFY(StoreGuard::open(stored));
    }

    void whatIsInUseStaysAsItIs()
    {
        const QString config = m_root + "/minecraft/config/open.toml";
        const QString fresh = m_root + "/minecraft/config/fresh.toml";
        const QString data = m_root + "/minecraft/config/things.sqlite";
        const QString world = m_root + "/minecraft/saves/World";
        write(config, text(60000));
        write(fresh, text(60000), 0);
        write(data, text(60000));
        QFile open(config);
        QVERIFY(open.open(QIODevice::ReadWrite));
        const WorldSpace::WorldHold game(world);
        QVERIFY(game.held());
        const Run run = all(true);
        QVERIFY(!isPressed(config) && !isPressed(fresh) && !isPressed(data));
        QVERIFY(!isPressed(world + "/region/r.0.0.mca"));
        QCOMPARE(run.busy, 2);
        QCOMPARE(read(config), text(60000));
    }

    void stopsWhenAGameStarts()
    {
        m_go = true;
        const Run run = all(true);
        m_go = false;
        QCOMPARE(run.count, 0);
    }
};

QTEST_GUILESS_MAIN(SmallerFilesTest)

#include "SmallerFiles_test.moc"
