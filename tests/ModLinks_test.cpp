// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include "linkcheck/ModLinks.h"
#include "linkcheck/PlayedGaps.h"
#include "linkcheck/NewReach.h"
#include "linkcheck/UpdateFit.h"
#include "linkcheck/ZipWalk.h"

using namespace LinkCheck;

namespace {

// As small as a class can be: what it is made from, its methods (all "()V"), and the methods of others it calls.
struct Made {
    QByteArray name;
    QByteArray above = "java/lang/Object";
    QByteArrayList methods;
    QList<std::pair<QByteArray, QByteArray>> calls;

    QByteArray bytes() const
    {
        QByteArray pool;
        int next = 1;
        const auto two = [](int n) { return QByteArray(1, static_cast<char>(n >> 8)) + static_cast<char>(n); };
        const auto text = [&](const QByteArray& t) { pool += char(1) + two(static_cast<int>(t.size())) + t; return next++; };
        const auto type = [&](const QByteArray& t) { const int n = text(t); pool += char(7) + two(n); return next++; };
        const int own = type(name);
        const int up = type(above);
        const int nothing = text("()V");
        QByteArray list;
        for (const QByteArray& m : methods)
            list += two(1) + two(text(m)) + two(nothing) + two(0);
        for (const auto& [owner, method] : calls) {
            const int o = type(owner);
            const int m = text(method);
            pool += char(12) + two(m) + two(nothing);
            const int pair = next++;
            pool += char(10) + two(o) + two(pair);
            next++;
        }
        return QByteArray::fromHex("CAFEBABE00000034") + two(next) + pool + two(1) + two(own) + two(up) + two(0) + two(0) + two(static_cast<int>(methods.size())) + list + two(0);
    }
};

QByteArray zipped(const QList<std::pair<QByteArray, QByteArray>>& files)
{
    QByteArray out;
    QByteArray index;
    const auto n = [](QByteArray* to, quint32 v, int size) { for (int i = 0; i < size; i++) to->append(static_cast<char>(v >> (8 * i))); };
    for (const auto& [name, data] : files) {
        const auto at = static_cast<quint32>(out.size());
        const auto size = static_cast<quint32>(data.size());
        n(&out, 0x04034b50, 4), n(&out, 20, 2), n(&out, 0, 8), n(&out, 0, 4), n(&out, size, 4), n(&out, size, 4);
        n(&out, static_cast<quint32>(name.size()), 2), n(&out, 0, 2);
        out += name + data;
        n(&index, 0x02014b50, 4), n(&index, 20, 4), n(&index, 0, 8), n(&index, 0, 4), n(&index, size, 4), n(&index, size, 4);
        n(&index, static_cast<quint32>(name.size()), 2), n(&index, 0, 12), n(&index, at, 4);
        index += name;
    }
    const auto start = static_cast<quint32>(out.size());
    out += index;
    n(&out, 0x06054b50, 4), n(&out, 0, 4), n(&out, static_cast<quint32>(files.size()), 2), n(&out, static_cast<quint32>(files.size()), 2);
    n(&out, static_cast<quint32>(index.size()), 4), n(&out, start, 4), n(&out, 0, 2);
    return out;
}

QByteArray jar(const QList<Made>& classes)
{
    QList<std::pair<QByteArray, QByteArray>> files;
    for (const Made& one : classes)
        files.append({ one.name + ".class", one.bytes() });
    return zipped(files);
}

}  // namespace

class ModLinksTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    Jar put(const QString& name, const QByteArray& bytes)
    {
        QFile file(m_dir.filePath(name));
        if (file.open(QIODevice::WriteOnly))
            file.write(bytes);
        file.close();
        return readJar(file.fileName());
    }

   private slots:
    void finds()
    {
        const Jar lib = put("lib-2.jar", jar({ { "a/Base", "java/lang/Object", { "kept" }, {} }, { "a/Thing", "a/Base", { "now" }, {} }, { "a/Odd", "net/minecraft/Block", {}, {} } }));
        const Jar user = put("user.jar", jar({ { "b/User", "java/lang/Object", {}, { { "a/Thing", "now" }, { "a/Thing", "kept" }, { "a/Thing", "gone" }, { "a/Odd", "gone" }, { "c/NotHere", "x" }, { "net/minecraft/Block", "x" } } } }));
        QVERIFY(lib->whole && user->whole);
        const QList<Gap> gaps = gapsIn({ lib, user });
        QCOMPARE(gaps.size(), 1);
        QCOMPARE(gaps.first().from, QStringLiteral("user.jar"));
        QCOMPARE(gaps.first().to, QStringLiteral("lib-2.jar"));
        QCOMPARE(gaps.first().missing.size(), 1);
        QCOMPARE(gaps.first().missing.first().key(), QStringLiteral("a.Thing.gone"));
        QCOMPARE(gaps.first().missing.first().asker, QStringLiteral("b.User"));

        // The older one had it, so the update is what breaks it.
        const Jar before = put("lib-1.jar", jar({ { "a/Thing", "java/lang/Object", { "now", "kept", "gone" }, {} } }));
        QVERIFY(gapsIn({ before, user }).isEmpty());
        QCOMPARE(newGaps(gapsIn({ before, user }), gaps).size(), 1);
        QVERIFY(newGaps(gaps, gaps).isEmpty());

        QCOMPARE(seenIn(gaps, QStringLiteral("java.lang.NoSuchMethodError: 'void a.Thing.gone()'\n at b.User")).size(), 1);
        QVERIFY(seenIn(gaps, QStringLiteral("java.lang.NoSuchMethodError: 'void a.Thing.other()'")).isEmpty());
    }

    void holdsBackAnUpdate()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("mods");
        QDir(dir.path()).mkpath("new");
        const auto save = [&dir](const QString& name, const QByteArray& bytes) {
            QFile file(dir.filePath(name));
            return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
        };
        const auto thing = [](const QByteArrayList& methods) { return jar({ { "a/Thing", "java/lang/Object", methods, {} } }); };
        const auto user = [](const QByteArray& wants) { return jar({ { "b/User", "java/lang/Object", {}, { { "a/Thing", wants } } } }); };
        QVERIFY(save("mods/lib-1.jar", thing({ "old" })) && save("mods/user-1.jar", user("old")) && save("new/0-lib-2.jar", thing({ "fresh" })) && save("new/1-user-2.jar", user("fresh")));
        const Change lib{ "lib", "lib-1.jar", dir.filePath("new/0-lib-2.jar"), "lib-2.jar" };
        const Change other{ "user", "user-1.jar", dir.filePath("new/1-user-2.jar"), "user-2.jar" };
        const QString mods = dir.filePath("mods");

        QList<Hold> holds = holdsFor(mods, { lib });
        QCOMPARE(holds.size(), 1);
        QCOMPARE(holds.first().key, QStringLiteral("lib"));
        QCOMPARE(holds.first().other, QStringLiteral("user-1"));
        QCOMPARE(holds.first().file, QStringLiteral("user-1.jar"));
        QVERIFY(!holds.first().asks);
        // The other way round it is the one that asks.
        holds = holdsFor(mods, { other });
        QCOMPARE(holds.size(), 1);
        QVERIFY(holds.first().asks);
        // Together they fit, and somebody who wants it gets it.
        QVERIFY(holdsFor(mods, { lib, other }).isEmpty());
        QVERIFY(holdsFor(mods, { lib }, { "lib" }).isEmpty());

        // The last game ran into it, and now both are updated.
        QVERIFY(save("latest.log", "x\njava.lang.NoSuchMethodError: 'void a.Thing.fresh()'\n") && save("mods/user-1.jar", user("fresh")));
        const PlayedGaps gaps = playedGaps(dir.filePath("latest.log"), mods, "1", {});
        QCOMPARE(gaps.list.size(), 1);
        QCOMPARE(gaps.list.first().from, QStringLiteral("user-1"));
        QVERIFY(save("mods/lib-1.jar", thing({ "fresh" })));
        QVERIFY(playedGaps(dir.filePath("latest.log"), mods, "2", gaps).list.isEmpty());
    }

    void updateThatCanDoMore()
    {
        QTemporaryDir dir;
        const auto save = [&dir](const QString& name, const QByteArray& bytes) {
            QFile file(dir.filePath(name));
            return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
        };
        const auto calling = [](const QByteArray& owner, const QByteArray& name) { return jar({ { "a/Thing", "java/lang/Object", {}, { { owner, name } } } }); };
        const QByteArray plain = calling("java/lang/String", "length");
        const QByteArray starts = calling("java/lang/Runtime", "exec");
        QVERIFY(save("plain.jar", plain) && save("starts.jar", starts) && save("inside.jar", zipped({ { "META-INF/jars/in.jar", starts } })));
        QVERIFY(save("token.jar", calling("net/minecraft/class_320", "method_1674")) && save("code.jar", calling("java/net/URLClassLoader", "<init>")));
        QVERIFY(save("torn.jar", plain.left(plain.size() / 2)));
        const auto more = [&dir](const QString& from, const QString& to) { return newReach(dir.filePath(from), dir.filePath(to)); };
        QCOMPARE(more("plain.jar", "starts.jar"), Reaches(Reach::Programs));
        QCOMPARE(more("plain.jar", "inside.jar"), Reaches(Reach::Programs));
        QCOMPARE(more("plain.jar", "token.jar"), Reaches(Reach::SignIn));
        QCOMPARE(more("plain.jar", "code.jar"), Reaches(Reach::Code));
        // It always did, or there is nothing to compare with.
        QCOMPARE(more("starts.jar", "inside.jar"), Reaches());
        QCOMPARE(more("starts.jar", "plain.jar"), Reaches());
        QCOMPARE(more("torn.jar", "starts.jar"), Reaches());
    }

    void insideAndMixins()
    {
        const QByteArray inner = jar({ { "a/Thing", "java/lang/Object", {}, {} } });
        const Jar lib = put("outer.jar", zipped({ { "META-INF/jars/in.jar", inner } }));
        QCOMPARE(lib->classes.size(), 1);
        // It puts the method there itself when the game runs.
        const Jar user = put("mixes.jar", jar({ { "b/mixin/ThingMixin", "java/lang/Object", { "gone" }, {} }, { "b/User", "java/lang/Object", {}, { { "a/Thing", "gone" } } } }));
        QVERIFY(gapsIn({ lib, user }).isEmpty());
    }

    void damaged()
    {
        QByteArray bytes = jar({ { "a/Thing", "java/lang/Object", { "now" }, {} } });
        for (qsizetype cut = 0; cut < bytes.size(); cut += 3)
            QVERIFY(!put("cut.jar", bytes.first(cut))->whole);
        // Wherever a byte is wrong it may say nothing, but it has to come back.
        for (qsizetype at = 0; at < bytes.size(); at++) {
            QByteArray wrong = bytes;
            wrong[at] = static_cast<char>(wrong.at(at) ^ 0x7f);
            put("wrong.jar", wrong);
        }
    }

    // For a look at a real mods folder: PORTAL_LINKS=<folder>. It is only read.
    void folder()
    {
        const QString folder = qEnvironmentVariable("PORTAL_LINKS");
        if (folder.isEmpty())
            QSKIP("no folder given");
        QStringList paths;
        for (const QFileInfo& info : QDir(folder).entryInfoList({ "*.jar" }, QDir::Files))
            paths.append(info.filePath());
        QElapsedTimer clock;
        clock.start();
        const QList<Jar> jars = readJars(paths);
        const qint64 read = clock.restart();
        const QList<Gap> gaps = gapsIn(jars);
        qInfo("%d jars read in %lld ms, looked up in %lld ms, %d pairs", int(jars.size()), read, clock.elapsed(), int(gaps.size()));
        for (const Jar& one : jars) {
            if (!one->whole)
                qInfo("  not whole: %s", qPrintable(one->file));
        }
        for (const Gap& gap : gaps)
            qInfo("  %s -> %s: %d, %s (%s)", qPrintable(gap.from), qPrintable(gap.to), int(gap.missing.size()), qPrintable(gap.missing.first().key()), qPrintable(gap.missing.first().asker));
    }
};

QTEST_GUILESS_MAIN(ModLinksTest)
#include "ModLinks_test.moc"
