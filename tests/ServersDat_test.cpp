// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <sstream>

#include <io/stream_reader.h>
#include <io/stream_writer.h>
#include <tag_compound.h>
#include <tag_list.h>
#include <tag_primitive.h>
#include <tag_string.h>

#include "minecraft/NbtText.h"
#include "minecraft/ServersDat.h"

namespace {

QByteArray bytesOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool put(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

// A list as a newer game writes it, with things Portal has never heard of.
QByteArray listOf(const std::string& name)
{
    nbt::tag_compound server;
    server.put("name", name);
    server.put("ip", "play.example.net");
    server.put("hidden", nbt::tag_byte(1));
    server.put("acceptedCodeOfConduct", nbt::tag_int(1234));
    nbt::tag_list list;
    list.push_back(std::move(server));
    nbt::tag_compound root;
    root.put("servers", nbt::value(std::move(list)));
    root.put("somethingNew", nbt::tag_int(7));
    std::ostringstream out;
    nbt::io::write_tag("", root, out);
    return QByteArray::fromStdString(out.str());
}

const QString kParty = QStringLiteral("Party ") + QString::fromUtf8("\xf0\x9f\x98\x80");
const std::string kPartyByJava = "Party \xed\xa0\xbd\xed\xb8\x80";

}  // namespace

class ServersDatTest : public QObject {
    Q_OBJECT

   private slots:
    void whatTheGameHidesIsNotInTheWay()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("servers.dat");
        QVERIFY(put(path, listOf("Minecraft Server")));
        QCOMPARE(ServersDat::read(path).size(), 1);
        QVERIFY(ServersDat::read(path).first().hidden);
        // A pack that brings this server puts it where the player can see it.
        QCOMPARE(ServersDat::mergeAppend(path, { { "Example", "play.example.net" } }), 1);
        const auto servers = ServersDat::read(path);
        QCOMPARE(servers.size(), 2);
        QVERIFY(servers.at(0).hidden);
        QVERIFY(!servers.at(1).hidden);
    }

    void textIsWhatTheGameReadsAndWrites()
    {
        QCOMPARE(NbtText::write(kParty), kPartyByJava);
        QCOMPARE(NbtText::read(kPartyByJava), kParty);
        // What Portal used to write, and Java could not read.
        QCOMPARE(NbtText::read("Party \xf0\x9f\x98\x80"), kParty);
        for (const QString& plain : { QStringLiteral("Homestead"), QStringLiteral("caf\u00e9 \u0434\u043e\u043c \u4e2d\u6587"), QString() }) {
            QCOMPARE(NbtText::write(plain), plain.toStdString());
            QCOMPARE(NbtText::read(plain.toStdString()), plain);
        }
        QCOMPARE(NbtText::read("cut \xe4\xb8"), QStringLiteral("cut \ufffd\ufffd"));
    }

    void whatTheGameWroteStays()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("servers.dat");
        QVERIFY(put(path, listOf(kPartyByJava)));
        ServersDat::File file(path);
        QCOMPARE(file.read(), ServersDat::File::State::Read);
        QCOMPARE(file.servers.size(), 1);
        QCOMPARE(file.servers.first().name, kParty);
        QCOMPARE(file.write(), QString());
        QCOMPARE(bytesOf(path), listOf(kPartyByJava));

