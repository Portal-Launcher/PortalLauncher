// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "portalsettings/WorldBackups.h"

using namespace PortalSettings;

namespace {

constexpr qint64 kHour = 60LL * 60 * 1000;

// An empty zip is only its end; what comes before it does not matter to anything here.
const QByteArray kEnd = QByteArray("PK\x05\x06", 4) + QByteArray(18, '\0');

}  // namespace

class WorldBackupsTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_case = 0;
    QString m_root;
    qint64 m_now = 0;

    QString at(const QString& path) const { return QDir(m_root).filePath(path); }
    QString put(const QString& path, const QByteArray& bytes, qint64 hoursAgo)
    {
        const QString full = at(path);
        QDir().mkpath(QFileInfo(full).path());
        QFile file(full);
        if (!file.open(QIODevice::ReadWrite | QIODevice::Truncate) || file.write(bytes) != bytes.size() || !file.flush() ||
            !file.setFileTime(QDateTime::fromMSecsSinceEpoch(m_now - hoursAgo * kHour), QFileDevice::FileModificationTime))
            return {};
        return full;
    }
    QString zip(const QString& path, qint64 hoursAgo) { return put(path, "stuff" + kEnd, hoursAgo); }
    QStringList trimmed(int keep) const
    {
        QStringList names;
        for (const BackupFile& file : trimmable(worldBackupsOf(m_root, m_now), keep))
            names.append(QFileInfo(file.path).fileName());
        names.sort();
        return names;
    }
    void ftbList(const QList<std::pair<QString, QString>>& files)
    {
        QJsonArray lines;
        qint64 time = 1788803894543;
        for (const auto& [file, world] : files)
            lines.append(QJsonObject{ { "index", static_cast<int>(lines.size()) }, { "success", true }, { "time", time++ }, { "file", file }, { "world_name", world } });
        QVERIFY(!put("minecraft/ftbbackups3/backups.json", QJsonDocument(lines).toJson(), 0).isEmpty());
    }

   private slots:
    void init()
    {
        m_root = QDir(m_dir.path()).filePath(QString::number(++m_case));
        QVERIFY(QDir().mkpath(m_root));
        m_now = QDateTime::currentMSecsSinceEpoch();
    }

    void theEndTellsAWholeZip()
    {
        QVERIFY(isWholeZip(put("a.zip", kEnd, 2)));
        QVERIFY(isWholeZip(put("b.zip", QByteArray(200000, 'x') + kEnd, 2)));
        QByteArray commented = kEnd;
        commented[20] = 5;
        QVERIFY(isWholeZip(put("c.zip", commented + "hello", 2)));
        QVERIFY(!isWholeZip(put("d.zip", "PK\x03\x04" + QByteArray(200000, 'x'), 2)));
        // The four bytes by chance in the middle of what was packed.
        QVERIFY(!isWholeZip(put("e.zip", kEnd + QByteArray(500, 'x'), 2)));
        QVERIFY(!isWholeZip(put("f.zip", {}, 2)));
        QVERIFY(!isWholeZip(at("missing.zip")));
    }

    void theNewestOfEachWorldStay()
    {
        for (int i = 1; i <= 4; i++) {
            zip(QStringLiteral("backups/worlds/One/one-%1.zip").arg(i), i);
            zip(QStringLiteral("minecraft/ftbbackups3/ftb-%1.zip").arg(i), i);
        }
        zip("backups/worlds/Two/two.zip", 900);
        zip("backups/worlds/One/old-manual.zip", 999);
        ftbList({ { "ftb-1.zip", "A" }, { "ftb-2.zip", "B" }, { "ftb-3.zip", "A" }, { "ftb-4.zip", "A" } });
        QCOMPARE(trimmed(3), QStringList({ "one-4.zip" }));
        QCOMPARE(trimmed(1), QStringList({ "ftb-3.zip", "ftb-4.zip", "one-2.zip", "one-3.zip", "one-4.zip" }));
        // Nobody can ask for all of them to go.
        QCOMPARE(trimmed(0), trimmed(1));
    }

    void brokenOnesGoAndNeverCount()
    {
        put("minecraft/ftbbackups3/cut-new.zip", "PK\x03\x04stuff", 2);
        put("minecraft/ftbbackups3/cut-now.zip", "PK\x03\x04stuff", 0);
        zip("minecraft/ftbbackups3/good.zip", 5);
        zip("minecraft/ftbbackups3/unknown.zip", 6);
        ftbList({ { "good.zip", "A" } });
        // The one still being written, the last good one and the one of an unknown world stay.
        QCOMPARE(trimmed(1), QStringList({ "cut-new.zip" }));
        // With nothing whole beside it, half a world is all there is.
        put("backups/worlds/Gone/cut.zip", "PK\x03\x04stuff", 50);
        QCOMPARE(trimmed(1), QStringList({ "cut-new.zip" }));
    }

    void withoutTheModsListNothingWholeGoes()
    {
        for (int i = 1; i <= 6; i++)
            zip(QStringLiteral("minecraft/ftbbackups3/%1.zip").arg(i), i);
        QVERIFY(trimmed(1).isEmpty());
        put("minecraft/ftbbackups3/backups.json", "{ not a list", 0);
        QVERIFY(trimmed(1).isEmpty());
        QVERIFY(leaveFtbList(at("minecraft/ftbbackups3"), { "1.zip" }).isEmpty());
        QCOMPARE(QFileInfo(at("minecraft/ftbbackups3/backups.json")).size(), 12);
    }

    void theModsListFollowsAndComesBack()
    {
        ftbList({ { "1.zip", "A" }, { "2.zip", "A" }, { "3.zip", "A" } });
        const QString folder = at("minecraft/ftbbackups3");
        const auto lines = [&folder] {
            QFile file(folder + "/backups.json");
            return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).array() : QJsonArray();
        };
        const QJsonArray before = lines();
        const QJsonArray gone = leaveFtbList(folder, { "1.zip", "2.zip", "other.zip" });
        QCOMPARE(gone.size(), 2);
        QCOMPARE(lines().size(), 1);
        QVERIFY(returnToFtbList(folder, gone));
        QCOMPARE(lines(), before);
        QVERIFY(returnToFtbList(folder, gone));
        QCOMPARE(lines(), before);
    }

    void aCompleteBackupGetsItsName()
    {
        const QString whole = zip("backups/worlds/World/whole.zip.part", 3);
        const QString fresh = zip("backups/worlds/World/fresh.zip.part", 0);
        const QString taken = zip("backups/worlds/World/taken.zip.part", 3);
        zip("backups/worlds/World/taken.zip", 3);
        const QString cut = put("backups/worlds/World/cut.zip.part", "PK\x03\x04stuff", 3);
        const QString last = put("backups/worlds/Gone/cut.zip.part", "PK\x03\x04stuff", 3);
        const Settled settled = settleBackups(m_root, m_now);
        QCOMPARE(settled.named, 1);
        QCOMPARE(settled.removed, 1);
        QCOMPARE(settled.bytes, 9);
        QVERIFY(!QFile::exists(whole));
        QVERIFY(QFile::exists(at("backups/worlds/World/whole.zip")));
        QVERIFY(QFile::exists(fresh));
        QVERIFY(QFile::exists(taken));
        QVERIFY(!QFile::exists(cut));
        // The world is gone and there is no other backup of it.
        QVERIFY(QFile::exists(last));
    }

    void whatAnImportLeft()
    {
        const auto make = [this](const QString& name, const QString& extra) {
            put(name + "/mmc-pack.json", "{}", 5);
            QDir().mkpath(at(name + "/minecraft/mods"));
            if (!extra.isEmpty())
                put(name + '/' + extra, "x", 5);
        };
        make("half", {});
        make("worlds", "minecraft/saves/W/level.dat");
        make("real", "instance.cfg");
        make("damaged", "instance.cfg.previous");
        make(".tmp", {});
        QDir().mkpath(at("own folder/minecraft"));
        // Fresh folders may be an import that is still going on.
        QVERIFY(halfInstances({ m_root }, m_now).isEmpty());
        const auto found = halfInstances({ m_root }, m_now + 2 * kHour);
        QCOMPARE(found.size(), 2);
        QCOMPARE(QFileInfo(found.at(0).path).fileName(), QStringLiteral("half"));
        QCOMPARE(found.at(0).worlds, 0);
        QCOMPARE(found.at(1).worlds, 1);
    }
};

QTEST_GUILESS_MAIN(WorldBackupsTest)

#include "WorldBackups_test.moc"
