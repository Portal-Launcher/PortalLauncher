// SPDX-License-Identifier: GPL-3.0-only
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include "discord/DiscordFrames.h"
#include "discord/DiscordLink.h"
#include "discord/PresenceCard.h"

using namespace PortalDiscord;

namespace {

const QString kId = QStringLiteral("123456789012345678");
const qint64 kStarted = 1'800'000'000;
const QString kDot = QStringLiteral(" \u00B7 ");

Game homestead()
{
    Game game;
    game.name = QStringLiteral("Homestead");
    game.version = QStringLiteral("1.20.1");
    game.loader = QStringLiteral("Fabric");
    game.packTitle = QStringLiteral("Homestead");
    game.packIcon = QStringLiteral("https://cdn.modrinth.com/data/abc/icon.png");
    game.packPage = QStringLiteral("https://modrinth.com/modpack/homestead-cozy");
    game.startedAt = kStarted;
    game.playedSeconds = 42 * 3600 + 59;
    return game;
}

Situation playing(const QList<Game>& games)
{
    Situation now;
    now.games = games;
    now.launcher = Launcher::Open;
    return now;
}

QByteArray header(quint32 op, quint32 length)
{
    QByteArray out(8, '\0');
    qToLittleEndian<quint32>(op, out.data());
    qToLittleEndian<quint32>(length, out.data() + 4);
    return out;
}

#ifdef Q_OS_UNIX
// Enough of Discord to greet somebody and write down what it is told.
class FakeDiscord : public QObject {
   public:
    explicit FakeDiscord(const QString& path)
    {
        connect(&m_server, &QLocalServer::newConnection, this, [this] {
            m_socket = m_server.nextPendingConnection();
            m_reader.clear();
            connect(m_socket, &QLocalSocket::readyRead, this, [this] {
                m_reader.feed(m_socket->readAll());
                while (const std::optional<Frame> frame = m_reader.next()) {
                    heard.append(*frame);
                    if (frame->op == Op::Handshake && welcoming)
                        say(Op::Frame, QJsonObject{ { "cmd", "DISPATCH" }, { "evt", "READY" } });
                }
            });
        });
        m_server.listen(path);
    }

    bool isListening() const { return m_server.isListening(); }
    void say(Op op, const QJsonObject& body)
    {
        m_socket->write(encodeFrame(op, body));
        m_socket->flush();
    }

    bool welcoming = true;
    QList<Frame> heard;

   private:
    QLocalServer m_server;
    QLocalSocket* m_socket = nullptr;
    FrameReader m_reader;
};
#endif

}  // namespace

class DiscordPresenceTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- What the card says

    void aGameWithNothingTouched()
    {
        const Card card = cardFor({}, playing({ homestead() }));
        QCOMPARE(card.details, QStringLiteral("Homestead"));
        QCOMPARE(card.state, QStringLiteral("Minecraft 1.20.1") + kDot + QStringLiteral("Fabric"));
        QCOMPARE(card.startedAt, kStarted);
        QCOMPARE(card.largeImage, QStringLiteral("https://cdn.modrinth.com/data/abc/icon.png"));
        // The pack is called what the instance is called, so the tooltip would only say it again.
        QVERIFY(card.largeText.isEmpty());
        QCOMPARE(card.smallImage, QStringLiteral("portal"));
        QCOMPARE(card.buttonLabel, QStringLiteral("View on Modrinth"));
        QCOMPARE(card.headline, Card::Headline::Details);
    }

    void getPortalRidesAlongWhereverPortalSpeaks()
    {
        // With a game, after the pack's page; without a pack, alone; while choosing what to play, too.
        QCOMPARE(cardFor({}, playing({ homestead() })).getLabel, QStringLiteral("Get Portal Launcher"));
        Game plain;
        plain.name = QStringLiteral("Survival");
        const Card alone = cardFor({}, playing({ plain }));
        QVERIFY(alone.buttonUrl.isEmpty());
        QCOMPARE(alone.getUrl, QString::fromLatin1(kGetPortalUrl));
        const QJsonArray one = activityJson(alone).value("buttons").toArray();
        QCOMPARE(one.size(), 1);
        QCOMPARE(one.at(0).toObject().value("url").toString(), QString::fromLatin1(kGetPortalUrl));
        Situation choosing;
        choosing.launcher = Launcher::Open;
        QCOMPARE(cardFor({}, choosing).getUrl, QString::fromLatin1(kGetPortalUrl));

        // Its own switch takes it away, and so does the card that says only "Minecraft".
        Choices off;
        off.getPortal = false;
        QVERIFY(cardFor(off, playing({ homestead() })).getUrl.isEmpty());
        QCOMPARE(activityJson(cardFor(off, playing({ homestead() }))).value("buttons").toArray().size(), 1);
        Choices bare;
        bare.justMinecraft = true;
        QVERIFY(cardFor(bare, playing({ homestead() })).getUrl.isEmpty());

        // The plain card, sent after Discord refused the full one, has no buttons at all.
        QVERIFY(!activityJson(cardFor({}, playing({ homestead() })), Dress::Plain).contains("buttons"));
    }

    void plainMinecraftHasNoLoaderAndNoPack()
    {
        Game game;
        game.name = QStringLiteral("Survival with friends");
        game.version = QStringLiteral("1.21.4");
        game.startedAt = 5;
        const Card card = cardFor({}, playing({ game }));
        QCOMPARE(card.details, QStringLiteral("Survival with friends"));
        QCOMPARE(card.state, QStringLiteral("Minecraft 1.21.4"));
        QCOMPARE(card.largeImage, QStringLiteral("portal"));
        QVERIFY(card.smallImage.isEmpty());
        QVERIFY(card.buttonUrl.isEmpty());
        QVERIFY(card.buttonLabel.isEmpty());
    }

    void nothingIsSaidTwice_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("state");
        QTest::newRow("version in the name") << "Fabulously Optimized 1.20.1" << QString("Minecraft" + kDot + "Fabric");
        QTest::newRow("everything in the name") << "Minecraft 1.20.1 Fabric" << "";
        QTest::newRow("minecraft in the name") << "minecraft 1.20.1" << "Fabric";
        QTest::newRow("a v before it") << "Homestead v1.20.1" << QString("Minecraft" + kDot + "Fabric");
        // 1.20.1 is not in 1.20.10, and not in 11.20.1.
        QTest::newRow("another version") << "Testing 1.20.10" << QString("Minecraft 1.20.1" + kDot + "Fabric");
        QTest::newRow("another version still") << "Testing 11.20.1" << QString("Minecraft 1.20.1" + kDot + "Fabric");
        QTest::newRow("part of a word") << "Fabrication" << QString("Minecraft 1.20.1" + kDot + "Fabric");
    }

    void nothingIsSaidTwice()
    {
        QFETCH(QString, name);
        QFETCH(QString, state);
        Game game = homestead();
        game.name = name;
        QCOMPARE(cardFor({}, playing({ game })).state, state);
    }

    void everySwitchTakesItsPartAway()
    {
        const Situation now = playing({ homestead() });
        Choices choices;
        choices.version = false;
        QCOMPARE(cardFor(choices, now).state, QString("Minecraft" + kDot + "Fabric"));
        choices.loader = false;
        QCOMPARE(cardFor(choices, now).state, QStringLiteral("Minecraft"));
        choices.playtime = true;
        QCOMPARE(cardFor(choices, now).state, QString("Minecraft" + kDot + "42 h played"));
        choices.elapsed = false;
        QCOMPARE(cardFor(choices, now).startedAt, qint64(0));
        choices.button = false;
        QVERIFY(cardFor(choices, now).buttonUrl.isEmpty());
        choices.icon = false;
        QCOMPARE(cardFor(choices, now).largeImage, QStringLiteral("portal"));
        choices.portalArt = false;
        QVERIFY(cardFor(choices, now).largeImage.isEmpty());

        // Without the name the game stands in for it, and the pack's own name does not slip in under the picture.
        Game game = homestead();
        game.name = QStringLiteral("My secret");
        Choices nameless;
        nameless.name = false;
        const Card card = cardFor(nameless, playing({ game }));
        QCOMPARE(card.details, QStringLiteral("Minecraft"));
        QCOMPARE(card.state, QString("1.20.1" + kDot + "Fabric"));
        QVERIFY(card.largeText.isEmpty());
    }

    void thePackIsATooltipWhenTheInstanceIsCalledOtherwise()
    {
        Game game = homestead();
        game.name = QStringLiteral("With Sam");
        QCOMPARE(cardFor({}, playing({ game })).largeText, QStringLiteral("Homestead"));
    }

    void justMinecraftSaysNothingElse()
    {
        Choices choices;
        choices.justMinecraft = true;
        choices.playtime = true;
        choices.line1 = QStringLiteral("{name} tonight");
        const QByteArray sent = QJsonDocument(activityJson(cardFor(choices, playing({ homestead(), homestead() })))).toJson();
        QVERIFY(sent.contains("Minecraft"));
        for (const char* secret : { "Homestead", "homestead", "1.20.1", "Fabric", "42", "tonight", "https", "more" })
            QVERIFY2(!sent.contains(secret), secret);
        // How long is a switch of its own.
        QVERIFY(sent.contains("1800000000"));
    }

    void theGameStartedLastIsTheOneShown()
    {
        Game older = homestead();
        Game newer = homestead();
        newer.name = QStringLiteral("Create");
        newer.startedAt = older.startedAt + 60;
        Card card = cardFor({}, playing({ older, newer }));
        QCOMPARE(card.details, QStringLiteral("Create"));
        QVERIFY(card.state.endsWith(QStringLiteral("and 1 more")));
        // Whatever the order they come in.
        card = cardFor({}, playing({ newer, older }));
        QCOMPARE(card.details, QStringLiteral("Create"));
    }

    void aHiddenGameLeavesNoTrace()
    {
        Game open = homestead();
        Game hidden = homestead();
        hidden.name = QStringLiteral("Secret");
        hidden.startedAt = open.startedAt + 60;
        hidden.hidden = true;
        const Card card = cardFor({}, playing({ open, hidden }));
        QCOMPARE(card.details, QStringLiteral("Homestead"));
        QVERIFY(!card.state.contains(QStringLiteral("more")));
        // Alone, not even that the launcher is open: "choosing what to play" would be untrue.
        QVERIFY(cardFor({}, playing({ hidden })).isEmpty());
        QVERIFY(activityJson(cardFor({}, playing({ hidden }))).isEmpty());
    }

    void theLauncherBetweenGames()
    {
        Situation now;
        QVERIFY(cardFor({}, now).isEmpty());
        now.launcher = Launcher::Open;
        const Card open = cardFor({}, now);
        QCOMPARE(open.details, QStringLiteral("Choosing what to play"));
        QCOMPARE(open.headline, Card::Headline::App);
        QCOMPARE(open.startedAt, qint64(0));
        now.launcher = Launcher::Away;
        const Card away = cardFor({}, now);
        QCOMPARE(away.details, QStringLiteral("Idle"));
        QCOMPARE(away.smallImage, QStringLiteral("idle"));
        Choices choices;
        choices.launcher = false;
        QVERIFY(cardFor(choices, now).isEmpty());
    }

    // ---- The person's own words

    void templates_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("loader");
        QTest::addColumn<QString>("expected");
        QTest::newRow("all there") << "{name} on {version} ({loader})" << "Fabric" << "Homestead on 1.20.1 (Fabric)";
        QTest::newRow("brackets go") << "{name} on {version} ({loader})" << "" << "Homestead on 1.20.1";
        QTest::newRow("separator goes") << "{version} - {loader} - {name}" << "" << "1.20.1 - Homestead";
        QTest::newRow("comma goes") << "{version}, {loader}, {name}" << "" << "1.20.1, Homestead";
        QTest::newRow("at the end") << "{version} | {loader}" << "" << "1.20.1";
        QTest::newRow("at the start") << "{loader}: {version}" << "" << "1.20.1";
        QTest::newRow("nothing else") << "{loader}" << "" << "";
        QTest::newRow("typed on purpose") << "- {name} -" << "Fabric" << "- Homestead -";
        QTest::newRow("unknown stays") << "{server} {name}" << "" << "{server} Homestead";
        QTest::newRow("open brace") << "{name {name}" << "" << "{name Homestead";
        QTest::newRow("no placeholders") << "  having   fun " << "" << "having fun";
    }

    void templates()
    {
        QFETCH(QString, text);
        QFETCH(QString, loader);
        QFETCH(QString, expected);
        QCOMPARE(fillTemplate(text, { QStringLiteral("Homestead"), QStringLiteral("1.20.1"), loader, QString() }), expected);
    }

    void aNameIsNeverReadAsATemplate()
    {
        QCOMPARE(fillTemplate(QStringLiteral("{name} {loader}"), { QStringLiteral("-= {version} =-"), QStringLiteral("1.20.1"), QString(), QString() }),
                 QStringLiteral("-= {version} =-"));
    }

    void ownWordsOnTheCard()
    {
        Choices choices;
        choices.line1 = QStringLiteral("Lost in {name}");
        choices.line2 = QStringLiteral("{loader}");
        Card card = cardFor(choices, playing({ homestead() }));
        QCOMPARE(card.details, QStringLiteral("Lost in Homestead"));
        QCOMPARE(card.state, QStringLiteral("Fabric"));
        // A switch that is off wins over the words, and a line with nothing left is Portal's again.
        choices.name = false;
        choices.loader = false;
        card = cardFor(choices, playing({ homestead() }));
        QCOMPARE(card.details, QStringLiteral("Lost in Minecraft"));
        QCOMPARE(card.state, QStringLiteral("1.20.1"));
    }

    // ---- What Discord takes

    void linesAreCutWhole()
    {
        const QString longName = QString(200, QLatin1Char('a'));
        QCOMPARE(clipText(longName).size(), kMaxText);
        QVERIFY(clipText(longName).endsWith(QChar(0x2026)));
        QCOMPARE(clipText(QString(kMaxText, QLatin1Char('a'))), QString(kMaxText, QLatin1Char('a')));
        QCOMPARE(clipText(QStringLiteral("  two\nlines\t ")), QStringLiteral("two lines"));
        QCOMPARE(clipText(QString(QChar(0x07)) + QStringLiteral("bell")), QStringLiteral("bell"));

        // An emoji takes two UTF-16 units, and the cut never falls between them. "a" in front puts them off the even places.
        const QString many = QStringLiteral("a") + QString::fromUtf8("\xF0\x9F\x8C\xB1").repeated(100);
        const QString cut = clipText(many);
        QVERIFY(cut.size() <= kMaxText);
        QVERIFY(cut.endsWith(QChar(0x2026)));
        QVERIFY(cut.at(cut.size() - 2).isLowSurrogate());
        QVERIFY(many.startsWith(cut.left(cut.size() - 1)));

        // Counted in bytes where that is asked for.
        const QString cyrillic = QString(120, QChar(0x0416));
        QCOMPARE(clipText(cyrillic), cyrillic);
        QVERIFY(clipText(cyrillic, kMaxText, 127).toUtf8().size() <= 127);
    }

    void aLineIsNeverTooShort()
    {
        Game game = homestead();
        game.name = QStringLiteral("X");
        QCOMPARE(cardFor({}, playing({ game })).details, QStringLiteral("\u201CX\u201D"));
        // One emoji is one character, whatever it is stored in.
        game.name = QString::fromUtf8("\xF0\x9F\x8C\xB1");
        QVERIFY(cardFor({}, playing({ game })).details.toUcs4().size() >= 2);
        game.name = QStringLiteral("   ");
        QCOMPARE(cardFor({}, playing({ game })).details, QStringLiteral("Minecraft"));
    }

    void onlyPublicAddresses()
    {
        QCOMPARE(publicUrl(QStringLiteral("https://modrinth.com/modpack/x"), kMaxUrl), QStringLiteral("https://modrinth.com/modpack/x"));
        QVERIFY(publicUrl(QStringLiteral("http://modrinth.com/modpack/x"), kMaxUrl).isEmpty());
        QVERIFY(publicUrl(QStringLiteral("file:///C:/Users/someone/icon.png"), kMaxUrl).isEmpty());
        QVERIFY(publicUrl(QStringLiteral("https://me:secret@example.org/x.png"), kMaxUrl).isEmpty());
        QVERIFY(publicUrl(QStringLiteral("https://example.org/") + QString(300, QLatin1Char('a')), kMaxUrl).isEmpty());
        QVERIFY(publicUrl(QString(), kMaxUrl).isEmpty());
    }

    void theActivity()
    {
        const QJsonObject full = activityJson(cardFor({}, playing({ homestead() })));
        QCOMPARE(full.value("type").toInt(-1), 0);
        QCOMPARE(full.value("details").toString(), QStringLiteral("Homestead"));
        QCOMPARE(full.value("timestamps").toObject().value("start").toInteger(), kStarted);
        QCOMPARE(full.value("status_display_type").toInt(-1), 2);
        const QJsonArray buttons = full.value("buttons").toArray();
        QCOMPARE(buttons.size(), 2);
        QVERIFY(buttons.size() <= kMaxButtons);
        for (const QJsonValue& button : buttons)
            QVERIFY(button.toObject().value("label").toString().size() <= kMaxButtonLabel);
        // The pack's page first, Portal's second.
        QCOMPARE(buttons.at(0).toObject().value("label").toString(), QStringLiteral("View on Modrinth"));
        QCOMPARE(buttons.at(1).toObject().value("url").toString(), QString::fromLatin1(kGetPortalUrl));
        QVERIFY(full.value("assets").toObject().value("large_image").toString().startsWith("https://"));
        // Nothing that invites, and nothing empty.
        for (const char* key : { "party", "secrets", "instance", "name" })
            QVERIFY2(!full.contains(QLatin1String(key)), key);
        QVERIFY(!full.value("assets").toObject().contains("large_text"));

        const QJsonObject plain = activityJson(cardFor({}, playing({ homestead() })), Dress::Plain);
        QVERIFY(!plain.contains("buttons"));
        QVERIFY(!plain.contains("status_display_type"));
        QVERIFY(!plain.value("assets").toObject().contains("large_image"));
        QCOMPARE(plain.value("assets").toObject().value("small_image").toString(), QStringLiteral("portal"));
        QCOMPARE(plain.value("details").toString(), QStringLiteral("Homestead"));
    }

    void theCommand()
    {
        const QJsonObject up = setActivityCommand(QJsonObject{ { "details", "Homestead" } }, 4321, QStringLiteral("7"));
        QCOMPARE(up.value("cmd").toString(), QStringLiteral("SET_ACTIVITY"));
        QCOMPARE(up.value("nonce").toString(), QStringLiteral("7"));
        QCOMPARE(up.value("args").toObject().value("pid").toInt(), 4321);
        QVERIFY(up.value("args").toObject().contains("activity"));
        const QJsonObject down = setActivityCommand({}, 4321, QStringLiteral("8"));
        QVERIFY(!down.value("args").toObject().contains("activity"));
    }

    void applicationIds()
    {
        QVERIFY(isApplicationId(kId));
        QVERIFY(!isApplicationId(QString()));
        QVERIFY(!isApplicationId(QStringLiteral("12345")));
        QVERIFY(!isApplicationId(QStringLiteral("12345678901234567x")));
        QVERIFY(!isApplicationId(kId + QLatin1Char('\n')));
    }

    // ---- Frames

    void aFrameOnTheWire()
    {
        const QByteArray bytes = encodeFrame(Op::Handshake, QJsonObject{ { "v", 1 } });
        QCOMPARE(bytes, header(0, 7) + QByteArray("{\"v\":1}"));
    }

    void framesInPieces()
    {
        const QByteArray bytes = encodeFrame(Op::Frame, QJsonObject{ { "evt", "READY" } }) + encodeFrame(Op::Ping, QByteArray("{}"));
        FrameReader reader;
        QList<Frame> got;
        for (const char byte : bytes) {
            reader.feed(QByteArray(1, byte));
            while (const auto frame = reader.next())
                got.append(*frame);
        }
        QCOMPARE(got.size(), 2);
        QCOMPARE(got.at(0).op, Op::Frame);
        QCOMPARE(got.at(0).json().value("evt").toString(), QStringLiteral("READY"));
        QCOMPARE(got.at(1).op, Op::Ping);
        QCOMPARE(got.at(1).body, QByteArray("{}"));

        // Both in one read, with the start of a third.
        reader.feed(bytes + header(1, 10) + "{\"a\"");
        QVERIFY(reader.next().has_value());
        QVERIFY(reader.next().has_value());
        QVERIFY(!reader.next().has_value());
        QVERIFY(!reader.isBroken());
        reader.feed(":true}");
        const auto third = reader.next();
        QVERIFY(third.has_value());
        QCOMPARE(third->json().value("a").toBool(), true);
    }

    void anEmptyBody()
    {
        FrameReader reader;
        reader.feed(header(2, 0));
        const auto frame = reader.next();
        QVERIFY(frame.has_value());
        QCOMPARE(frame->op, Op::Close);
        QVERIFY(frame->body.isEmpty());
        QVERIFY(frame->json().isEmpty());
    }

    void aFrameThatIsTooLong()
    {
        FrameReader reader;
        // What a negative length looks like as well.
        reader.feed(header(1, 0xFFFFFFFFu) + QByteArray(64, 'x'));
        QVERIFY(!reader.next().has_value());
        QVERIFY(reader.isBroken());
        // Nothing is kept for it however much more comes.
        reader.feed(encodeFrame(Op::Ping, QByteArray("{}")));
        QVERIFY(!reader.next().has_value());
        reader.clear();
        QVERIFY(!reader.isBroken());
        reader.feed(encodeFrame(Op::Ping, QByteArray("{}")));
        QVERIFY(reader.next().has_value());
        // The longest one that is still allowed is waited for.
        reader.feed(header(1, kMaxFrameBody));
        QVERIFY(!reader.next().has_value());
        QVERIFY(!reader.isBroken());
    }

    // ---- Where, when and how often

    void whereDiscordMayListen()
    {
        const QStringList folders = endpointFolders({ { "XDG_RUNTIME_DIR", "/run/user/1000/" }, { "TMPDIR", "/tmp" }, { "TEMP", "relative" } });
        QCOMPARE(folders.first(), QStringLiteral("/run/user/1000"));
        QVERIFY(folders.contains(QStringLiteral("/run/user/1000/app/com.discordapp.Discord")));
        QVERIFY(folders.contains(QStringLiteral("/run/user/1000/snap.discord")));
        QCOMPARE(folders.count(QStringLiteral("/tmp")), 1);
        QVERIFY(folders.indexOf(QStringLiteral("/tmp")) > folders.indexOf(QStringLiteral("/run/user/1000/snap.discord")));
        for (const QString& folder : folders)
            QVERIFY2(folder.startsWith(QLatin1Char('/')), qPrintable(folder));
        // Nothing set at all still leaves the last resort.
        QCOMPARE(endpointFolders({}).first(), QStringLiteral("/tmp"));
        // Portal in a Snap: its own runtime folder sits inside the person's.
        const QStringList snap = endpointFolders({ { "XDG_RUNTIME_DIR", "/run/user/1000/snap.portal" }, { "SNAP", "/snap/portal/1" } });
        QVERIFY(snap.contains(QStringLiteral("/run/user/1000")));
        QVERIFY(snap.contains(QStringLiteral("/run/user/1000/snap.discord")));
    }

    void triesGetFurtherApart()
    {
        QCOMPARE(retryDelayMs(1), qint64(5'000));
        QCOMPARE(retryDelayMs(2), qint64(10'000));
        qint64 last = 0;
        for (int failures = 0; failures < 100; failures++) {
            QVERIFY(retryDelayMs(failures) >= last);
            last = retryDelayMs(failures);
        }
        QCOMPARE(last, qint64(120'000));
    }

    void updatesKeepTheirDistance()
    {
        Pacer pacer;
        QCOMPARE(pacer.waitMs(0), qint64(0));
        pacer.sent(1'000);
        QCOMPARE(pacer.waitMs(1'000), qint64(Pacer::kGapMs));
        QCOMPARE(pacer.waitMs(1'000 + Pacer::kGapMs - 1), qint64(1));
        QCOMPARE(pacer.waitMs(1'000 + Pacer::kGapMs), qint64(0));
        QCOMPARE(pacer.waitMs(1'000 + 10 * Pacer::kGapMs), qint64(0));
    }

    // ---- A whole conversation, with a stand-in for Discord. Not on Windows, where the name of the
    // pipe is fixed and the real Discord may be at the other end of it.

#ifdef Q_OS_UNIX
    void aConversation()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        qputenv("XDG_RUNTIME_DIR", folder.path().toUtf8());
        FakeDiscord discord(folder.filePath(QStringLiteral("discord-ipc-0")));
        QVERIFY(discord.isListening());

        Link link;
        const Card card = cardFor({}, playing({ homestead() }));
        link.show(kId, activityJson(card), activityJson(card, Dress::Plain));
        QTRY_COMPARE(link.status(), Link::Status::Live);
        QTRY_COMPARE(discord.heard.size(), 2);
        QCOMPARE(discord.heard.at(0).op, Op::Handshake);
        QCOMPARE(discord.heard.at(0).json().value("client_id").toString(), kId);
        QCOMPARE(discord.heard.at(1).json().value("cmd").toString(), QStringLiteral("SET_ACTIVITY"));

        discord.say(Op::Ping, QJsonObject{ { "n", 1 } });
        QTRY_COMPARE(discord.heard.size(), 3);
        QCOMPARE(discord.heard.at(2).op, Op::Pong);
        QCOMPARE(discord.heard.at(2).json().value("n").toInt(), 1);

        // The same card again is no update, and another one waits its turn.
        link.show(kId, activityJson(card), activityJson(card, Dress::Plain));
        Situation between;
        between.launcher = Launcher::Open;
        link.show(kId, activityJson(cardFor({}, between)), activityJson(cardFor({}, between), Dress::Plain));
        QTest::qWait(100);
        QCOMPARE(discord.heard.size(), 3);

        // Taking it down does not wait.
        link.clear();
        QCOMPARE(link.status(), Link::Status::Idle);
        QTRY_COMPARE(discord.heard.size(), 5);
        QVERIFY(!discord.heard.at(3).json().value("args").toObject().contains("activity"));
        QCOMPARE(discord.heard.at(4).op, Op::Close);
    }

    void anUnknownApplicationIsNotTriedAgain()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        qputenv("XDG_RUNTIME_DIR", folder.path().toUtf8());
        FakeDiscord discord(folder.filePath(QStringLiteral("discord-ipc-0")));
        QVERIFY(discord.isListening());
        discord.welcoming = false;

        Link link;
        const QJsonObject activity = activityJson(cardFor({}, playing({ homestead() })));
        link.show(kId, activity, activity);
        QTRY_COMPARE(discord.heard.size(), 1);
        discord.say(Op::Close, QJsonObject{ { "code", 4000 }, { "message", "Invalid Client ID" } });
        QTRY_COMPARE(link.status(), Link::Status::Refused);
        link.show(kId, activity, activity);
        link.nudge();
        QTest::qWait(100);
        QCOMPARE(discord.heard.size(), 1);
        QCOMPARE(link.status(), Link::Status::Refused);
    }
#endif
};

QTEST_GUILESS_MAIN(DiscordPresenceTest)

#include "DiscordPresence_test.moc"
