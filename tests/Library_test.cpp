// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include "Json.h"

#include <FileSystem.h>
#include <RuntimeContext.h>
#include <minecraft/Library.h>
#include <minecraft/MojangVersionFormat.h>
#include <minecraft/OneSixVersionFormat.h>
#include <net/HttpMetaCache.h>
#include <settings/INISettingsObject.h>

class LibraryTest : public QObject {
    Q_OBJECT
   private:
    auto readMojangJson(const QString path)
    {
        return Json::requireDocument(path).and_then([&path](const auto& v) {
            ProblemContainer problems;
            return MojangVersionFormat::libraryFromJson(problems, v.object(), path);
        });
    }
    // get absolute path to expected storage, assuming default cache prefix
    QStringList getStorage(QString relative) { return { FS::PathCombine(cache->getBasePath("libraries"), relative) }; }

    RuntimeContext dummyContext(QString system = "linux", QString arch = "64", QString realArch = "amd64")
    {
        RuntimeContext r;
        r.javaArchitecture = arch;
        r.javaRealArchitecture = realArch;
        r.system = system;
        return r;
    }
   private slots:
    void initTestCase()
    {
        cache.reset(new HttpMetaCache());
        cache->addBase("libraries", QDir("libraries").absolutePath());
        dataDir = QDir(QFINDTESTDATA("testdata/Libraries")).absolutePath();
    }
    // Before any Java was looked at, the files made for this system count as wanted: they are fetched with a new instance.
    void systemFilesAreWantedBeforeAnyJavaIsKnown()
    {
        QTemporaryDir dir;
        INISettingsObject settings(dir.filePath("settings.cfg"));
        settings.registerSetting("JavaArchitecture", "");
        settings.registerSetting("JavaRealArchitecture", "");
        RuntimeContext fresh;
        fresh.updateFromInstanceSettings(&settings);
        QVERIFY(!fresh.mappedJavaRealArchitecture().isEmpty());
        QVERIFY(fresh.classifierMatches(fresh.system + "-" + fresh.mappedJavaRealArchitecture()));
        if (SysInfo::useQTForArch() == "x86_64")
            QVERIFY(fresh.classifierMatches(fresh.system));

        // One that was looked at is believed
        settings.set("JavaArchitecture", "32");
        settings.set("JavaRealArchitecture", "i386");
        fresh.updateFromInstanceSettings(&settings);
        QCOMPARE(fresh.mappedJavaRealArchitecture(), QString("x86"));
        QCOMPARE(fresh.javaArchitecture, QString("32"));
    }
    void test_legacy()
    {
        RuntimeContext r = dummyContext();
        Library test("test.package:testname:testversion");
        QCOMPARE(test.artifactPrefix(), QString("test.package:testname"));
        QCOMPARE(test.isNative(), false);

        QStringList jar, native, native32, native64;
        test.getApplicableFiles(r, jar, native, native32, native64, QString());
        QCOMPARE(jar, getStorage("test/package/testname/testversion/testname-testversion.jar"));
        QCOMPARE(native, {});
        QCOMPARE(native32, {});
        QCOMPARE(native64, {});
    }
    void test_legacy_url()
    {
        RuntimeContext r = dummyContext();
        QStringList failedFiles;
        Library test("test.package:testname:testversion");
        test.setRepositoryURL("file://foo/bar");
        auto downloads = test.getDownloads(r, cache.get(), failedFiles, QString());
        QCOMPARE(downloads.size(), 1);
        QCOMPARE(failedFiles, {});
        Net::Request::Ptr dl = downloads[0];
        QCOMPARE(dl->url(), QUrl("file://foo/bar/test/package/testname/testversion/testname-testversion.jar"));
    }
    void test_legacy_url_local_broken()
    {
        RuntimeContext r = dummyContext();
        Library test("test.package:testname:testversion");
        QCOMPARE(test.isNative(), false);
        QStringList failedFiles;
        test.setHint("local");
        auto downloads = test.getDownloads(r, cache.get(), failedFiles, QString());
        QCOMPARE(downloads.size(), 0);
        QCOMPARE(failedFiles, { "testname-testversion.jar" });
    }
    void test_legacy_url_local_override()
    {
        RuntimeContext r = dummyContext();
        Library test("com.paulscode:codecwav:20101023");
        QCOMPARE(test.isNative(), false);
        QStringList failedFiles;
        test.setHint("local");
        auto downloads = test.getDownloads(r, cache.get(), failedFiles, QFINDTESTDATA("testdata/Libraries"));
        QCOMPARE(downloads.size(), 0);
        qDebug() << failedFiles;
        QCOMPARE(failedFiles.size(), 0);

        QStringList jar, native, native32, native64;
        test.getApplicableFiles(r, jar, native, native32, native64, QFINDTESTDATA("testdata/Libraries"));
        QCOMPARE(jar, { QFileInfo(QFINDTESTDATA("testdata/Libraries/codecwav-20101023.jar")).absoluteFilePath() });
        QCOMPARE(native, {});
        QCOMPARE(native32, {});
        QCOMPARE(native64, {});
    }
    void test_legacy_native()
    {
        RuntimeContext r = dummyContext();
        Library test("test.package:testname:testversion");
        test.m_nativeClassifiers["linux"] = "linux";
        QCOMPARE(test.isNative(), true);
        test.setRepositoryURL("file://foo/bar");
        {
            QStringList jar, native, native32, native64;
            test.getApplicableFiles(r, jar, native, native32, native64, QString());
            QCOMPARE(jar, {});
            QCOMPARE(native, getStorage("test/package/testname/testversion/testname-testversion-linux.jar"));
            QCOMPARE(native32, {});
            QCOMPARE(native64, {});
            QStringList failedFiles;
            auto dls = test.getDownloads(r, cache.get(), failedFiles, QString());
            QCOMPARE(dls.size(), 1);
            QCOMPARE(failedFiles, {});
            auto dl = dls[0];
            QCOMPARE(dl->url(), QUrl("file://foo/bar/test/package/testname/testversion/testname-testversion-linux.jar"));
        }
    }
    void test_legacy_native_arch()
    {
        RuntimeContext r = dummyContext();
        Library test("test.package:testname:testversion");
        test.m_nativeClassifiers["linux"] = "linux-${arch}";
        test.m_nativeClassifiers["osx"] = "osx-${arch}";
        test.m_nativeClassifiers["windows"] = "windows-${arch}";
        QCOMPARE(test.isNative(), true);
        test.setRepositoryURL("file://foo/bar");
        {
            QStringList jar, native, native32, native64;
            test.getApplicableFiles(r, jar, native, native32, native64, QString());
            QCOMPARE(jar, {});
            QCOMPARE(native, {});
            QCOMPARE(native32, getStorage("test/package/testname/testversion/testname-testversion-linux-32.jar"));
            QCOMPARE(native64, getStorage("test/package/testname/testversion/testname-testversion-linux-64.jar"));
            QStringList failedFiles;
            auto dls = test.getDownloads(r, cache.get(), failedFiles, QString());
            QCOMPARE(dls.size(), 2);
            QCOMPARE(failedFiles, {});
            QCOMPARE(dls[0]->url(), QUrl("file://foo/bar/test/package/testname/testversion/testname-testversion-linux-32.jar"));
            QCOMPARE(dls[1]->url(), QUrl("file://foo/bar/test/package/testname/testversion/testname-testversion-linux-64.jar"));
        }
        r.system = "windows";
        {
            QStringList jar, native, native32, native64;
            test.getApplicableFiles(r, jar, native, native32, native64, QString());
            QCOMPARE(jar, {});
            QCOMPARE(native, {});
            QCOMPARE(native32, getStorage("test/package/testname/testversion/testname-testversion-windows-32.jar"));
            QCOMPARE(native64, getStorage("test/package/testname/testversion/testname-testversion-windows-64.jar"));
            QStringList failedFiles;
            auto dls = test.getDownloads(r, cache.get(), failedFiles, QString());
            QCOMPARE(dls.size(), 2);
            QCOMPARE(failedFiles, {});
            QCOMPARE(dls[0]->url(), QUrl("file://foo/bar/test/package/testname/testversion/testname-testversion-windows-32.jar"));
            QCOMPARE(dls[1]->url(), QUrl("file://foo/bar/test/package/testname/testversion/testname-testversion-windows-64.jar"));
        }
        r.system = "osx";
        {
            QStringList jar, native, native32, native64;
            test.getApplicableFiles(r, jar, native, native32, native64, QString());
            QCOMPARE(jar, {});
            QCOMPARE(native, {});
            QCOMPARE(native32, getStorage("test/package/testname/testversion/testname-testversion-osx-32.jar"));
            QCOMPARE(native64, getStorage("test/package/testname/testversion/testname-testversion-osx-64.jar"));
            QStringList failedFiles;
            auto dls = test.getDownloads(r, cache.get(), failedFiles, QString());
            QCOMPARE(dls.size(), 2);
            QCOMPARE(failedFiles, {});
            QCOMPARE(dls[0]->url(), QUrl("file://foo/bar/test/package/testname/testversion/testname-testversion-osx-32.jar"));
            QCOMPARE(dls[1]->url(), QUrl("file://foo/bar/test/package/testname/testversion/testname-testversion-osx-64.jar"));
        }
    }
    void test_legacy_native_arch_local_override()
    {
        RuntimeContext r = dummyContext();
        Library test("test.package:testname:testversion");
        test.m_nativeClassifiers["linux"] = "linux-${arch}";
        test.setHint("local");
        QCOMPARE(test.isNative(), true);
        test.setRepositoryURL("file://foo/bar");
        {
            QStringList jar, native, native32, native64;
            test.getApplicableFiles(r, jar, native, native32, native64, QFINDTESTDATA("testdata/Libraries"));
            QCOMPARE(jar, {});
            QCOMPARE(native, {});
            QCOMPARE(native32, { QFileInfo(QFINDTESTDATA("testdata/Libraries/testname-testversion-linux-32.jar")).absoluteFilePath() });
            QCOMPARE(native64,
                     { QFileInfo(QFINDTESTDATA("testdata/Libraries") + "/testname-testversion-linux-64.jar").absoluteFilePath() });
            QStringList failedFiles;
            auto dls = test.getDownloads(r, cache.get(), failedFiles, QFINDTESTDATA("testdata/Libraries"));
            QCOMPARE(dls.size(), 0);
            QCOMPARE(failedFiles,
                     { QFileInfo(QFINDTESTDATA("testdata/Libraries") + "/testname-testversion-linux-64.jar").absoluteFilePath() });
        }
    }
    void test_onenine()
    {
        RuntimeContext r = dummyContext("osx");
        auto test = readMojangJson(QFINDTESTDATA("testdata/Libraries/lib-simple.json"));
        QVERIFY2(test, test.has_value() ? "" : qPrintable(test.error()));
        {
            QStringList jar, native, native32, native64;
            test.value()->getApplicableFiles(r, jar, native, native32, native64, QString());
            QCOMPARE(jar, getStorage("com/paulscode/codecwav/20101023/codecwav-20101023.jar"));
            QCOMPARE(native, {});
            QCOMPARE(native32, {});
            QCOMPARE(native64, {});
        }
        r.system = "linux";
        {
            QStringList failedFiles;
            auto dls = test.value()->getDownloads(r, cache.get(), failedFiles, QString());
            QCOMPARE(dls.size(), 1);
            QCOMPARE(failedFiles, {});
            QCOMPARE(dls[0]->url(), QUrl("https://libraries.minecraft.net/com/paulscode/codecwav/20101023/codecwav-20101023.jar"));
        }
        r.system = "osx";
        test.value()->setHint("local");
        {
            QStringList jar, native, native32, native64;
            test.value()->getApplicableFiles(r, jar, native, native32, native64, QFINDTESTDATA("testdata/Libraries"));
            QCOMPARE(jar, { QFileInfo(QFINDTESTDATA("testdata/Libraries/codecwav-20101023.jar")).absoluteFilePath() });
            QCOMPARE(native, {});
            QCOMPARE(native32, {});
            QCOMPARE(native64, {});
        }
        r.system = "linux";
        {
            QStringList failedFiles;
            auto dls = test.value()->getDownloads(r, cache.get(), failedFiles, QFINDTESTDATA("testdata/Libraries"));
            QCOMPARE(dls.size(), 0);
            QCOMPARE(failedFiles, {});
        }
    }
    void test_onenine_local_override()
    {
        RuntimeContext r = dummyContext("osx");
        auto test = readMojangJson(QFINDTESTDATA("testdata/Libraries/lib-simple.json"));
        QVERIFY2(test, test.has_value() ? "" : qPrintable(test.error()));
        test.value()->setHint("local");
        {
            QStringList jar, native, native32, native64;
            test.value()->getApplicableFiles(r, jar, native, native32, native64, QFINDTESTDATA("testdata/Libraries"));
            QCOMPARE(jar, { QFileInfo(QFINDTESTDATA("testdata/Libraries/codecwav-20101023.jar")).absoluteFilePath() });
            QCOMPARE(native, {});
            QCOMPARE(native32, {});
            QCOMPARE(native64, {});
        }
        r.system = "linux";
        {
            QStringList failedFiles;
            auto dls = test.value()->getDownloads(r, cache.get(), failedFiles, QFINDTESTDATA("testdata/Libraries"));
            QCOMPARE(dls.size(), 0);
            QCOMPARE(failedFiles, {});
        }
    }
    void test_onenine_native()
    {
        RuntimeContext r = dummyContext("osx");
        auto test = readMojangJson(QFINDTESTDATA("testdata/Libraries/lib-native.json"));
        QVERIFY2(test, test.has_value() ? "" : qPrintable(test.error()));
        QStringList jar, native, native32, native64;
        test.value()->getApplicableFiles(r, jar, native, native32, native64, QString());
        QCOMPARE(jar, QStringList());
        QCOMPARE(native,
                 getStorage("org/lwjgl/lwjgl/lwjgl-platform/2.9.4-nightly-20150209/lwjgl-platform-2.9.4-nightly-20150209-natives-osx.jar"));
        QCOMPARE(native32, {});
        QCOMPARE(native64, {});
        QStringList failedFiles;
        auto dls = test.value()->getDownloads(r, cache.get(), failedFiles, QString());
        QCOMPARE(dls.size(), 1);
        QCOMPARE(failedFiles, {});
        QCOMPARE(dls[0]->url(), QUrl("https://libraries.minecraft.net/org/lwjgl/lwjgl/lwjgl-platform/2.9.4-nightly-20150209/"
                                     "lwjgl-platform-2.9.4-nightly-20150209-natives-osx.jar"));
    }
    void test_onenine_native_arch()
    {
        RuntimeContext r = dummyContext("windows");
        auto test = readMojangJson(QFINDTESTDATA("testdata/Libraries/lib-native-arch.json"));
        QVERIFY2(test, test.has_value() ? "" : qPrintable(test.error()));
        QStringList jar, native, native32, native64;
        test.value()->getApplicableFiles(r, jar, native, native32, native64, QString());
        QCOMPARE(jar, {});
        QCOMPARE(native, {});
        QCOMPARE(native32, getStorage("tv/twitch/twitch-platform/5.16/twitch-platform-5.16-natives-windows-32.jar"));
        QCOMPARE(native64, getStorage("tv/twitch/twitch-platform/5.16/twitch-platform-5.16-natives-windows-64.jar"));
        QStringList failedFiles;
        auto dls = test.value()->getDownloads(r, cache.get(), failedFiles, QString());
        QCOMPARE(dls.size(), 2);
        QCOMPARE(failedFiles, {});
        QCOMPARE(dls[0]->url(),
                 QUrl("https://libraries.minecraft.net/tv/twitch/twitch-platform/5.16/twitch-platform-5.16-natives-windows-32.jar"));
        QCOMPARE(dls[1]->url(),
                 QUrl("https://libraries.minecraft.net/tv/twitch/twitch-platform/5.16/twitch-platform-5.16-natives-windows-64.jar"));
    }

