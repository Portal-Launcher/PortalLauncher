// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include "minecraft/runtime/LoaderNeeds.h"

using namespace Runtime;

namespace {

LoaderNeeds needsFrom(const char* file, const QByteArray& contents)
{
    LoaderNeeds needs;
    needs.add(QString::fromLatin1(file), contents);
    return needs;
}

LoaderFacts facts(Loader loader, const char* loaderVersion, const char* minecraft, const char* standsIn = "")
{
    return { loader, QString::fromLatin1(loaderVersion), QString::fromLatin1(standsIn), QString::fromLatin1(minecraft) };
}

void put16(QByteArray& out, quint16 value)
{
    out.append(static_cast<char>(value & 0xff)).append(static_cast<char>(value >> 8));
}
void put32(QByteArray& out, quint32 value)
{
    put16(out, static_cast<quint16>(value & 0xffff));
    put16(out, static_cast<quint16>(value >> 16));
}

/** A small zip. Deflated entries reuse Qt's compressor: its stream without the length, the zlib header and the checksum. */
QByteArray zipOf(const QList<std::pair<QByteArray, QByteArray>>& files, bool deflate, int localExtra = 0, const QByteArray& comment = {})
{
    QByteArray body;
    QByteArray index;
    for (const auto& [name, plain] : files) {
        const QByteArray packed = deflate ? qCompress(plain).mid(6).chopped(4) : plain;
        const auto at = static_cast<quint32>(body.size());
        const quint16 method = deflate ? 8 : 0;

        put32(body, 0x04034b50);
        for (const quint16 value : { quint16(20), quint16(0), method, quint16(0), quint16(0) })
            put16(body, value);
        put32(body, 0);  // the checksum is the loader's business
        put32(body, static_cast<quint32>(packed.size()));
        put32(body, static_cast<quint32>(plain.size()));
        put16(body, static_cast<quint16>(name.size()));
        put16(body, static_cast<quint16>(localExtra));
        body += name + QByteArray(localExtra, 'e') + packed;

        put32(index, 0x02014b50);
        for (const quint16 value : { quint16(20), quint16(20), quint16(0), method, quint16(0), quint16(0) })
            put16(index, value);
        put32(index, 0);
        put32(index, static_cast<quint32>(packed.size()));
        put32(index, static_cast<quint32>(plain.size()));
        put16(index, static_cast<quint16>(name.size()));
        for (int i = 0; i < 4; ++i)
            put16(index, 0);
        put32(index, 0);
        put32(index, at);
        index += name;
    }
    QByteArray out = body + index;
    put32(out, 0x06054b50);
    put16(out, 0);
    put16(out, 0);
    put16(out, static_cast<quint16>(files.size()));
    put16(out, static_cast<quint16>(files.size()));
    put32(out, static_cast<quint32>(index.size()));
    put32(out, static_cast<quint32>(body.size()));
    put16(out, static_cast<quint16>(comment.size()));
    return out + comment;
}

struct CountingReader {
    QByteArray bytes;
    int reads = 0;
    qint64 total = 0;
    int failAt = -1;

    RangeReader reader()
    {
        return [this](qint64 from, qint64 length) -> std::optional<QByteArray> {
            if (reads++ == failAt)
                return std::nullopt;
            total += length;
            return bytes.mid(from, length);
        };
    }
};

}  // namespace

class LoaderNeedsTest : public QObject {
    Q_OBJECT

   private slots:
    void fabricRanges_data()
    {
        QTest::addColumn<QString>("range");
        QTest::addColumn<QString>("version");
        QTest::addColumn<bool>("allowed");
        const auto row = [](const char* range, const char* version, bool allowed) {
            QTest::addRow("%s on %s", range, version) << QString::fromLatin1(range) << QString::fromLatin1(version) << allowed;
        };
        // the case that stopped Quilt 0.26.4, which stands in for Fabric Loader 0.16.4
        row(">=0.16.10", "0.16.4", false);
        row(">=0.16.10", "0.16.10", true);
        row(">=0.16.10", "0.17.0", true);
        // ten is more than nine, which comparing text gets wrong
        row(">=0.16.9", "0.16.10", true);
        row("*", "0.1", true);
        row("", "0.1", true);
        row(">=1.20 <1.20.2-", "1.20.1", true);
        row(">=1.20 <1.20.2-", "1.20.2", false);
        row(">=1.21- <1.21.2-", "1.21", true);
        row(">=1.21.1 <1.22", "1.21", false);
        row("1.20.1", "1.20.1", true);
        row("1.20.1", "1.20.4", false);
        row("=1.21", "1.21.0", true);
        row("~1.20.1", "1.20.6", true);
        row("~1.20.1", "1.21", false);
        row("^0.15.0", "0.18.4", true);
        row("^1.2.0", "2.0.0", false);
        row("1.20.x", "1.20.4", true);
        row("1.20.x", "1.21", false);
        row(">0.15.0", "0.15.0", false);
        row("<=0.15.0", "0.15.0+build.3", true);
        row(">=0.16.0", "0.16.0-beta.1", false);
        row(">=0.16.0-beta.2", "0.16.0-beta.10", true);
        // what cannot be read is not held against a mod
        row(">=${loader}", "0.16.4", true);
        row(">=0.16.10", "local-build", true);
        row(">=", "0.16.4", true);
    }
    void fabricRanges()
    {
        QFETCH(QString, range);
        QFETCH(QString, version);
        QFETCH(bool, allowed);
        QCOMPARE(fabricRangeAllows(range, version), allowed);
    }

