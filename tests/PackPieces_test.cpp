// SPDX-License-Identifier: GPL-3.0-only
// A pack put together from an instance and the stretches that were fetched: it holds the same files as the whole one,
// and whatever does not fit together is an error.

#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <zlib.h>

#include "FileSystem.h"
#include "archive/ArchiveReader.h"
#include "net/RangeSink.h"
#include "packsource/PackPieces.h"

using namespace PackPieces;

namespace {

struct File {
    QByteArray name;
    QByteArray content;
    bool packed = true;
    bool sizesBehind = false;
};

void put(QByteArray* to, quint32 value, int bytes)
{
    for (int i = 0; i < bytes; ++i)
        to->append(static_cast<char>(value >> (8 * i)));
}

QByteArray deflated(const QByteArray& content)
{
    z_stream stream{};
    deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    QByteArray out(static_cast<qsizetype>(deflateBound(&stream, static_cast<uLong>(content.size()))), '\0');
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(content.constData()));
    stream.avail_in = static_cast<uInt>(content.size());
    stream.next_out = reinterpret_cast<Bytef*>(out.data());
    stream.avail_out = static_cast<uInt>(out.size());
    deflate(&stream, Z_FINISH);
    out.resize(static_cast<qsizetype>(stream.total_out));
    deflateEnd(&stream);
    return out;
}

QByteArray zipOf(const QList<File>& files)
{
    QByteArray out;
    QByteArray list;
    for (const File& file : files) {
        const auto crc = static_cast<quint32>(crc32(0, reinterpret_cast<const Bytef*>(file.content.constData()), static_cast<uInt>(file.content.size())));
        const QByteArray data = file.packed ? deflated(file.content) : file.content;
        const qsizetype at = out.size();
        const auto common = [&](QByteArray* to, bool sizes) {
            put(to, 20, 2);
            put(to, file.sizesBehind ? 8 : 0, 2);
            put(to, file.packed ? 8 : 0, 2);
            put(to, 0x5a210000, 4);
            put(to, sizes ? crc : 0, 4);
            put(to, sizes ? static_cast<quint32>(data.size()) : 0, 4);
            put(to, sizes ? static_cast<quint32>(file.content.size()) : 0, 4);
            put(to, static_cast<quint32>(file.name.size()), 2);
        };
        put(&out, 0x04034b50, 4);
        common(&out, !file.sizesBehind);
        put(&out, 4, 2);
        out += file.name + QByteArray("\x99\x99\x00\x00", 4) + data;
        if (file.sizesBehind) {
            put(&out, 0x08074b50, 4);
            put(&out, crc, 4);
            put(&out, static_cast<quint32>(data.size()), 4);
            put(&out, static_cast<quint32>(file.content.size()), 4);
        }
        put(&list, 0x02014b50, 4);
        put(&list, 20, 2);
        common(&list, true);
        put(&list, 0, 2);
        put(&list, 0, 2);
        put(&list, 0, 2);
        put(&list, 0, 2);
        put(&list, 0, 4);
        put(&list, static_cast<quint32>(at), 4);
        list += file.name;
    }
    const qsizetype at = out.size();
    out += list;
    put(&out, 0x06054b50, 4);
    put(&out, 0, 4);
    put(&out, static_cast<quint32>(files.size()), 2);
    put(&out, static_cast<quint32>(files.size()), 2);
    put(&out, static_cast<quint32>(list.size()), 4);
    put(&out, static_cast<quint32>(at), 4);
    put(&out, 7, 2);
    return out + "comment";
}

QByteArray noise(int size, int seed)
{
    QByteArray out(size, '\0');
    quint32 x = 2463534242U + static_cast<quint32>(seed);
    for (char& c : out) {
        x ^= x << 13U;
        x ^= x >> 17U;
        x ^= x << 5U;
        c = static_cast<char>(x);
    }
    return out;
}

std::optional<QList<Entry>> listOf(const QByteArray& zip)
{
    const auto end = findEnd(zip.last(std::min(zip.size(), static_cast<qsizetype>(TAIL))), zip.size());
    return end ? readList(QByteArrayView(zip).sliced(end->at, end->size), *end) : std::nullopt;
}

// What a server would have sent for the plan.
QByteArray partsOf(const QByteArray& zip, const Plan& plan)
{
    QByteArray out;
    for (const Span& span : plan.spans)
        out += zip.sliced(span.from, span.size);
    return out;
}

QMap<QString, QByteArray> filesIn(const QString& path)
{
    QMap<QString, QByteArray> out;
    MMCZip::ArchiveReader reader(path);
    const auto done = reader.parse([&out](MMCZip::ArchiveReader::File* file) -> Result<bool> {
        const QString name = file->filename();
        const auto bytes = file->readAll();
        if (!bytes)
            return std::unexpected(bytes.error());
        out.insert(name, *bytes);
        return false;
    });
    return done ? out : QMap<QString, QByteArray>();
}

}  // namespace

class PackPiecesTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    QList<File> m_files;
    QByteArray m_zip;

    void here(const QString& path, const QByteArray& content)
    {
        QVERIFY(FS::write(m_dir.filePath("game/" + path), content).has_value());
    }

   private slots:
    void initTestCase()
    {
        m_files = { { "modrinth.index.json", "{\"formatVersion\":1}" },
                    { "overrides/", "", false },
                    { "overrides/resourcepacks/big.zip", noise(900000, 1), false },
                    { "overrides/mods/own.jar", noise(300000, 2) },
                    { "overrides/config/changed.toml", QByteArray("new = true\n").repeated(4000), true, true },
                    { "overrides/config/empty.txt", "" },
                    { "client-overrides/mods/off.jar", noise(200000, 3) },
                    { "overrides/mods/new.jar", noise(250000, 4) } };
        m_zip = zipOf(m_files);
        here("resourcepacks/big.zip", m_files.at(2).content);
        here("mods/own.jar", m_files.at(3).content);
        here("mods/off.jar.disabled", m_files.at(6).content);
        // The right size and other bytes, as a setting that was changed in the game can have.
        here("config/changed.toml", QByteArray("new = fals\n").repeated(4000));
    }

    void together()
    {
        const auto entries = listOf(m_zip);
        QVERIFY(entries.has_value());
        QCOMPARE(entries->size(), m_files.size());
        const Plan plan = planFor(*entries, m_dir.filePath("game"));
        QCOMPARE(plan.here.size(), 3);
        QVERIFY2(plan.fetch < 270000, qPrintable(QString::number(plan.fetch)));

        QVERIFY(FS::write(m_dir.filePath("parts"), partsOf(m_zip, plan)).has_value());
        const auto done = assemble(plan, m_dir.filePath("parts"), m_dir.filePath("out.zip"));
        QVERIFY2(done.has_value(), qPrintable(done ? QString() : done.error()));
        QVERIFY(FS::write(m_dir.filePath("whole.zip"), m_zip).has_value());
        const auto whole = filesIn(m_dir.filePath("whole.zip"));
        QCOMPARE(whole.size(), m_files.size());
        QCOMPARE(filesIn(m_dir.filePath("out.zip")), whole);
    }

    void damaged()
    {
        const Plan plan = planFor(*listOf(m_zip), m_dir.filePath("game"));
        QByteArray parts = partsOf(m_zip, plan);
        parts[parts.size() - 1000] = static_cast<char>(parts.at(parts.size() - 1000) ^ 1);
        QVERIFY(FS::write(m_dir.filePath("parts"), parts).has_value());
        QVERIFY(!assemble(plan, m_dir.filePath("parts"), m_dir.filePath("out.zip")).has_value());
        QVERIFY(FS::write(m_dir.filePath("parts"), partsOf(m_zip, plan).first(5000)).has_value());
        QVERIFY(!assemble(plan, m_dir.filePath("parts"), m_dir.filePath("out.zip")).has_value());

        // A file of the instance that changed after it was looked at.
        QVERIFY(FS::write(m_dir.filePath("parts"), partsOf(m_zip, plan)).has_value());
        here("mods/own.jar", noise(300000, 9));
        QVERIFY(!assemble(plan, m_dir.filePath("parts"), m_dir.filePath("out.zip")).has_value());
        here("mods/own.jar", m_files.at(3).content);
    }

    void oddZips()
    {
        QVERIFY(!listOf(m_zip.first(m_zip.size() - 1)).has_value());
        QVERIFY(!listOf("PK" + m_zip).has_value());
        QVERIFY(!listOf(zipOf({ { "a", "1" }, { "a", "2" } })).has_value());
        // Two names for the same place in the file.
        QByteArray twice = zipOf({ { "a", "1" }, { "b", "1" } });
        const qsizetype second = twice.lastIndexOf(QByteArray("PK\x01\x02", 4));
        qToLittleEndian<quint32>(0, twice.data() + second + 42);
        QVERIFY(!listOf(twice).has_value());
        // Encrypted.
        QByteArray locked = zipOf({ { "a", "1" } });
        locked[locked.lastIndexOf(QByteArray("PK\x01\x02", 4)) + 8] = 1;
        QVERIFY(!listOf(locked).has_value());
        QVERIFY(listOf(zipOf({ { "a", "1" } })).has_value());
    }

    void outside()
    {
        Entry entry;
        entry.name = "overrides/../../secret.txt";
        QCOMPARE(placeOf(entry), QString());
        entry.name = "overrides/C:/secret.txt";
        QCOMPARE(placeOf(entry), QString());
        entry.name = "overrides/config/a.toml";
        QCOMPARE(placeOf(entry), QString("config/a.toml"));
        entry.name = "manifest.json";
        QCOMPARE(placeOf(entry), QString());
    }

    void longStretchesAreCut()
    {
        QList<Entry> entries(1);
        entries[0].name = "overrides/big";
        entries[0].size = entries[0].packed = 40 * 1024 * 1024;
        entries[0].offset = 100;
        entries[0].room = entries[0].packed + 50;
        entries[0].crc = 1;
        const Plan plan = planFor(entries, m_dir.filePath("game"));
        QCOMPARE(plan.spans.size(), 3);
        QCOMPARE(plan.spans.at(1).from, plan.spans.at(0).from + plan.spans.at(0).size);
        QCOMPARE(plan.spans.at(2).to, plan.spans.at(1).to + plan.spans.at(1).size);
        QCOMPARE(plan.fetch, entries.at(0).room);
    }

    void answers()
    {
        qint64 whole = 0;
        QVERIFY(Net::RangeSink::fits("bytes 10-19/4096", 10, 10, &whole));
        QCOMPARE(whole, 4096);
        QVERIFY(!Net::RangeSink::fits("bytes 0-19/4096", 10, 10, &whole));
        QVERIFY(!Net::RangeSink::fits("bytes 10-18/4096", 10, 10, &whole));
        QVERIFY(!Net::RangeSink::fits("bytes 10-19/*", 10, 10, &whole));
        QVERIFY(!Net::RangeSink::fits("bytes 10-19/15", 10, 10, &whole));
        QVERIFY(!Net::RangeSink::fits("", 10, 10, &whole));
    }
};

QTEST_GUILESS_MAIN(PackPiecesTest)

#include "PackPieces_test.moc"
