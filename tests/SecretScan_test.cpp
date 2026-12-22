// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QStringEncoder>
#include <QTemporaryDir>
#include <QTest>

#include "SecretScan.h"

using SecretScan::Found;
using SecretScan::Kind;

namespace {

// Made up, and put together here from pieces so nobody's scanner takes them for real ones.
QByteArray letters(int count)
{
    static const QByteArray some = "q7Zk2mXw9RtB4vNc6LpD8sHf3GjY5aUe1";
    return some.repeated(count / static_cast<int>(some.size()) + 1).left(count);
}

QByteArray webhook()
{
    return "https://discord" + QByteArray(".com/api/web") + "hooks/" + "123456789012345678" + "/" + letters(60);
}

QByteArray jwt()
{
    return "ey" + QByteArray("J") + letters(20) + "." + letters(40) + "." + letters(30);
}

QByteArray gitHubKey()
{
    return "gh" + QByteArray("p_") + letters(36);
}

QByteArray privateKey()
{
    return "-----BEGIN " + QByteArray("RSA PRIVATE") + " KEY-----\n" + letters(64) + "\n";
}

void put(const QString& path, const QByteArray& bytes)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

}  // namespace

class SecretScanTest : public QObject {
    Q_OBJECT

   private slots:
    void namesTell_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<int>("kind");
        const auto row = [](const char* path, Kind kind) { QTest::newRow(path) << QString(path) << static_cast<int>(kind); };
        const auto fine = [](const char* path) { QTest::newRow(path) << QString(path) << -1; };
        row("minecraft/.env", Kind::Environment);
        row(".env.local", Kind::Environment);
        fine(".env.example");
        fine("config/environment.toml");
        row("keys/id_ed25519", Kind::PrivateKey);
        fine("keys/id_ed25519.pub");
        row("server.ppk", Kind::PrivateKey);
        row("minecraft/World.JKS", Kind::KeyStore);
        row("vault.kdbx", Kind::KeyStore);
        row("accounts.json", Kind::Accounts);
        row("sealed-accounts.json", Kind::Accounts);
        row("launcher_accounts_microsoft_store.json", Kind::Accounts);
        fine("config/my-accounts.json");
        row("home/.git-credentials", Kind::SavedSignIn);
        fine("minecraft/mods/a.jar");
    }
    void namesTell()
    {
        QFETCH(QString, path);
        QFETCH(int, kind);
        const auto found = SecretScan::byName(path);
        QCOMPARE(found ? static_cast<int>(*found) : -1, kind);
    }

    void textTells_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("line");
        const auto row = [](const char* name, const char* path, const QByteArray& text, Kind kind, int line) {
            QTest::newRow(name) << QString(path) << text << static_cast<int>(kind) << line;
        };
        row("webhook", "config/chat.toml", "[chat]\n\nurl = \"" + webhook() + "\"\n", Kind::Webhook, 3);
        row("jwt", "notes.txt", "a\nb " + jwt() + " c", Kind::Token, 2);
        row("github", "scripts/push.sh", "git push https://x:" + gitHubKey() + "@example.com/a.git", Kind::AddressPassword, 1);
        row("github alone", "notes.md", "mine is " + gitHubKey(), Kind::Token, 1);
        row("private key", "config/some.txt", "first\n" + privateKey(), Kind::PrivateKey, 2);
        row("json", "config/bot.json", "{\n  \"enabled\": true,\n  \"token\": \"" + letters(30) + "\"\n}", Kind::Token, 3);
        row("json on one line", "config/bot.json", "{\"a\":1,\"apiKey\":\"" + letters(20) + "\"}", Kind::Token, 1);
        row("toml", "config/bot.toml", "\taccess_token = '" + letters(24) + "'", Kind::Token, 1);
        row("forge cfg", "config/old.cfg", "general {\n    S:password=" + letters(10) + "\n}", Kind::Password, 2);
        row("yaml", "config/db.yml", "db:\n  password: " + letters(12), Kind::Password, 2);
        row("properties", "server.properties", "motd=A\r\nrcon.password=" + letters(9) + "\r\n", Kind::Password, 2);
        row("words as a password", "config/db.yml", "password: \"" + QByteArray("correct horse") + " battery staple\"", Kind::Password, 1);
        row("script", "kubejs/server_scripts/a.js", "const c = {\n  secret: \"" + letters(16) + "\"\n}", Kind::Token, 2);
        row("address", "config/db.toml", "url = \"mysql://pack:" + letters(12) + "@db.example.com/x\"", Kind::AddressPassword, 1);
        row("kept copy", "config/bot.toml.bak", "token = \"" + letters(30) + "\"", Kind::Token, 1);
    }
    void textTells()
    {
        QFETCH(QString, path);
        QFETCH(QByteArray, text);
        QFETCH(int, kind);
        QFETCH(int, line);
        QVERIFY(SecretScan::isText(path));
        const auto found = SecretScan::inText(path, text);
        QVERIFY(found.has_value());
        QCOMPARE(static_cast<int>(found->kind), kind);
        QCOMPARE(found->line, line);
        QCOMPARE(found->more, 0);
        QCOMPARE(found->path, path);
        // What a person or a script is told never has the value in it.
        for (const QByteArray& secret : { letters(9), webhook(), jwt(), gitHubKey() })
            QVERIFY(!SecretScan::why(*found).contains(QString::fromLatin1(secret)));
    }

    // What the settings of ordinary mods, scripts and resource packs hold.
    void ordinaryPacksAreQuiet_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QByteArray>("text");
        const auto row = [](const char* name, const char* path, const char* text) {
            QTest::newRow(name) << QString(path) << QByteArray(text).replace('\'', '"');
        };
        row("empty", "config/a.toml", "token = ''\npassword =\nsecret = ''\n");
        row("switches", "config/a.toml", "token = true\npassword = false\nsecret = 12345678901\napikey = 0xFFAABBCC\n");
        row("placeholders", "config/a.json",
            "{'token': 'YOUR_TOKEN_HERE', 'apiKey': '<insert api key>', 'password': 'changeme', 'secret': '${BOT_SECRET}',\n"
            "'access_token': '****************'}");
        row("an item called token", "kubejs/server_scripts/shop.js",
            "const token = Item.of('kubejs:gold_token')\nlet x = { token: 'kubejs:silver_token', secret: getSecretRoom() }\n");
        row("a tag", "config/shop.json5", "{ token: '#forge:tokens/gold' }");
        row("names", "config/quests/chapter.snbt", "{\n\tsecret: true\n\ttoken: 'SilverToken'\n\ttitle: 'The secret of the password'\n}");
        row("a picture", "config/hud.json", "{'token': 'textures/gui/token.png'}");
        row("words of a language", "kubejs/assets/kubejs/lang/de_de.json",
            "{'password': 'Dein Passwort12', 'token': 'Marke3 des Meisters'}");
        row("a longer setting name", "config/a.cfg", "I:tokenRange=1234567890\nS:passwordHint=Ask8yourfriend\nB:useSecretDoors=true\n");
        row("a comment", "config/a.toml", "# Set the password here. The token: ask the author of the server for it2.\nport = 25565\n");
        row("a page", "config/links.txt", "https://example.com/a@b/c and http://example.com:8080/x\nme@example.com");
        row("an example address", "config/db.toml", "url = 'mysql://username:password@localhost:3306/db'");
        row("a sentence to read", "config/login.yml", "password: 'Please enter your password2 now.'");
        row("options", "options.txt", "version:3955\nlastServer:play.example.com\nkey_key.attack:key.mouse.left\nsoundCategory_master:1.0\n");
        row("ids", "config/a.json", "{'uuid':'0a1b2c3d-4e5f-6071-8293-a4b5c6d7e8f9','sha512':'0a1b2c3d4e5f60718293a4b5c6d7e8f90a1b2c3d4e5f6071'}");
        row("a public key", "config/key.txt", "-----BEGIN PUBLIC KEY-----\nabcdefgh\n");
    }
    void ordinaryPacksAreQuiet()
    {
        QFETCH(QString, path);
        QFETCH(QByteArray, text);
        const auto found = SecretScan::inText(path, text);
        QVERIFY2(!found, found ? qPrintable(SecretScan::why(*found)) : "");
    }

    void onlyTextIsOpened()
    {
        for (const char* path : { "a.json", "config/A.TOML", "options.txt", "a.cfg.old", "a.toml.disabled" })
            QVERIFY2(SecretScan::isText(path), path);
        for (const char* path : { "mods/a.jar", "a.jar.disabled", "saves/a/level.dat", "r.0.0.mca", "a.png", "a.zip", "LICENSE" })
            QVERIFY2(!SecretScan::isText(path), path);
    }

    void everyPlaceIsCounted()
    {
        const QByteArray text = "a = 1\ntoken = \"" + letters(30) + "\"\nb = 2\npassword = \"" + letters(12) + "\"\n" + webhook() + "\n";
        const auto found = SecretScan::inText("config/a.toml", text);
        QVERIFY(found.has_value());
        QCOMPARE(found->line, 2);
        QCOMPARE(found->more, 2);
        QVERIFY(found->mayBeNeeded);
        // Found by its name and by its looks is one place.
        const auto once = SecretScan::inText("notes.txt", "token = \"" + gitHubKey() + "\"\n");
        QVERIFY(once.has_value());
        QCOMPARE(once->more, 0);
        QVERIFY(!once->mayBeNeeded);
        QVERIFY(SecretScan::inText("minecraft/config/a.toml", text)->mayBeNeeded);
    }

    void textOfNotepadIsRead()
    {
        const QString text = QStringLiteral("one\r\npassword=") + QString::fromLatin1(letters(12)) + QStringLiteral("\r\n");
        QStringEncoder encoder(QStringConverter::Utf16LE, QStringConverter::Flag::WriteBom);
        const QByteArray bytes = encoder.encode(text);
        const auto found = SecretScan::inText("a.txt", bytes);
        QVERIFY(found.has_value());
        QCOMPARE(found->line, 2);
    }

    void aFolderIsScanned()
    {
        QTemporaryDir dir;
        const auto at = [&dir](const char* name) { return dir.filePath(name); };
        put(at("config/a.toml"), "token = \"" + letters(30) + "\"");
        put(at("config/fine.toml"), "speed = 3");
        put(at(".env"), "x");
        put(at("mods/a.jar"), "token = \"" + letters(30) + "\"");
        put(at("huge.json"), QByteArray(SecretScan::kTextLimit + 1, ' '));
        QList<SecretScan::File> files;
        for (const char* name : { "config/a.toml", "config/fine.toml", ".env", "mods/a.jar", "huge.json", "gone.txt" })
            files.append({ name, at(name) });

        SecretScan::Memory memory;
        const SecretScan::Result first = SecretScan::scan(files, nullptr, &memory);
        QVERIFY(!first.cancelled);
        QCOMPARE(first.found.size(), 2);
        QCOMPARE(first.found.at(0).path, QStringLiteral("config/a.toml"));
        QCOMPARE(first.found.at(1).kind, Kind::Environment);
        QCOMPARE(first.notLookedInto, (QStringList{ "huge.json", "gone.txt" }));
        // The second look says the same without opening them again, and sees a file that changed.
        QCOMPARE(SecretScan::scan(files, nullptr, &memory).found, first.found);
        put(at("config/a.toml"), "token = \"\"");
        QCOMPARE(SecretScan::scan(files, nullptr, &memory).found.size(), 1);

        const std::atomic_bool stop = true;
        const SecretScan::Result stopped = SecretScan::scan(files, &stop, &memory);
        QVERIFY(stopped.cancelled);
        QVERIFY(stopped.found.isEmpty());
    }

    // Nothing in a big file, and nothing made to be slow, holds an export up.
    void bigTextIsFast()
    {
        QElapsedTimer timer;
        timer.start();
        const QByteArray lines = QByteArray("  \"some_setting_name\": \"token and password of nothing at all\", \n").repeated(30000);
        QVERIFY(!SecretScan::inText("config/a.json", lines.left(SecretScan::kTextLimit)));
        QVERIFY(!SecretScan::inText("config/a.json", QByteArray("token").repeated(400000)));
        QVERIFY(!SecretScan::inText("config/a.json", "https://" + QByteArray(SecretScan::kTextLimit - 20, 'a') + "@"));
        QVERIFY2(timer.elapsed() < 20000, qPrintable(QString::number(timer.elapsed())));
    }
};

QTEST_GUILESS_MAIN(SecretScanTest)

#include "SecretScan_test.moc"