    void mavenRanges_data()
    {
        QTest::addColumn<QString>("range");
        QTest::addColumn<QString>("version");
        QTest::addColumn<bool>("allowed");
        const auto row = [](const char* range, const char* version, bool allowed) {
            QTest::addRow("%s on %s", range, version) << QString::fromLatin1(range) << QString::fromLatin1(version) << allowed;
        };
        // the case that stopped NeoForge 21.1.172
        row("[21.1.218,)", "21.1.172", false);
        row("[21.1.218,)", "21.1.218", true);
        row("[21.1.218,)", "21.1.262", true);
        row("[21.0.111-beta,)", "21.0.111", true);
        row("[21.0.111-beta,)", "21.0.110", false);
        row("(21.1,)", "21.1", false);
        row("[1.21,1.21.1]", "1.21.1", true);
        row("[1.21, 1.21.1]", "1.21.2", false);
        row("[1.20.1,1.21)", "1.21", false);
        row("(,1.21)", "1.20.1", true);
        row("(,1.21)", "1.21", false);
        row("[1.21.1]", "1.21.1", true);
        row("[1.21.1]", "1.21", false);
        row("[1.0,1.5),[2.0,)", "1.7", false);
        row("[1.0,1.5),[2.0,)", "2.1", true);
        row("(,)", "5", true);
        // without brackets it is only a recommendation
        row("1.20.1", "1.20.4", true);
        row("*", "47.3.0", true);
        row("[${version},)", "47.3.0", true);
        row("", "47.3.0", true);
    }
    void mavenRanges()
    {
        QFETCH(QString, range);
        QFETCH(QString, version);
        QFETCH(bool, allowed);
        QCOMPARE(mavenRangeAllows(range, version), allowed);
    }

    void aFabricJarThatNeedsANewerLoaderIsRefused()
    {
        const LoaderNeeds needs = needsFrom("fabric.mod.json",
                                            R"({"depends":{"fabricloader":">=0.16.10","java":">=17","minecraft":">=1.20 <1.20.2-"}})");
        QVERIFY(!unmetNeed(needs, facts(Loader::Fabric, "0.16.14", "1.20.1")));
        const auto old = unmetNeed(needs, facts(Loader::Fabric, "0.16.4", "1.20.1"));
        QVERIFY(old.has_value());
        QCOMPARE(old->what, QStringLiteral("Fabric Loader"));
        QCOMPARE(old->wanted, QStringLiteral("0.16.10 or newer"));
        QCOMPARE(old->have, QStringLiteral("0.16.4"));
        const auto game = unmetNeed(needs, facts(Loader::Fabric, "0.16.14", "1.20.4"));
        QVERIFY(game.has_value());
        QCOMPARE(game->what, QStringLiteral("Minecraft"));
        // a snapshot has another name inside the loader, so it is not judged
        QVERIFY(!unmetNeed(needs, facts(Loader::Fabric, "0.16.14", "24w14a")));
    }

    void onQuiltTheVersionItStandsInForCounts()
    {
        const LoaderNeeds needs = needsFrom("fabric.mod.json", R"({"depends":{"fabricloader":">=0.16.10"}})");
        // 0.26.4 is Quilt's own number and says nothing about Fabric's
        QVERIFY(unmetNeed(needs, facts(Loader::Quilt, "0.26.4", "1.20.1", "0.16.4")));
        QVERIFY(!unmetNeed(needs, facts(Loader::Quilt, "0.29.1", "1.20.1", "0.16.14")));
        QVERIFY(!unmetNeed(needs, facts(Loader::Quilt, "0.26.4", "1.20.1")));
    }

