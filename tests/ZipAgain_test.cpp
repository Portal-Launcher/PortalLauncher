// SPDX-License-Identifier: GPL-3.0-only
#include <QDirIterator>
#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>

#include "archive/ArchiveReader.h"
#include "archive/ArchiveWriter.h"
#include "archive/ZipAgain.h"

class ZipAgainTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;

    QString at(const QString& name) const { return m_dir.filePath(name); }

    static QByteArray noise(qsizetype size, quint32 seed)
    {
        QByteArray out(size, Qt::Uninitialized);
        QRandomGenerator dice(seed);
        // Half of it packs, half does not, as in a region file.
        for (qsizetype i = 0; i < size; i++)
            out[i] = (i / 4096) % 2 ? '\0' : static_cast<char>(dice.bounded(256));
        return out;
    }

    void write(const QString& name, const QByteArray& data)
    {
        QVERIFY(QDir().mkpath(QFileInfo(at(name)).path()));
        QFile file(at(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), data.size());
    }

    QList<ZipAgain::Item> items() const
    {
        QList<ZipAgain::Item> out;
        QDirIterator it(at("world"), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QFileInfo file = it.nextFileInfo();
            out.append({ file.filePath(), "world/" + QDir(at("world")).relativeFilePath(file.filePath()), file.lastModified() });
        }
        return out;
    }

    // Read by the reader that restores backups.
    void isTheWorld(const QString& zip)
    {
        const auto wanted = items();
        int seen = 0;
        MMCZip::ArchiveReader reader(zip);
        const auto read = reader.parse([&](MMCZip::ArchiveReader::File* file) -> Result<bool> {
            for (const auto& item : wanted) {
                if (item.name != file->filename())
                    continue;
                QFile own(item.path);
                const auto data = file->readAll();
                if (own.open(QIODevice::ReadOnly) && data && *data == own.readAll() && file->dateTime().toSecsSinceEpoch() == item.changed.toSecsSinceEpoch())
                    seen++;
            }
            return false;
        });
        QVERIFY(read);
        QCOMPARE(seen, wanted.size());
    }

   private slots:
    void initTestCase()
    {
        write("world/level.dat", noise(3000, 1));
        write("world/empty.txt", {});
        write(QString::fromUtf8("world/datapacks/Zoë's 庭.txt"), "hello");
        for (int i = 0; i < 12; i++)
            write(QString("world/region/r.%1.0.mca").arg(i), noise(900000 + i * 4096, 10 + i));
        // Past what is held in memory.
        write("world/data/far.sqlite", noise(50 * 1024 * 1024, 5));
    }

    void fromNothing()
    {
        const auto made = ZipAgain::make(items(), at("one.zip"));
        QVERIFY(made);
        QCOMPARE(made->files, 16);
        QCOMPARE(made->taken, 0);
        isTheWorld(at("one.zip"));
    }

    void onlyWhatChangedIsPacked()
    {
        QByteArray other = noise(900000, 10);
        other[4100] = 'x';  // the same size
        write("world/region/r.0.0.mca", other);
        write("world/region/r.99.0.mca", noise(500000, 77));
        QVERIFY(QFile::remove(at("world/region/r.5.0.mca")));
        const auto made = ZipAgain::make(items(), at("two.zip"), at("one.zip"));
        QVERIFY(made);
        QCOMPARE(made->files, 16);
        QCOMPARE(made->taken, 13);  // all but the changed, the new and the empty one
        isTheWorld(at("two.zip"));
        // And it needs no other.
        QVERIFY(QFile::remove(at("one.zip")));
        isTheWorld(at("two.zip"));
    }

    void damageIsNotPassedOn()
    {
        QFile zip(at("two.zip"));
        QVERIFY(zip.open(QIODevice::ReadWrite));
        for (qint64 pos = 200000; pos < zip.size() - 100000; pos += 400000) {
            QVERIFY(zip.seek(pos));
            zip.write("broken");
        }
        zip.close();
        const auto made = ZipAgain::make(items(), at("three.zip"), at("two.zip"));
        QVERIFY(made);
        QVERIFY(made->taken < 13);
        isTheWorld(at("three.zip"));
        write("cut.zip", QByteArray("PK\x03\x04 and not much more"));
        QVERIFY(ZipAgain::make(items(), at("four.zip"), at("cut.zip")));
        isTheWorld(at("four.zip"));
    }

    void afterTheOldWriter()
    {
        {
            MMCZip::ArchiveWriter writer(at("old.zip"));
            QVERIFY(writer.open());
            for (const auto& item : items())
                QVERIFY(writer.addFile(item.path, item.name));
            QVERIFY(writer.close());
        }
        const auto made = ZipAgain::make(items(), at("new.zip"), at("old.zip"));
        QVERIFY(made);
        QCOMPARE(made->taken, 15);
        isTheWorld(at("new.zip"));
    }

    void oneThatCannotBeRead()
    {
        auto all = items();
        all.insert(2, { at("world/not-there"), "world/not-there", QDateTime::currentDateTime() });
        const auto made = ZipAgain::make(all, at("bad.zip"));
        QVERIFY(!made);
        QCOMPARE(made.error(), QString("world/not-there"));
    }

    // PORTAL_BIG_WORLD and PORTAL_BIG_ZIP: how long a real one takes.
    void aRealOne()
    {
        const QString world = qEnvironmentVariable("PORTAL_BIG_WORLD");
        if (world.isEmpty())
            QSKIP("no world given");
        QList<ZipAgain::Item> all;
        QDirIterator it(world, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QFileInfo file = it.nextFileInfo();
            all.append({ file.filePath(), QFileInfo(world).fileName() + '/' + QDir(world).relativeFilePath(file.filePath()), file.lastModified() });
        }
        for (const QString& last : { QString(), qEnvironmentVariable("PORTAL_BIG_ZIP") }) {
            QElapsedTimer clock;
            clock.start();
            const auto made = ZipAgain::make(all, at("big.zip"), last);
            QVERIFY(made);
            qInfo() << "after" << (last.isEmpty() ? "nothing" : "an older one") << clock.elapsed() << "ms" << made->files << "files" << made->bytes / 1000000 << "MB," << made->taken << "taken over";
        }
    }
};

QTEST_GUILESS_MAIN(ZipAgainTest)

#include "ZipAgain_test.moc"
