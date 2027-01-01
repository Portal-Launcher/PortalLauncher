// SPDX-License-Identifier: GPL-3.0-only
// What a pasted GitHub link names, which files of a release are packs, which of them is an update, and what has to be
// agreed to before one of them downloads anything.

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include "modplatform/PackUpdateChecker.h"
#include "packsource/GitHubPacks.h"
#include "playflow/PastedThing.h"

using namespace GitHubPacks;

namespace {

QJsonObject asset(double id, const QString& name, const QString& digest = {})
{
    QJsonObject out{ { "id", id },
                     { "name", name },
                     { "state", "uploaded" },
                     { "size", 4096 },
                     { "download_count", 12 },
                     { "browser_download_url", "https://github.com/Wren/quiet-hollow/releases/download/x/" + name } };
    if (!digest.isEmpty())
        out["digest"] = digest;
    return out;
}

QJsonObject release(const QString& tag, const QString& day, const QJsonArray& assets, bool test = false)
{
    return { { "tag_name", tag }, { "name", "Quiet Hollow " + tag }, { "published_at", day + "T12:00:00Z" }, { "prerelease", test }, { "body", "- new **ponds**" }, { "assets", assets } };
}

QByteArray bytes(const QJsonArray& releases)
{
    return QJsonDocument(releases).toJson();
}

int newer(const Releases& all, const QString& id, const QString& name = {})
{
    QVector<ModPlatform::IndexedVersion> versions;
    for (const auto& pack : all.packs)
        versions.append(pack.indexed);
    return PackUpdateChecker::newerVersion(versions, kType, id, name, {});
}

QByteArray index(const QJsonArray& files)
{
    return QJsonDocument(QJsonObject{ { "files", files } }).toJson();
}

QJsonObject file(const QString& path, const QString& url, const QString& client = {})
{
    QJsonObject out{ { "path", path }, { "downloads", QJsonArray{ url } } };
    if (!client.isEmpty())
        out["env"] = QJsonObject{ { "client", client }, { "server", "required" } };
    return out;
}

}  // namespace

class GitHubPacksTest : public QObject {
    Q_OBJECT