    void quiltsOwnFileComesFirst()
    {
        LoaderNeeds needs = needsFrom("fabric.mod.json", R"({"depends":{"fabricloader":">=0.16.10"}})");
        needs.add(QStringLiteral("quilt.mod.json"),
                  R"({"quilt_loader":{"depends":["quilt_base",{"id":"quilt_loader","versions":">=0.27"},)"
                  R"({"id":"minecraft","versions":{"any":["1.20.1"]}}]}})");
        const auto unmet = unmetNeed(needs, facts(Loader::Quilt, "0.26.4", "1.20.1", "0.16.4"));
        QVERIFY(unmet.has_value());
        QCOMPARE(unmet->what, QStringLiteral("Quilt Loader"));
        QVERIFY(!unmetNeed(needs, facts(Loader::Quilt, "0.27.0", "1.20.1", "0.16.4")));
    }

    void forgeAndNeoForgeReadTheirOwnFiles()
    {
        // ordinary strings: Qt's moc does not know raw ones, and a range like [1,) unbalances its brackets
        const QByteArray neo = 
            "loaderVersion = \"[1,)\"\n"
            "[[mods]]\n"
            "modId = \"ferritecore\"\n"
            "[[dependencies.ferritecore]]\n"
            "modId = \"neoforge\"\n"
            "type = \"required\"\n"
            "versionRange = \"[21.1.218,)\"\n"
            "[[dependencies.ferritecore]]\n"
            "modId = \"minecraft\"\n"
            "type = \"incompatible\"\n"
            "versionRange = \"[1.21.1]\"\n";
        LoaderNeeds needs = needsFrom("META-INF/neoforge.mods.toml", neo);
        const auto unmet = unmetNeed(needs, facts(Loader::NeoForge, "21.1.172", "1.21.1"));
        QVERIFY(unmet.has_value());
        QCOMPARE(unmet->what, QStringLiteral("NeoForge"));
        QCOMPARE(unmet->wanted, QStringLiteral("21.1.218 or newer"));
        QVERIFY(!unmetNeed(needs, facts(Loader::NeoForge, "21.1.218", "1.21.1")));

        needs.add(QStringLiteral("META-INF/mods.toml"), 
            "[[dependencies.ferritecore]]\n"
            "modId = \"forge\"\n"
            "mandatory = true\n"
            "versionRange = \"[47.4,)\"\n"
            "[[dependencies.ferritecore]]\n"
            "modId = \"minecraft\"\n"
            "mandatory = false\n"
            "versionRange = \"[1.16,1.17)\"\n");
        const auto forge = unmetNeed(needs, facts(Loader::Forge, "47.3.0", "1.20.1"));
        QVERIFY(forge.has_value());
        QCOMPARE(forge->what, QStringLiteral("Forge"));
        QVERIFY(!unmetNeed(needs, facts(Loader::Forge, "47.4.1", "1.20.1")));
    }

    // Both loaders start mods for 1.21 on 1.21.1, whatever range is written in them.
    void aModForTheVersionBeforeStillLoads()
    {
        const LoaderNeeds arise = needsFrom("META-INF/neoforge.mods.toml",
            "[[dependencies.dungeons_arise]]\n"
            "modId = \"neoforge\"\n"
            "type = \"required\"\n"
            "versionRange = \"[21.0.0-beta,21.1)\"\n"
            "[[dependencies.dungeons_arise]]\n"
            "modId = \"minecraft\"\n"
            "type = \"required\"\n"
            "versionRange = \"[1.21,1.21.1)\"\n");
        QVERIFY(!unmetNeed(arise, facts(Loader::NeoForge, "21.1.269", "1.21.1")));
        QVERIFY(unmetNeed(arise, facts(Loader::NeoForge, "21.4.156", "1.21.4")));
        const LoaderNeeds older = needsFrom("META-INF/neoforge.mods.toml",
            "[[dependencies.a]]\n"
            "modId = \"minecraft\"\n"
            "type = \"required\"\n"
            "versionRange = \"[1.20.6]\"\n");
        QVERIFY(unmetNeed(older, facts(Loader::NeoForge, "21.1.269", "1.21.1")));
        const LoaderNeeds forge = needsFrom("META-INF/mods.toml",
            "[[dependencies.a]]\n"
            "modId = \"minecraft\"\n"
            "mandatory = true\n"
            "versionRange = \"[1.20]\"\n");
        QVERIFY(unmetNeed(forge, facts(Loader::Forge, "47.4.1", "1.20.1")));
        // Fabric has no such exception.
        const LoaderNeeds fabric = needsFrom("fabric.mod.json", R"({"depends":{"minecraft":"1.21"}})");
        QVERIFY(unmetNeed(fabric, facts(Loader::Fabric, "0.16.14", "1.21.1")));
    }