    void aLibraryStaysInItsFolder_data()
    {
        QTest::addColumn<QJsonObject>("library");
        QTest::addColumn<bool>("taken");

        auto native = [](const QString& classifier) {
            return QJsonObject{ { "name", "a.b:c:1" }, { "natives", QJsonObject{ { "beos", classifier } } } };
        };
        QTest::newRow("a plus in the version") << QJsonObject{ { "name", "net.fabricmc:sponge-mixin:0.15.4+mixin.0.8.7" } } << true;
        QTest::newRow("spaces in the version") << QJsonObject{ { "name", "com.mojang:minecraft:1.14 Pre-Release 1:client" } } << true;
        QTest::newRow("another ending") << QJsonObject{ { "name", "de.oceanlabs.mcp:mcp_config:1.20.1@zip" } } << true;
        QTest::newRow("a file name of its own") << QJsonObject{ { "name", "a.b:c:1" }, { "MMC-filename", "c 1..2.jar" }, { "MMC-hint", "local" } } << true;
        QTest::newRow("a native for each width") << native("natives-windows-${arch}") << true;

        QTest::newRow("artifact") << QJsonObject{ { "name", "a.b:../../../../c:1" } } << false;
        QTest::newRow("version") << QJsonObject{ { "name", "a.b:c:..\\..\\..\\..\\1" } } << false;
        QTest::newRow("classifier") << QJsonObject{ { "name", "a.b:c:1:/../../../../../d" } } << false;
        QTest::newRow("ending") << QJsonObject{ { "name", "a.b:c:1@/../../../../../d" } } << false;
        QTest::newRow("file name") << QJsonObject{ { "name", "a.b:c:1" }, { "MMC-filename", "../../../../../d.exe" } } << false;
        QTest::newRow("a native for another system") << native("/../../../../../d") << false;
        QTest::newRow("a native for each width, elsewhere") << native("${arch}/../../../../../d") << false;
    }
    void aLibraryStaysInItsFolder()
    {
        QFETCH(QJsonObject, library);
        QFETCH(bool, taken);
        ProblemContainer problems;
        QCOMPARE(OneSixVersionFormat::libraryFromJson(problems, library, "test.json").has_value(), taken);

        // And in every list of a component
        for (const char* list : { "libraries", "+libraries", "mavenFiles", "+agents", "jarMods", "mods" }) {
            const QJsonObject component{ { "formatVersion", 1 }, { "uid", "test" }, { list, QJsonArray{ library } } };
            const auto read = OneSixVersionFormat::versionFileFromJson(QJsonDocument(component), "test.json", false);
            QVERIFY2(read.has_value() == taken, list);
        }
    }