   private slots:
    void links_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("repo");
        QTest::addColumn<QString>("tag");
        QTest::addColumn<QString>("file");
        QTest::newRow("repository") << "https://github.com/Wren/Quiet-Hollow" << "wren/quiet-hollow" << "" << "";
        QTest::newRow("clone address") << "https://github.com/Wren/Quiet-Hollow.git" << "wren/quiet-hollow" << "" << "";
        QTest::newRow("another page of it") << "https://www.github.com/wren/quiet.hollow/issues/4?q=a#b" << "wren/quiet.hollow" << "" << "";
        QTest::newRow("releases") << "https://github.com/wren/q/releases" << "wren/q" << "" << "";
        QTest::newRow("newest") << "https://github.com/wren/q/releases/latest" << "wren/q" << "" << "";
        QTest::newRow("one release") << "https://github.com/wren/q/releases/tag/v1.4.0" << "wren/q" << "v1.4.0" << "";
        QTest::newRow("tag with a slash") << "https://github.com/wren/q/releases/tag/fabric%2F1.4" << "wren/q" << "fabric/1.4" << "";
        QTest::newRow("file") << "https://github.com/wren/q/releases/download/v1.4.0/Quiet%20Hollow.mrpack" << "wren/q" << "v1.4.0" << "Quiet Hollow.mrpack";
        QTest::newRow("another file") << "https://github.com/wren/q/releases/download/v1/notes.txt" << "wren/q" << "v1" << "";
        QTest::newRow("GitHub's own page") << "https://github.com/settings/tokens" << "" << "" << "";
        QTest::newRow("owner only") << "https://github.com/wren" << "" << "" << "";
        QTest::newRow("out of the repository") << "https://github.com/wren/q/raw/main/pack.zip" << "" << "" << "";
        QTest::newRow("another host") << "https://github.com.example.net/wren/q" << "" << "" << "";
        QTest::newRow("no way up") << "https://github.com/wren/%2E%2E" << "" << "" << "";
    }

    void links()
    {
        QFETCH(QString, url);
        const Link link = readLink(QUrl(url));
        QTEST(link.repo, "repo");
        QTEST(link.tag, "tag");
        QTEST(link.file, "file");
    }

    void pasted()
    {
        using K = PlayFlow::Pasted::Kind;
        QCOMPARE(PlayFlow::readPasted("github.com/Wren/quiet-hollow").kind, K::GitHub);
        const auto pack = PlayFlow::readPasted("https://github.com/Wren/q/releases/download/v2/q-fabric.mrpack");
        QCOMPARE(pack.kindName(), QString("github"));
        QCOMPARE(pack.tag, QString("v2"));
        QCOMPARE(pack.file, QString("q-fabric.mrpack"));
        // Websites' "open in the launcher" buttons.
        QCOMPARE(PlayFlow::readPasted("prismlauncher://import?url=https%3A%2F%2Fgithub.com%2Fwren%2Fq%2Freleases%2Fdownload%2Fv2%2Fq.mrpack").kind, K::GitHub);
        // An exported instance is only a file to download, as before.
        QCOMPARE(PlayFlow::readPasted("https://github.com/wren/q/releases/download/v2/q-prism.zip").kind, K::PackUrl);
        QCOMPARE(PlayFlow::readPasted("https://github.com/wren/q/raw/main/q.zip").kind, K::PackUrl);
    }

    void titles()
    {
        QCOMPARE(titleFrom("fabulously-optimized"), QString("Fabulously Optimized"));
        QCOMPARE(titleFrom("SkyFactory_One"), QString("SkyFactory One"));
    }

    void packsOfReleases()
    {
        const Releases all = readReleases(
            bytes({ release("v1.0.0", "2026-01-01", { asset(1, "q-1.0.0.mrpack"), asset(2, "q-1.0.0.zip"), asset(3, "q-server-1.0.0.zip") }),
                    release("v1.2.0", "2026-03-01", { asset(5, "q-neoforge-1.2.0.mrpack"), asset(4, "q-fabric-1.2.0+mc1.21.1.mrpack", "sha256:abcd") }),
                    release("v1.3.0", "2026-04-01", { asset(6, "q-1.3.0-CurseForge.zip"), asset(7, "q-server-files.zip"), asset(8, "sources.zip") }, true),
                    release("v1.3.1", "2026-04-02", { asset(9, "changes.txt") }) }),
            "wren/q");
        QCOMPARE(all.count, 4);
        QStringList files;
        for (const auto& pack : all.packs)
            files.append(pack.indexed.fileName);
        QCOMPARE(files, (QStringList{ "q-1.3.0-CurseForge.zip", "q-fabric-1.2.0+mc1.21.1.mrpack", "q-neoforge-1.2.0.mrpack", "q-1.0.0.mrpack" }));
        QCOMPARE(all.packs.at(0).row.value("channel").toString(), QString("beta"));
        QCOMPARE(all.packs.at(0).row.value("name").toString(), QString("Quiet Hollow v1.3.0"));
        // Two in one release are told apart by their files.
        QCOMPARE(all.packs.at(1).row.value("name").toString(), QString("q-fabric-1.2.0+mc1.21.1.mrpack"));
        QCOMPARE(all.packs.at(1).row.value("loaders").toStringList(), QStringList{ "fabric" });
        QCOMPARE(all.packs.at(1).row.value("gameVersions").toStringList(), QStringList{ "1.21.1" });
        QCOMPARE(all.packs.at(1).indexed.hash, QString("abcd"));
        QCOMPARE(all.packs.at(1).indexed.hashType, QString("sha256"));
        QCOMPARE(readReleases("[]", "wren/q").count, 0);
        QCOMPARE(readReleases("{\"message\":\"Not Found\"}", "wren/q").count, 0);
    }

    void updates()
    {
        const Releases all = readReleases(bytes({ release("v1.0.0", "2026-01-01", { asset(1, "q-fabric-1.0.0.mrpack"), asset(2, "q-neoforge-1.0.0.mrpack") }),
                                                  release("v1.1.0", "2026-02-01", { asset(3, "q-fabric-v1.1.0.mrpack"), asset(4, "q-neoforge-v1.1.0.mrpack") }),
                                                  release("v1.2.0", "2026-03-01", { asset(5, "q-neoforge-1.2.0.mrpack"), asset(6, "q-lite-1.2.0.mrpack") }),
                                                  release("v1.3.0", "2026-04-01", { asset(7, "q-fabric-1.3.0-beta.2.mrpack"), asset(8, "q-neoforge-1.3.0-beta.2.mrpack") }, true) }),
                                          "wren/q");
        const auto id = [&all](int at) { return at < 0 ? QString() : all.packs.at(at).indexed.fileId.toString(); };
        // Fabric goes no further than the newest Fabric one, and a release is not followed by a test version.
        QCOMPARE(id(newer(all, "1")), QString("3"));
        QCOMPARE(id(newer(all, "3")), QString());
        QCOMPARE(id(newer(all, "2")), QString("5"));
        // Put up again under the same name, it has another number.
        QCOMPARE(id(newer(all, "999", "v1.0.0")), QString());
        QCOMPARE(id(newer(all, "999", "no such release")), QString());

        // The only pack of its release follows whatever it is called, but never in the other format.
        const Releases renamed = readReleases(bytes({ release("1", "2026-01-01", { asset(1, "Quiet Hollow.mrpack") }), release("2", "2026-02-01", { asset(2, "qh-final.mrpack") }),
                                                      release("3", "2026-03-01", { asset(3, "qh.zip") }) }),
                                              "wren/q");
        QCOMPARE(renamed.packs.at(newer(renamed, "1")).indexed.fileId.toString(), QString("2"));
        QCOMPARE(renamed.packs.at(newer(renamed, "999", "v1")).indexed.fileId.toString(), QString("2"));
    }

    void project()
    {
        const QByteArray body = QJsonDocument(QJsonObject{ { "repo", QJsonObject{ { "full_name", "Wren/quiet-hollow" },
                                                                                  { "name", "quiet-hollow" },
                                                                                  { "description", "Ponds." },
                                                                                  { "owner", QJsonObject{ { "login", "Wren" }, { "avatar_url", "https://avatars.githubusercontent.com/u/1" } } },
                                                                                  { "stargazers_count", 41 },
                                                                                  { "license", QJsonObject{ { "spdx_id", "MIT" } } },
                                                                                  { "has_issues", true } } },
                                                           { "readme", "![a pond](docs/pond.png)\n\n[how](HELP.md) and [there](https://example.com/x)\n\n[![b](./b.png)](https://example.com)" } })
                                    .toJson();
        const auto answer = readProject(body);
        QVERIFY(answer.ok);
        QCOMPARE(answer.addonId, QString("wren/quiet-hollow"));
        QCOMPARE(answer.hit.value("title").toString(), QString("Quiet Hollow"));
        QCOMPARE(answer.hit.value("author").toString(), QString("Wren"));
        QCOMPARE(answer.hit.value("license").toString(), QString("MIT"));
        const QString words = answer.detail.value("description").toString();
        QVERIFY2(words.contains("raw.githubusercontent.com/Wren/quiet-hollow/HEAD/docs/pond.png"), qPrintable(words));
        QVERIFY2(words.contains("raw.githubusercontent.com/Wren/quiet-hollow/HEAD/b.png"), qPrintable(words));
        QVERIFY2(words.contains("https://github.com/Wren/quiet-hollow/blob/HEAD/HELP.md"), qPrintable(words));
        QVERIFY(words.contains("https://example.com/x"));
        QVERIFY(!readProject("{}").ok);
    }

    void places()
    {
        const QByteArray now = index({ file("mods/a.jar", "https://cdn.modrinth.com/data/a/versions/b/a.jar"), file("mods/b.jar", "https://github.com/x/y/releases/download/1/b.jar"),
                                       file("mods/c.jar", "https://files.example.com/c.jar"), file("mods/d.jar", "https://files.example.com/d.jar"),
                                       file("mods/e.jar", "https://dl.example.net/e.jar"), file("mods/server.jar", "https://only.example.org/s.jar", "unsupported") });
        const Places here = placesOf(now);
        QCOMPARE(here.others.size(), 2);
        QCOMPARE(here.others.at(0).first, QString("files.example.com"));
        QCOMPARE(here.others.at(0).second, 2);
        QCOMPARE(here.unchecked, QStringList{ "mods/b.jar" });
        QVERIFY(here.unsafe.isEmpty());

        const Question first = questionFor(here, { "mods/own.jar" });
        QCOMPARE(first.places.size(), 2);
        QCOMPARE(first.files, (QStringList{ "mods/b.jar", "mods/own.jar" }));

        // An update asks only about a website that wasn't there before.
        const Places before = placesOf(index({ file("mods/c.jar", "https://files.example.com/c-old.jar"), file("mods/b.jar", "https://github.com/x/b-old.jar") }));
        const Question second = questionFor(here, { "mods/own.jar" }, before, true);
        QCOMPARE(second.places.size(), 1);
        QVERIFY(second.places.first().startsWith("dl.example.net"));
        QVERIFY(second.files.isEmpty());
        QVERIFY(questionFor(before, {}, here, true).nothing());

        QCOMPARE(placesOf(index({ file("mods/f.jar", "http://files.example.com/f.jar") })).unsafe, QStringList{ "mods/f.jar" });
        QCOMPARE(placesOf(index({ file("mods/f.jar", "file:///C:/Windows/f.jar") })).unsafe, QStringList{ "mods/f.jar" });
    }
};

QTEST_GUILESS_MAIN(GitHubPacksTest)

#include "GitHubPacks_test.moc"