    void whatCannotBeReadAsksForNothing()
    {
        QVERIFY(!unmetNeed(needsFrom("fabric.mod.json", "not json"), facts(Loader::Fabric, "0.1", "1.20.1")));
        QVERIFY(!unmetNeed(needsFrom("META-INF/mods.toml", "= = ="), facts(Loader::Forge, "1", "1.20.1")));
        QVERIFY(!unmetNeed(LoaderNeeds(), facts(Loader::NeoForge, "1", "1.21.1")));
        // some real files have line breaks inside text, which strict JSON does not allow
        const LoaderNeeds loose = needsFrom("fabric.mod.json",
                                            "{\"description\":\"two\nlines\",\"depends\":{\"fabricloader\":\">=0.16\"}}");
        QVERIFY(unmetNeed(loose, facts(Loader::Fabric, "0.15.11", "1.20.1")));
    }

    void theSavedFormComesBackTheSame()
    {
        LoaderNeeds needs = needsFrom("fabric.mod.json", R"({"depends":{"fabricloader":">=0.16.10","minecraft":["1.21","1.21.1"]}})");
        needs.add(QStringLiteral("quilt.mod.json"), "{}");
        const auto back = LoaderNeeds::fromJson(needs.toJson());
        QVERIFY(back.has_value());
        QCOMPARE(back->byFile, needs.byFile);
        QVERIFY(back->byFile.contains(QStringLiteral("quilt.mod.json")));
        QVERIFY(!LoaderNeeds::fromJson("").has_value());
        QVERIFY(!LoaderNeeds::fromJson("[]").has_value());
    }

    void oneFileIsReadOutOfAJarWithoutTheRest()
    {
        const QByteArray wanted = R"({"depends":{"fabricloader":">=0.16.10"}})";
        QByteArray noise(600 * 1024, Qt::Uninitialized);
        quint32 seed = 1;
        for (char& c : noise)
            c = static_cast<char>((seed = seed * 1103515245 + 12345) >> 16);
        for (const bool deflate : { false, true }) {
            CountingReader source;
            source.bytes =
                zipOf({ { "a/Big.class", noise }, { "fabric.mod.json", wanted }, { "b/Big.class", noise } }, deflate, 40, "a comment");
            const auto files = readFromZip(source.reader(), source.bytes.size(), LoaderNeeds::fileNames());
            QVERIFY(files.has_value());
            QCOMPARE(files->size(), qsizetype(1));
            QCOMPARE(files->value(QStringLiteral("fabric.mod.json")), wanted);
            QCOMPARE(source.reads, 2);
            QVERIFY(source.total < 80 * 1024);
        }
    }

    void aLongExtraFieldAndAnIndexBeforeTheTailAreFollowed()
    {
        QList<std::pair<QByteArray, QByteArray>> files = { { "META-INF/mods.toml", "loaderVersion = \"[47,)\"" } };
        for (int i = 0; i < 1500; ++i)
            files.append({ "some/long/package/name/inside/the/jar/Class" + QByteArray::number(i) + ".class", "x" });
        CountingReader source;
        source.bytes = zipOf(files, true, 3000);
        const auto found = readFromZip(source.reader(), source.bytes.size(), LoaderNeeds::fileNames());
        QVERIFY(found.has_value());
        QCOMPARE(found->value(QStringLiteral("META-INF/mods.toml")), files.first().second);
    }

    void aBrokenJarIsEmptyAndABrokenLineIsAnError()
    {
        const QByteArray jar = zipOf({ { "fabric.mod.json", "{}" } }, true);
        const QByteArray noIndex = QByteArray(jar).replace("PK\x01\x02", "PK\x09\x09");
        for (const QByteArray& bytes : { QByteArray(), QByteArray("PK"), QByteArray(5000, 'x'), jar.first(jar.size() - 10), noIndex }) {
            CountingReader source{ bytes };
            const auto files = readFromZip(source.reader(), bytes.size(), LoaderNeeds::fileNames());
            QVERIFY(files.has_value());
            QVERIFY(files->isEmpty());
        }
        for (const int failAt : { 0, 1 }) {
            CountingReader source{ jar };
            source.failAt = failAt;
            QVERIFY(!readFromZip(source.reader(), jar.size(), LoaderNeeds::fileNames()).has_value());
        }
    }
};

PORTAL_TEST_MAIN(LoaderNeedsTest)
#include "RuntimeLoaderNeeds_test.moc"