    void aComponentNamesPlacesOfItsOwn_data()
    {
        QTest::addColumn<QJsonObject>("part");
        QTest::addColumn<bool>("taken");
        auto index = [](const QString& id) {
            return QJsonObject{ { "assetIndex", QJsonObject{ { "id", id }, { "sha1", "" }, { "size", 1 }, { "totalSize", 1 }, { "url", "" } } } };
        };
        QTest::newRow("an old version") << QJsonObject{ { "id", "1.14 Pre-Release 1" }, { "assets", "1.14" } } << true;
        QTest::newRow("the oldest sounds") << index("pre-1.6") << true;
        QTest::newRow("the main jar") << QJsonObject{ { "id", "../../../../../a" } } << false;
        QTest::newRow("the list of sounds") << index("../../a") << false;
        QTest::newRow("the list of sounds, short") << QJsonObject{ { "assets", "..\\..\\a/b" } } << false;
    }
    void aComponentNamesPlacesOfItsOwn()
    {
        QFETCH(QJsonObject, part);
        QFETCH(bool, taken);
        part.insert("formatVersion", 1);
        part.insert("uid", "net.minecraft");
        QCOMPARE(OneSixVersionFormat::versionFileFromJson(QJsonDocument(part), "test.json", false).has_value(), taken);
    }

    void theCacheKeepsToItsFolder()
    {
        const QString base = cache->getBasePath("libraries");
        // A host and the path of an address, the way downloads are named
        for (const char* path : { "example.com//packs/a.zip", "a/b/1.0+build 2/c.jar", "a/b..c/d.jar" })
            QCOMPARE(cache->resolveEntry("libraries", path)->getFullPath(), FS::PathCombine(base, path));
        for (const char* path : { "../a.jar", "a/../../../b.jar", "a\\..\\..\\..\\b.jar", "a/../b/../../../c.jar" }) {
            const QString full = cache->resolveEntry("libraries", path)->getFullPath();
            QVERIFY2(QDir::cleanPath(full).startsWith(base + "/"), qPrintable(full));
        }
    }

   private:
    std::unique_ptr<HttpMetaCache> cache;
    QString dataDir;
};

QTEST_GUILESS_MAIN(LibraryTest)

#include "Library_test.moc"