        file.servers.append({ QStringLiteral("Second"), QStringLiteral("two.example.net") });
        file.servers.first().acceptTextures = true;
        QCOMPARE(file.write(), QString());
        std::istringstream in(bytesOf(path).toStdString());
        const auto root = nbt::io::read_compound(in).second;
        QCOMPARE(root->at("somethingNew").as<nbt::tag_int>().get(), 7);
        const auto& first = root->at("servers").as<nbt::tag_list>().at(0).as<nbt::tag_compound>();
        QCOMPARE(first.at("acceptedCodeOfConduct").as<nbt::tag_int>().get(), 1234);
        QCOMPARE(int(first.at("hidden").as<nbt::tag_byte>().get()), 1);
        QCOMPARE(int(first.at("acceptTextures").as<nbt::tag_byte>().get()), 1);
        QCOMPARE(ServersDat::read(path).size(), 2);
    }

    void aListPortalBrokeIsMendedByTheNextSave()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("servers.dat");
        QVERIFY(put(path, listOf("Party \xf0\x9f\x98\x80")));
        ServersDat::File file(path);
        file.read();
        QCOMPARE(file.write(), QString());
        QCOMPARE(bytesOf(path), listOf(kPartyByJava));
    }

    // The game and Portal both changed the list since Portal read it: a server the game added, one it removed, one it
    // wrote something new about, and one Portal added.
    void whatTheGameWroteMeanwhileIsJoined()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("servers.dat");
        const auto named = [](const char* name) { return ServersDat::Entry{ .name = QLatin1String(name), .address = QLatin1String(name) + ".example.net" }; };
        ServersDat::File start(path);
        start.read();
        start.servers = { named("one"), named("two"), named("three") };
        QCOMPARE(start.write(), QString());

        ServersDat::File ours(path);
        ours.read();
        ServersDat::File game(path);
        game.read();
        game.servers.removeAt(1);
        game.servers[0].icon = "bmV3";
        game.servers.append(named("by the game"));
        QCOMPARE(game.write(), QString());

        ours.servers.append(named("by Portal"));
        bool joined = false;
        QCOMPARE(ours.write(&joined), QString());
        QVERIFY(joined);
        QStringList names;
        for (const auto& server : ServersDat::read(path))
            names.append(server.name);
        QCOMPARE(names, QStringList({ "one", "three", "by Portal", "by the game" }));
        QCOMPARE(ServersDat::read(path).first().icon, std::string("bmV3"));

        // Nobody else wrote: what Portal has is what is there.
        joined = false;
        ours.servers.removeLast();
        QCOMPARE(ours.write(&joined), QString());
        QVERIFY(!joined);
        QCOMPARE(ServersDat::read(path).size(), 3);
    }

    void aDamagedListIsKeptAside()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("servers.dat");
        QVERIFY(put(path, "not a list"));
        QCOMPARE(ServersDat::mergeAppend(path, { { QStringLiteral("a"), QStringLiteral("b") } }), -1);
        QCOMPARE(bytesOf(path), QByteArray("not a list"));

        ServersDat::File file(path);
        QCOMPARE(file.read(), ServersDat::File::State::Damaged);
        // Looking changes nothing.
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 1);
        file.servers.append({ QStringLiteral("New"), QStringLiteral("new.example.net") });
        QCOMPARE(file.write(), QString());
        QCOMPARE(bytesOf(path + ".bad"), QByteArray("not a list"));
        QCOMPARE(ServersDat::read(path).size(), 1);
    }

    void whatWasNotReadIsNotWritten()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("servers.dat");
        QVERIFY(put(path, listOf("Homestead")));
        ServersDat::File file(path);
        QVERIFY(!file.write().isEmpty());
        QCOMPARE(bytesOf(path), listOf("Homestead"));
        // A folder in its place is there and cannot be read, on every system.
        QVERIFY(QDir(dir.path()).mkdir("folder"));
        ServersDat::File held(dir.filePath("folder"));
        QCOMPARE(held.read(1), ServersDat::File::State::Unreadable);
        QVERIFY(!held.write().isEmpty());
    }

    void addingKeepsTheOrderAndSkipsWhatIsThere()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("servers.dat");
        QCOMPARE(ServersDat::mergeAppend(path, { { QStringLiteral("One"), QStringLiteral("one.example.net") } }), 1);
        QCOMPARE(ServersDat::mergeAppend(path, { { QStringLiteral("Again"), QStringLiteral(" ONE.example.net") },
                                                 { QString(), QStringLiteral("two.example.net") },
                                                 { QStringLiteral("No address"), QString() } }),
                 1);
        const auto servers = ServersDat::read(path);
        QCOMPARE(servers.size(), 2);
        QCOMPARE(servers.at(0).name, QStringLiteral("One"));
        QCOMPARE(servers.at(1).name, QStringLiteral("Minecraft Server"));
        QCOMPARE(ServersDat::mergeAppend(path, { { QStringLiteral("One"), QStringLiteral("one.example.net") } }), 0);
    }
};

QTEST_GUILESS_MAIN(ServersDatTest)

#include "ServersDat_test.moc"
