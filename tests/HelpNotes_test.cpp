// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTest>

#include "portalsocial/HelpNotes.h"

using namespace PortalSocial;
using Syntax = Sync::OptionsDocument::Syntax;

namespace {

HelpChange change(const char* key, const char* what, const QVariant& to, const QJsonObject& was)
{
    return { QString::fromLatin1(key), QStringLiteral("Mia"), 1790000000000.0, { QString::fromLatin1(what), to }, was };
}
const QJsonObject kSixGigabytes{ { "mb", 4096 }, { "own", false }, { "to", 6144 } };

}  // namespace

class HelpNotesTest : public QObject {
    Q_OBJECT

    static bool put(const QString& path, const QByteArray& bytes)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    }
    static QByteArray get(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

   private slots:
    void itIsStillThereAfterwards()
    {
        const QTemporaryDir root;
        {
            HelpNotes notes(root.path());
            QVERIFY(notes.add(change("letter01/0", "memory", 6144, kSixGigabytes)));
            QVERIFY(notes.add(change("letter01/1", "render", 8, { { "value", "24" } })));
        }
        HelpNotes notes(root.path());
        QCOMPARE(notes.all().size(), 2);
        QVERIFY(notes.find(QStringLiteral("letter01/0")));
        QCOMPARE(notes.find(QStringLiteral("letter01/1"))->was.value(QStringLiteral("value")).toString(), QStringLiteral("24"));
        QVERIFY(notes.take(QStringLiteral("letter01/0")));
        QCOMPARE(HelpNotes(root.path()).all().size(), 1);
        QVERIFY(notes.take(QStringLiteral("letter01/1")));
        QVERIFY(!QFile::exists(HelpNotes::path(root.path())));
    }

    void whatCannotBeWrittenDownIsNotDone()
    {
        HelpNotes nowhere(QDir::temp().filePath(QStringLiteral("there/is/no/such/folder")));
        QVERIFY(!nowhere.add(change("letter01/0", "memory", 6144, kSixGigabytes)));
        QVERIFY(nowhere.all().isEmpty());
        QVERIFY(!HelpNotes(QString()).add(change("letter01/0", "memory", 6144, kSixGigabytes)));
        // Nor what could not be undone from it.
        const QTemporaryDir root;
        QVERIFY(!HelpNotes(root.path()).add(change("letter01/0", "memory", 6144, {})));
    }

    void aFileOutsideTheGameIsNeverNamed()
    {
        const auto off = [](const char* rel) { return HelpChange::read(change("letter01/0", "off", QStringLiteral("m:AANobbMI"), { { "rel", rel } }).json()).has_value(); };
        QVERIFY(off("mods/sodium.jar"));
        QVERIFY(!off("../other/mods/sodium.jar"));
        QVERIFY(!off("mods/../../x.jar"));
        QVERIFY(!off("C:/Windows/x.jar"));
        QVERIFY(!off("/etc/x"));
        QVERIFY(!off("mods\\..\\x.jar"));
        QVERIFY(!off(""));
        QVERIFY(!HelpChange::read(change("letter01/0", "shader", {}, { { "value", "x" }, { "file", "config/other.cfg" } }).json()));
        QVERIFY(!HelpChange::read(change("../x", "memory", 6144, kSixGigabytes).json()));
    }

    void oneValueAndNothingElse()
    {
        const QTemporaryDir root;
        const QString path = root.filePath(QStringLiteral("options.txt"));
        QVERIFY(put(path, "version:3955\r\nrenderDistance:24\r\nlang:de_de\r\n"));
        Swapped done = swapValue(path, Syntax::ColonLines, QStringLiteral("renderDistance"), QStringLiteral("8"));
        QVERIFY(done.problem.isEmpty());
        QCOMPARE(done.was, QStringLiteral("24"));
        QCOMPARE(get(path), QByteArray("version:3955\r\nrenderDistance:8\r\nlang:de_de\r\n"));
        // The game was played and wrote the whole file anew, with something else changed in it. This one still goes back.
        QVERIFY(put(path, "version:3955\nlang:en_us\nrenderDistance:8\nfov:0.5\n"));
        done = swapValue(path, Syntax::ColonLines, QStringLiteral("renderDistance"), QStringLiteral("24"), QStringLiteral("8"));
        QVERIFY(done.problem.isEmpty());
        QCOMPARE(get(path), QByteArray("version:3955\nlang:en_us\nrenderDistance:24\nfov:0.5\n"));
        // Moved by the player since: theirs stays.
        QVERIFY(put(path, "renderDistance:12\n"));
        QVERIFY(!swapValue(path, Syntax::ColonLines, QStringLiteral("renderDistance"), QStringLiteral("24"), QStringLiteral("8")).problem.isEmpty());
        QCOMPARE(get(path), QByteArray("renderDistance:12\n"));
        QVERIFY(!swapValue(root.filePath(QStringLiteral("none.txt")), Syntax::ColonLines, QStringLiteral("a"), QStringLiteral("b")).problem.isEmpty());
        // A shader mod without a word about it yet.
        const QString iris = root.filePath(QStringLiteral("iris.properties"));
        QVERIFY(put(iris, "shaderPack=Pretty.zip\n"));
        QVERIFY(swapValue(iris, Syntax::Properties, QStringLiteral("enableShaders"), QStringLiteral("false")).was.isNull());
        QCOMPARE(get(iris), QByteArray("enableShaders=false\nshaderPack=Pretty.zip\n"));
    }

    void theWayBackFromAPackPutRight()
    {
        PackChange moved;
        moved.what = PackChange::Do::Set;
        moved.type = QStringLiteral("mod");
        moved.project = QStringLiteral("AANobbMI");
        moved.version = QStringLiteral("sodium02");
        moved.sha1 = QString(40, QLatin1Char('2'));
        moved.wasVersion = QStringLiteral("sodium01");
        moved.wasSha1 = QString(40, QLatin1Char('1'));
        PackChange came = moved;
        came.what = PackChange::Do::Add;
        came.project = QStringLiteral("P7dR8mSH");
        came.wasVersion.clear();
        came.wasSha1.clear();
        const QList<PackChange> back = wayBack({ moved, came });
        QCOMPARE(back.at(0).version, QStringLiteral("sodium01"));
        QCOMPARE(back.at(0).wasSha1, moved.sha1);
        QCOMPARE(back.at(1).what, PackChange::Do::Remove);
        QCOMPARE(back.at(1).wasSha1, came.sha1);
        QJsonArray changes;
        for (const PackChange& one : back) {
            QCOMPARE(PackChange::read(one.json()), std::optional(one));
            changes.append(one.json());
        }
        const QTemporaryDir root;
        QVERIFY(HelpNotes(root.path()).add(change("letter01/0", "pack", {}, { { "changes", changes }, { "off", QJsonArray{ "mods/iris.jar" } } })));
        QCOMPARE(HelpNotes(root.path()).all().size(), 1);
    }
};

QTEST_GUILESS_MAIN(HelpNotesTest)

#include "HelpNotes_test.moc"
