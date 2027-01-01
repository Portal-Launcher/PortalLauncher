// SPDX-License-Identifier: GPL-3.0-only
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QMap>
#include <QSet>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUdpSocket>
#include <QUuid>
#include <QtEndian>

#include <algorithm>
#include <functional>
#include <optional>

#include "minecraft/AgentWorld.h"
#include "portalaccount/GuestLists.h"
#include "portalaccount/WorldDoor.h"
#include "portalaccount/WorldNights.h"
#include "portalaccount/Account.h"
#include "portalaccount/AccountSync.h"
#include "portalaccount/InstanceMatch.h"
#include "portalaccount/PeerLink.h"
#include "portalaccount/People.h"
#include "portalaccount/PeopleApi.h"
#include "portalaccount/HeldWords.h"
#include "portalaccount/OldStats.h"
#include "portalaccount/PcParts.h"
#include "portalaccount/Later.h"
#include "portalaccount/PlayLedger.h"
#include "portalaccount/PlaySession.h"
#include "portalaccount/PlayStats.h"
#include "portalaccount/Service.h"
#include "GZip.h"
#include "PrivateServers.h"
#include "portalaccount/PrivatePlay.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "portalaccount/VoiceWay.h"
#include "portalaccount/WorldTalk.h"
#include "portalaccount/PlayerSignature.h"
#include "portalaccount/AccountStore.h"
#include "portalaccount/StatsAgent.h"
#include "portalsocial/SocialJson.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace PortalAccount;

namespace {

// The statistics agent this build made, as the launcher ships it.
QByteArray shippedAgent()
{
    QFile file(QStringLiteral(PORTAL_STATS_AGENT_JAR));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// A game the statistics agent was played with (played.txt).
PortalAccount::Game known()
{
    PortalAccount::Game game;
    game.name = "Cobblestone Nights";
    game.minecraft = "1.21.1";
    game.loader = "NeoForge";
    return game;
}

PortalAccount::PcParts partsOf(const QList<PortalAccount::GraphicsCard>& cards)
{
    PortalAccount::PcParts parts;
    parts.cpu = "AMD Ryzen 7 5800X";
    parts.cards = cards;
    return parts;
}

// And one it was not.
PortalAccount::Game older()
{
    PortalAccount::Game game = known();
    game.minecraft = "1.6.4";
    game.loader = "Forge";
    return game;
}

// A file put somewhere for as long as it lives, and what was there before put back after.
class PutFor {
   public:
    PutFor(const QString& path, const QByteArray& bytes) : m_path(path)
    {
        QFile before(path);
        m_had = before.open(QIODevice::ReadOnly);
        if (m_had)
            m_before = before.readAll();
        before.close();
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            file.write(bytes);
    }
    ~PutFor()
    {
        if (!m_had) {
            QFile::remove(m_path);
            return;
        }
        QFile file(m_path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            file.write(m_before);
    }

   private:
    QString m_path;
    QByteArray m_before;
    bool m_had = false;
};

// A key made for this test and used nowhere else, and a signature made with it by another program (Node).
const char* const kKey =
    "MIIEvQIBADANBgkqhkiG9w0BAQEFAASCBKcwggSjAgEAAoIBAQC7FQi8BQ5v0irPYfqFaWrmHjbn"
    "MCwlBn2s1Js4InR+9i1ajAPlS8LBTc6vw1Qb7kfRDXm+QN98di7pT/r5rVSHUbxEEVBUrKcYboSe"
    "YRfbBTJCX51C+fFQlU5eyPp4iwFi72TbdVg8s4Mt75/cofJLgadlJDQpHlhb1NKZrz5VreR0O0CR"
    "F8yzF6r1CwTWs/7WlGq7WRy55AG34/dL0u6clTrtwaML6dT0Hhagw2aAqDkHOkaBXq0hpES/9tuT"
    "YZINR97bHtCVDOyQwla5hybpqHe39CcDu2FSkiLNXl965yop60qbjDTfrkWLoUuUidpXQQigYitx"
    "aLfSmnXX6HN1AgMBAAECggEAO4gFeAMp5WZc7hIRDJwPgruRn/6hxYRrwHAFFpdMN8xxgTM12CTE"
    "DAwM3bxLyvmHi9v8ZhCxrSLUabTkOcgwskDNpmFWDSPFpk4g0F84Hp9oL1vKqLHtWsWwIxRUM8CU"
    "B94C25zbH7HF5/utBKHZ/rH6yQH8wSrhVhOCkpoDvXJlbu2ynfjZA0bM3yoiLLG0PKYomXpvRTbe"
    "Seqhds2UBga7OCiad71me1LvO414yN2m9kHjOY6khOCMr32KPXVYT9heW9Iv9yQ6ogmSAevyQwcs"
    "J1T9jVCRyDp2yX/qUDWNdskyLvrIC+hCV7z9HcdOPObOGE8LwKeThNiFoFBrHwKBgQDkC9yn7W4M"
    "an+3xho701hSbbgaN/YjOR8+osiiYzcnfqLm9naNEmya/m7DooUpaRtK12zw1il0cYZAKh+/RH3v"
    "1yJG5nL+7Hf4gnqfTKR2KEqVirTPKMMTawHKQFwkpvGxs60hS6JnnfcQNQwiV2CujioViCvUaAIz"
    "wqQABU9mrwKBgQDSA7VlXMKUG8pIrs78jEMtsoC2Im8f1N3Vs3AA65dH7D1m8G1k9p/b7SkYw6r9"
    "Upcm43TPVQwu9AZOlOq2Nm3dc2yP4du9NzosJUHnSzoBCA5g+gzyiqsHV1XtLV4aJiOX/loWrP4v"
    "WrFOkIAr9fa2V83tvCNP6hmW0gBipnkRGwKBgAr3xxUMhk5ykNH15S0bbRQJ0uDv8BahmK8ahSvK"
    "OczcellBYVJHoJGTyx/9oQns1DM1STgMFNJU43ASlpRMZwIyBqQCUWWRWfPJ0rv2o7JLHcszcJ7G"
    "BxvX+a4Qil346YbybVE8ogL5xfgxlPPR4ASFMeD3O6RrnC+BHQIjPz5hAoGBAI9DrmO2MppcltKc"
    "RWEswcsToRAeT1YUnTvhy38lN679rilhzA562zRpBYb6O9PRmoER2yZwqv4Aw6ipl6+zU6Ek0yMX"
    "/RGH8iwZQmro+2mmuEBZc6mlBOTeJCTGtRH7gH54KbacTk25fYjNtFHI2YMsRLNvi1tBpDEpks+5"
    "Jo+PAoGAS4U7pc8EETLGerWPCktMmwxC6lxSuJzXlHM5tauf3OfXkh4o0l1FVyU2zpkG2ky2ETIa"
    "nwDyiV8aTp4BkmxhgjZJoEjb+s+8gunE+1sunZ6igh/IStAInLm6bkTx961K0rEyw9tGCBgszBS1"
    "WI0NqzyQZIgPoRdZBbxgNAQgoAM=";
const char* const kSignature =
    "LFgS/+HXKr7coFsxsoPCBaf/gUWk3CQDoJakhQt+83gdPo13J9YzDfbMlWkPySABtqD4NJ5cyGahEabksoj8II9K/TBEURKB41KFolznQoBZFx"
    "Ue1Xwa5fwjbDyakFcwf8tvRTzabv+Gr4I8VKsATHxBYOoi2nZhbErr+06voVxU6tS+Qw91K4ZpPpTqx460bFDp2YKcqpE/670fmkmR94hJ4qN4"
    "Cu4d9lATCDjqSp9rXtbPCa+5jrkyfTuQc8Jq5OMBlqfIE8HUOn9NUIWSc71kFe5NT9/NshZ9eDaHtUaWMcbLt2K2pqm6GCiJRGWiUJaXINUkDx"
    "gzew2l63k+bA==";

const QString kAlice = QStringLiteral("0123456789abcdef0123456789abcdef");
const QString kBob = QStringLiteral("fedcba9876543210fedcba9876543210");
const QString kCarol = QStringLiteral("11111111111111111111111111111111");

QJsonObject read(const char* json)
{
    QJsonParseError error;
    const QJsonObject out = QJsonDocument::fromJson(json, &error).object();
    if (error.error != QJsonParseError::NoError)
        qFatal("bad json in the test: %s", qPrintable(error.errorString()));
    return out;
}

People everybody()
{
    People people;
    people.reset(read("{\"friends\":[{\"id\":\"fedcba9876543210fedcba9876543210\",\"name\":\"Bob\",\"friendsSince\":1000,\"state\":\"offline\"}],\"incoming\":[{\""
                          "id\":\"11111111111111111111111111111111\",\"name\":\"Carol\",\"created\":2000}],\"outgoing\":[{\"id\":\"222222222222222222222222222222"
                          "22\",\"name\":\"Dave\",\"created\":3000}],\"blocked\":[],\"imported\":[{\"provider\":\"modrinth\",\"remote\":\"abc\",\"name\":\"erin\"}],\"invit"
                          "es\":[{\"id\":\"i1\",\"from\":\"fedcba9876543210fedcba9876543210\",\"name\":\"Bob\",\"kind\":\"world\",\"expires\":5000,\"game\":{\"name\":\"Sky"
                          "\",\"minecraft\":\"1.21.1\",\"loader\":\"fabric\"}}]}"));
    return people;
}

Candidate here(const char* id, const char* name, const char* minecraft, const char* loader, const char* pack, qint64 played = 0, bool running = false)
{
    Game game;
    game.name = QString::fromLatin1(name);
    game.minecraft = QString::fromLatin1(minecraft);
    game.loader = QString::fromLatin1(loader);
    game.pack = QString::fromLatin1(pack);
    return { QString::fromLatin1(id), game, played, running };
}

// What a game says first, as Minecraft writes it. A number in as few bytes as it needs:
QByteArray mcVarInt(quint32 number)
{
    QByteArray out;
    do {
        const quint32 low = number & 0x7F;
        number >>= 7;
        out.append(static_cast<char>(number != 0 ? low | 0x80 : low));
    } while (number != 0);
    return out;
}
// text with its length in front,
QByteArray mcText(const QByteArray& utf8)
{
    return mcVarInt(static_cast<quint32>(utf8.size())) + utf8;
}
// and a packet with the id 0, which both of the first two have.
QByteArray mcPacket(const QByteArray& body)
{
    return mcVarInt(static_cast<quint32>(body.size() + 1)) + mcVarInt(0) + body;
}
// 1.7 and later. What comes next: 1 a look at the server list, 2 a login, 3 a login after being sent on.
QByteArray mcHandshake(quint32 next, const QByteArray& address = "127.0.0.1")
{
    return mcPacket(mcVarInt(767) + mcText(address) + QByteArray("\x63\xDD", 2) + mcVarInt(next));
}
// The name, and after it the player's id as 1.20.2 and later send it.
QByteArray mcLoginStart(const QByteArray& name)
{
    return mcPacket(mcText(name) + QByteArray(16, '\x11'));
}
// Text as Minecraft before 1.7 writes it: how many, then two bytes each, the high one first.
QByteArray mcString16(const QString& said)
{
    QByteArray out;
    out.append(static_cast<char>(said.size() >> 8));
    out.append(static_cast<char>(said.size() & 0xFF));
    for (const QChar letter : said) {
        out.append(static_cast<char>(letter.unicode() >> 8));
        out.append(static_cast<char>(letter.unicode() & 0xFF));
    }
    return out;
}

// An account with no network behind it: the test says who is signed in, and a few lines stand in for the
// service's kept documents and its statistics.
class FakeAccount : public PortalAccount::Account {
   public:
    struct Call {
        QByteArray verb;
        QString path;
        QJsonObject body;
    };

    explicit FakeAccount(const QString& boxPath) : m_box(boxPath) {}

    bool signedIn() const override { return m_in; }
    QString id() const override { return m_id; }
    const QJsonObject& me() const override { return m_me; }
    bool settled() const override { return m_in; }
    bool revsKnown() const override { return m_revsKnown; }
    const QJsonObject& revs() const override { return m_revs; }
    PortalAccount::AccountStore& box() override { return m_box; }
    void call(QObject* ctx, const QByteArray& verb, const QString& path, const QJsonObject& body, const Callback& then) override
    {
        calls.append(Call{ verb, path, body });
        const PortalAccount::Reply reply = answer(verb, path, body);
        const QPointer<QObject> guard(ctx);
        QTimer::singleShot(0, this, [guard, then, reply] {
            if (guard && then)
                then(reply);
        });
    }

    void signIn(const QString& who, const QJsonObject& said = {})
    {
        m_id = who;
        m_me = said;
        m_in = true;
        if (told)
            m_box.setNote(who, "help:shown", true);
        emit stateChanged();
        emit meChanged();
        emit settledChanged();
    }
    void signOut()
    {
        m_in = false;
        m_me = {};
        emit stateChanged();
    }
    // The account is chosen and the service cannot be reached.
    void offlineAs(const QString& who)
    {
        m_id = who;
        m_in = false;
        m_me = {};
        emit stateChanged();
    }
    // The live line is back, and says where the kept documents stand.
    void says(const QJsonObject& revs)
    {
        m_revs = revs;
        m_revsKnown = true;
        emit settledChanged();
    }
    int count(const QByteArray& verb, const QString& path) const
    {
        return static_cast<int>(std::count_if(calls.begin(), calls.end(), [&](const Call& one) { return one.verb == verb && one.path == path; }));
    }
    QJsonObject keptValues(const QString& account, const QString& key) const { return kept.value(account + "/" + key).second.value("values").toObject(); }

    // What "Help make Portal better" sends has been on the screen for whoever signs in.
    bool told = true;
    QList<Call> calls;
    // The kept documents, by "account/key": the number each stands at, and what it holds.
    QHash<QString, QPair<int, QJsonObject>> kept;
    // Documents this service has never heard of.
    QStringList unknown;
    // How many of the next sends are told that another PC was first.
    int othersFirst = 0;
    // How many of the next calls for a kept document fail, with what status, and the seconds the service says to wait.
    int syncFails = 0;
    int syncStatus = 503;
    int syncRetryAfter = 0;
    QJsonArray plays;
    // Every round of what can wait, as it was sent.
    QList<QJsonObject> bundles;
    // The service takes no change of a choice.
    bool refuse = false;
    // The service says to hold what can wait, until then.
    bool holdLater = false;
    double holdUntil = 0;
    // The service cannot be reached with what can wait.
    bool unreachable = false;
    // What answers a round of what can wait instead of the service.
    std::optional<PortalAccount::Reply> instead;

   private:
    PortalAccount::Reply answer(const QByteArray& verb, const QString& path, const QJsonObject& body)
    {
        PortalAccount::Reply reply;
        if (!m_in)
            return reply;
        if (path.startsWith("/sync/")) {
            const QString slot = m_id + "/" + path.mid(6);
            if (unknown.contains(path.mid(6))) {
                reply.status = 404;
                reply.error = "no_document";
                return reply;
            }
            if (syncFails > 0) {
                --syncFails;
                reply.status = syncStatus;
                reply.retryAfter = syncRetryAfter;
                return reply;
            }
            if (verb == "GET") {
                if (!kept.contains(slot)) {
                    reply.status = 404;
                    return reply;
                }
                reply.body = QJsonObject{ { "rev", kept.value(slot).first }, { "body", kept.value(slot).second } };
            } else {
                QPair<int, QJsonObject> current = kept.value(slot);
                if (othersFirst > 0 || body.value("rev").toInt() != current.first) {
                    if (othersFirst > 0) {
                        --othersFirst;
                        ++current.first;
                        kept.insert(slot, current);
                    }
                    reply.status = 409;
                    reply.body = QJsonObject{ { "current", QJsonObject{ { "rev", current.first }, { "body", current.second } } } };
                    return reply;
                }
                kept.insert(slot, { current.first + 1, body.value("body").toObject() });
                reply.body = QJsonObject{ { "rev", current.first + 1 } };
            }
        } else if (verb == "PATCH" && refuse) {
            reply.status = 503;
            return reply;
        } else if (path == "/me/later") {
            if (unreachable)
                return reply;
            if (instead)
                return *instead;
            if (holdLater) {
                reply.status = 503;
                reply.error = "later";
                reply.body = QJsonObject{ { "error", "later" }, { "until", holdUntil } };
                return reply;
            }
            bundles.append(body);
            for (const auto& one : body.value("plays").toArray())
                plays.append(one);
            // It says something of every section it was sent.
            for (const QString& name : body.keys()) {
                if (name != "clock")
                    reply.body.insert(name, QJsonObject());
            }
        }
        reply.ok = true;
        reply.status = 200;
        return reply;
    }

    PortalAccount::AccountStore m_box;
    QString m_id;
    QJsonObject m_me;
    QJsonObject m_revs;
    bool m_revsKnown = false;
    bool m_in = false;
};

// The launcher's settings as the sync sees them: one set of values for the PC, and every value that moves is reported.
struct FakePc {
    QJsonObject values;
    PortalAccount::AccountSync* sync = nullptr;
    // Fields that are only ever switched off from elsewhere, as Portal does with what others may see.
    QStringList careful;

    PortalAccount::AccountSync::Source source()
    {
        PortalAccount::AccountSync::Source out;
        out.key = "settings";
        out.ofThisPc = true;
        out.read = [this] { return values; };
        out.apply = [this](const QJsonObject& changed) {
            for (auto it = changed.begin(); it != changed.end(); ++it) {
                if (careful.contains(it.key()) && it.value().toBool() && !values.value(it.key()).toBool())
                    continue;
                values.insert(it.key(), it.value());
                sync->touched("settings");
            }
        };
        return out;
    }
    void set(const QString& name, const QJsonValue& value)
    {
        values.insert(name, value);
        sync->touched("settings");
    }
};

// A level.dat as Minecraft writes it, gzipped NBT: { Data: { GameType, hardcore, LevelName } }, and RandomSeed with one.
QByteArray levelDat(int gameType, bool hardcore, qint64 seed = 0)
{
    QByteArray nbt;
    const auto name = [&nbt](const QByteArray& text) {
        nbt.append(static_cast<char>((text.size() >> 8) & 0xff));
        nbt.append(static_cast<char>(text.size() & 0xff));
        nbt.append(text);
    };
    nbt.append(char(10));
    name("");
    nbt.append(char(10));
    name("Data");
    nbt.append(char(3));
    name("GameType");
    for (int shift = 24; shift >= 0; shift -= 8)
        nbt.append(static_cast<char>((gameType >> shift) & 0xff));
    nbt.append(char(1));
    name("hardcore");
    nbt.append(static_cast<char>(hardcore ? 1 : 0));
    nbt.append(char(4));
    name("LastPlayed");
    for (int shift = 56; shift >= 0; shift -= 8)
        nbt.append(static_cast<char>((1709312651000LL >> shift) & 0xff));
    if (seed != 0) {
        nbt.append(char(4));
        name("RandomSeed");
        for (int shift = 56; shift >= 0; shift -= 8)
            nbt.append(static_cast<char>((seed >> shift) & 0xff));
    }
    nbt.append(char(8));
    name("LevelName");
    name("Secret Base");
    nbt.append(char(0));
    nbt.append(char(0));
    QByteArray zipped;
    GZip::zip(nbt, zipped);
    return zipped;
}

// A world in <root>/saves/<world>, with the statistics and advancements of one player and its level.dat.
void writeWorld(const QString& root, const QString& world, const QString& player, const QByteArray& stats, const QByteArray& advancements, const QByteArray& level)
{
    const QDir folder(root + "/saves/" + world);
    QDir().mkpath(folder.filePath("stats"));
    QDir().mkpath(folder.filePath("advancements"));
    const auto put = [](const QString& path, const QByteArray& text) {
        QFile file(path);
        if (file.open(QIODevice::WriteOnly))
            file.write(text);
    };
    put(folder.filePath("stats/" + player + ".json"), stats);
    if (!advancements.isEmpty())
        put(folder.filePath("advancements/" + player + ".json"), advancements);
    if (!level.isEmpty())
        put(folder.filePath("level.dat"), level);
}

// One thing that waits and a clock to turn, for the tests of when a round goes.
struct Rounds {
    explicit Rounds(const QString& box) : account(box), later(&account)
    {
        later.setSpread(0, 0);
        later.setNow([this] { return now; });
        PortalAccount::Later::Section sessions;
        sessions.name = "plays";
        sessions.take = [this](const QString&) { return QJsonValue(plays); };
        // What was sent stops waiting. What was added while it was out stays.
        sessions.done = [this](const QString&, const QJsonValue& sent, const QJsonValue&) {
            for (qsizetype i = 0; i < sent.toArray().size(); ++i)
                plays.removeFirst();
        };
        later.add(sessions);
        // The day's round went an hour ago.
        last = now - kHour;
        account.box().setNote(who, "later:sent", static_cast<double>(last));
        account.signIn(who);
    }
    void ends(const QString& id, bool crashed = false)
    {
        plays.append(QJsonObject{ { "id", id } });
        later.gameEnded(who, crashed);
    }
    void wait(qint64 ms)
    {
        now += ms;
        later.nudge();
    }
    int sent() const { return account.count("POST", "/me/later"); }

    static constexpr qint64 kMinute = 60 * 1000;
    static constexpr qint64 kHour = 60 * kMinute;
    const QString who = QStringLiteral("069a79f444e94726a5befca90e38aaf5");
    qint64 now = 1'800'000'000'000;
    qint64 last = 0;
    QJsonArray plays;
    FakeAccount account;
    PortalAccount::Later later;
};

}  // namespace

// Ordinary strings all through: Qt's moc does not know raw ones.
class PortalAccountTest : public QObject {
    Q_OBJECT

    // Two launchers whose link is up. Gone with the test.
    struct Pair {
        PeerLink* host = nullptr;
        PeerLink* guest = nullptr;
    };
    QList<QPointer<PeerLink>> m_links;
    Pair linked()
    {
        Pair out{ PeerLink::make(PeerLink::Side::Host, {}), PeerLink::make(PeerLink::Side::Friend, {}) };
        m_links << out.host << out.guest;
        connect(out.host, &PeerLink::say, out.guest, &PeerLink::hear);
        connect(out.guest, &PeerLink::say, out.host, &PeerLink::hear);
        QSignalSpy hostUp(out.host, &PeerLink::connected);
        QSignalSpy ready(out.guest, &PeerLink::ready);
        QMetaObject::invokeMethod(out.host, &PeerLink::start, Qt::QueuedConnection);
        QMetaObject::invokeMethod(out.guest, &PeerLink::start, Qt::QueuedConnection);
        return QTest::qWaitFor([&] { return hostUp.size() == 1 && ready.size() == 1; }, 20000) ? out : Pair();
    }
    static void ask(PeerLink* guest)
    {
        QMetaObject::invokeMethod(guest, [guest] { guest->tell({ askMods() }); }, Qt::QueuedConnection);
    }
    static WorldMods oneModWorld()
    {
        WorldMods world;
        world.minecraft = "1.21.1";
        world.loader = "fabric";
        world.loaderVersion = "0.16.10";
        WorldMod mod;
        mod.file = "sodium.jar";
        mod.id = "sodium";
        mod.name = "Sodium";
        mod.version = "0.6.0";
        mod.sha1 = QString(40, QLatin1Char('a'));
        mod.size = 1000;
        world.mods.append(mod);
        return world;
    }

   private slots:
    void cleanup()
    {
        for (const QPointer<PeerLink>& link : std::as_const(m_links)) {
            if (link)
                link->deleteLater();
        }
        m_links.clear();
    }

    void nobodyAskedIsNotNobodyThere()
    {
        People people;
        QVERIFY(!people.loaded());
        people.reset(QJsonObject());
        QVERIFY(people.loaded());
        QVERIFY(people.friends().isEmpty());
        people.clear();
        QVERIFY(!people.loaded());
    }

    // ---- when signing in fails for everyone

    void readsWhoElseItIsDownFor()
    {
        const auto answer = [](const char* accounts, const char* friends, const char* signin) {
            return QStringLiteral(R"({"checked":1,"parts":[{"key":"accounts","state":"%1"},{"key":"friends","state":"%2"},)"
                                  R"({"key":"signin","state":"%3"},{"key":"mods","state":"down"},{"key":"downloads","state":"up"}]})")
                .arg(QLatin1String(accounts), QLatin1String(friends), QLatin1String(signin))
                .toUtf8();
        };
        // Portal's own parts first: when Portal is down, that is what stops friends, whatever Microsoft does.
        QCOMPARE(Service::downIn(answer("up", "down", "up")), QStringLiteral("portal"));
        QCOMPARE(Service::downIn(answer("down", "up", "down")), QStringLiteral("portal"));
        QCOMPARE(Service::downIn(answer("up", "up", "down")), QStringLiteral("minecraft"));
        // Slow is still answering, and Modrinth being down does not stop signing in to Portal.
        QCOMPARE(Service::downIn(answer("slow", "slow", "slow")), QString());
        QCOMPARE(Service::downIn(answer("up", "up", "up")), QString());
        // Anything else is read as nothing known: the words stay as they were.
        QCOMPARE(Service::downIn("<html>502 Bad Gateway</html>"), QString());
        QCOMPARE(Service::downIn({}), QString());
        QCOMPARE(Service::downIn(R"({"parts":"down"})"), QString());
    }

    // ---- proving who it is

    void signsLikeAnybodyElse()
    {
        const QByteArray text = signInText(QStringLiteral("api.portallauncher.com"), QStringLiteral("challenge"), kAlice);
        QCOMPARE(text, QByteArray("Portal Launcher sign-in\napi.portallauncher.com\nchallenge\n0123456789abcdef0123456789abcdef"));
        if (!canSign())
            QSKIP("built without OpenSSL");
        QCOMPARE(sign(QByteArray::fromBase64(kKey), text).toBase64(), QByteArray(kSignature));
        QVERIFY(sign("not a key", text).isEmpty());
        QVERIFY(sign({}, text).isEmpty());
    }

    void readsMojangsTimesWithoutRounding()
    {
        QCOMPARE(exactMilliseconds(QStringLiteral("1970-01-01T00:00:01Z")), 1000);
        QCOMPARE(exactMilliseconds(QStringLiteral("1970-01-01T00:00:01.5Z")), 1500);
        QCOMPARE(exactMilliseconds(QStringLiteral("1970-01-01T00:00:01.999999999Z")), 1999);
        QCOMPARE(exactMilliseconds(QStringLiteral("1970-01-01T00:00:01.068191700Z")), 1068);
        QCOMPARE(exactMilliseconds(QStringLiteral("yesterday")), 0);
        QCOMPARE(exactMilliseconds(QStringLiteral("1970-13-01T00:00:01Z")), 0);
        QCOMPARE(exactMilliseconds(QStringLiteral("1970-01-01T25:00:01Z")), 0);
        // Half past two on the nights the clocks skip that hour in Europe, in America and in Australia. These
        // are times in UTC, where no hour is skipped; this bites on a PC whose own time is one of those.
        QCOMPARE(exactMilliseconds(QStringLiteral("2026-03-29T02:30:00Z")), Q_INT64_C(1774751400000));
        QCOMPARE(exactMilliseconds(QStringLiteral("2026-03-08T02:30:00Z")), Q_INT64_C(1772937000000));
        QCOMPARE(exactMilliseconds(QStringLiteral("2026-10-04T02:30:00.250Z")), Q_INT64_C(1791081000250));
    }

    void readsACertificate()
    {
        const QJsonObject keys{ { "privateKey", "-----BEGIN RSA PRIVATE KEY-----\nAAEC\nAwQF\n-----END RSA PRIVATE KEY-----\n" },
                                { "publicKey", "-----BEGIN RSA PUBLIC KEY-----\nBgcI\n-----END RSA PUBLIC KEY-----\n" } };
        QJsonObject answer{ { "keyPair", keys }, { "expiresAt", "2026-12-17T05:29:15.068191700Z" }, { "publicKeySignatureV2", "c2ln" } };
        const auto certificate = readCertificate(answer);
        QVERIFY(certificate.has_value());
        QCOMPARE(certificate->privateKey, QByteArray("\0\1\2\3\4\5", 6));
        QCOMPARE(certificate->publicKey, QStringLiteral("BgcI"));
        QCOMPARE(certificate->expires % 1000, 68);
        answer.remove("publicKeySignatureV2");
        QVERIFY(!readCertificate(answer).has_value());
    }

    void keepsTokensApart()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-account.json");
        AccountStore box(path);
        box.setToken(kAlice, QStringLiteral("alice-token"));
        box.setToken(kBob, QStringLiteral("bob-token"));
        AccountStore again(path);
        QCOMPARE(again.token(kAlice), QStringLiteral("alice-token"));
        QCOMPARE(again.token(kBob), QStringLiteral("bob-token"));
        again.setToken(kAlice, {});
        AccountStore third(path);
        QVERIFY(third.token(kAlice).isEmpty());
        QCOMPARE(third.token(kBob), QStringLiteral("bob-token"));
#ifdef Q_OS_WIN
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY2(!file.readAll().contains("bob-token"), "the token is readable in the file");
#endif
    }

    // A damaged file is copied aside before it is written over.
    void aDamagedFileIsKept()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-account.json");
        const QByteArray damaged = "{\"half\":{\"token\":\"abc";
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(damaged) == damaged.size());
        file.close();
        AccountStore box(path);
        box.setToken(kAlice, QStringLiteral("alice-token"));
        QCOMPARE(AccountStore(path).token(kAlice), QStringLiteral("alice-token"));
        QByteArrayList others;
        for (const QFileInfo& one : QDir(dir.path()).entryInfoList(QDir::Files)) {
            QFile other(one.filePath());
            QVERIFY(other.open(QIODevice::ReadOnly));
            others.append(other.readAll());
        }
        QVERIFY(others.contains(damaged));
    }

    // Signing out leaves nothing behind: not in the file, and not in a copy that was once set aside of it.
    void signingOutLeavesNothingBehind()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-account.json");
        AccountStore box(path);
        box.setToken(kAlice, QStringLiteral("alice-token"));
        box.setNote(kAlice, QStringLiteral("known"), true);
        box.setToken(kBob, QStringLiteral("bob-token"));
        QVERIFY(QFile::copy(path, path + ".bad"));
        QFile torn(path + ".20260101-120000.bad");
        QVERIFY(torn.open(QIODevice::WriteOnly) && torn.write("{\"half\":{\"token\":\"abc") > 0);
        torn.close();
        const QJsonObject notes = box.notes(kAlice);
        QCOMPARE(notes.keys(), QStringList{ "known" });
        box.forget(kAlice);
        QCOMPARE(box.accounts(), QStringList{ kBob });
        QCOMPARE(AccountStore(path).accounts(), QStringList{ kBob });
        QCOMPARE(AccountStore(path + ".bad").accounts(), QStringList{ kBob });
        QCOMPARE(AccountStore(path + ".bad").token(kBob), QStringLiteral("bob-token"));
        QVERIFY(!torn.exists());
        // Undo gives the notes back; proving who it is starts over.
        box.giveBack(kAlice, notes);
        QVERIFY(box.note(kAlice, QStringLiteral("known")).toBool());
        QVERIFY(box.token(kAlice).isEmpty());
        // Portal switched off: everybody's sign-in goes, and what was noted stays.
        box.setToken(kAlice, QStringLiteral("alice-again"));
        QStringList tokens = box.takeTokens();
        tokens.sort();
        QCOMPARE(tokens, (QStringList{ "alice-again", "bob-token" }));
        const AccountStore again(path);
        QVERIFY(again.token(kAlice).isEmpty() && again.token(kBob).isEmpty());
        QVERIFY(again.note(kAlice, QStringLiteral("known")).toBool());
        QVERIFY(AccountStore(path + ".bad").token(kBob).isEmpty());
    }

    // What is noted about the PC is no account that left, so it is never cleared out as one.
    void thePcIsNoStranger()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-account.json");
        const QStringList ofThePc{ "pc", "this-pc" };
        AccountStore box(path);
        for (const QString& one : ofThePc)
            box.setNote(one, QStringLiteral("said"), true);
        box.setNote(kAlice, QStringLiteral("known"), true);
        box.setNote(kBob, QStringLiteral("known"), true);
        // Bob's account isn't on this PC any more.
        QCOMPARE(box.strangers({ kAlice }), QStringList{ kBob });
        for (const QString& one : box.strangers({ kAlice }))
            box.forget(one);
        box.flush();
        const AccountStore read(path);
        for (const QString& one : ofThePc)
            QVERIFY2(read.note(one, QStringLiteral("said")).toBool(), qPrintable(one));
        QVERIFY(read.note(kAlice, QStringLiteral("known")).toBool());
        QVERIFY(read.note(kBob, QStringLiteral("known")).isUndefined());
    }

    // One that cannot be read for a moment is not taken for an empty one: what was in it is there afterwards.
    void aFileThatCannotBeReadIsNotWrittenOver()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-account.json");
        {
            AccountStore box(path);
            box.setToken(kAlice, QStringLiteral("alice-token"));
            box.setToken(kBob, QStringLiteral("bob-token"));
        }
#ifdef Q_OS_WIN
        const HANDLE held = CreateFileW(reinterpret_cast<const wchar_t*>(path.utf16()), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(held != INVALID_HANDLE_VALUE);
#else
        const auto before = QFile::permissions(path);
        QVERIFY(QFile::setPermissions(path, {}));
        if (QFile(path).open(QIODevice::ReadOnly))
            QSKIP("nothing is out of reach for this user");
#endif
        AccountStore box(path);
        QVERIFY(box.token(kAlice).isEmpty());
        box.setToken(kBob, {});
#ifdef Q_OS_WIN
        CloseHandle(held);
#else
        QVERIFY(QFile::setPermissions(path, before));
#endif
        box.setNote(kBob, QStringLiteral("asked"), true);
        box.flush();
        const AccountStore again(path);
        QCOMPARE(again.token(kAlice), QStringLiteral("alice-token"));
        QVERIFY(again.token(kBob).isEmpty());
        QCOMPARE(again.note(kBob, QStringLiteral("asked")), QJsonValue(true));
        QCOMPARE(box.token(kAlice), QStringLiteral("alice-token"));
    }

    // ---- people

    void followsTheLine()
    {
        People people = everybody();
        QCOMPARE(people.friends().size(), 1);
        QCOMPARE(people.nameOf(kCarol), QStringLiteral("Carol"));

        // Bob starts to play, in a world that can be asked for
        QCOMPARE(people.apply(read("{\"t\":\"presence\",\"id\":\"fedcba9876543210fedcba9876543210\",\"state\":\"playing\",\"since\":7,\"join\":\"ask\",\"game\":{\"name\":\"Sky\",\"m"
                          "inecraft\":\"1.21.1\",\"loader\":\"fabric\"}}")),
                 People::Change::Presence);
        const Person* bob = people.find(kBob);
        QVERIFY(bob);
        QCOMPARE(bob->state, Person::State::Playing);
        QCOMPARE(bob->join, Person::Join::Ask);
        QCOMPARE(bob->game.name, QStringLiteral("Sky"));
        // the same again is no change
        QCOMPARE(people.apply(read("{\"t\":\"presence\",\"id\":\"fedcba9876543210fedcba9876543210\",\"state\":\"playing\",\"since\":7,\"join\":\"ask\",\"game\":{\"name\":\"Sky\",\"m"
                          "inecraft\":\"1.21.1\",\"loader\":\"fabric\"}}")),
                 People::Change::None);
        // somebody who is not a friend stays unknown
        QCOMPARE(people.apply(read("{\"t\":\"presence\",\"id\":\"11111111111111111111111111111111\",\"state\":\"playing\"}")), People::Change::None);

        // Carol's request is accepted
        QCOMPARE(people.apply(read("{\"t\":\"friend\",\"id\":\"11111111111111111111111111111111\",\"name\":\"Carol\",\"friendsSince\":9,\"state\":\"open\"}")),
                 People::Change::List);
        QVERIFY(people.incoming().isEmpty());
        QCOMPARE(people.friends().size(), 2);

        // the line drops: nobody is called online
        people.lineLost();
        for (const Person& person : people.friends())
            QCOMPARE(person.state, Person::State::Offline);

        // Bob goes, and what he sent goes with him
        QCOMPARE(people.invites(4000).size(), 1);
        QCOMPARE(people.apply(read("{\"t\":\"friend.gone\",\"id\":\"fedcba9876543210fedcba9876543210\"}")), People::Change::List);
        QVERIFY(people.invites(4000).isEmpty());
        QCOMPARE(people.apply(read("{\"t\":\"friend.gone\",\"id\":\"fedcba9876543210fedcba9876543210\"}")), People::Change::None);
    }

    // Past two hundred requests the service sends the rest a page at a time.
    void readsFurtherRequests()
    {
        People people = everybody();
        const qsizetype had = people.incoming().size();
        const QJsonArray page = QJsonDocument::fromJson("[{\"id\":\"00000000000000000000000000000abc\",\"name\":\"Late\",\"created\":3},{\"id\":\"\",\"name\":\"Nobody\"}]").array();
        QVERIFY(people.more(page));
        QCOMPARE(people.incoming().size(), had + 1);
        QCOMPARE(people.nameOf(QStringLiteral("00000000000000000000000000000abc")), QStringLiteral("Late"));
        // the same page again changes nothing
        QVERIFY(!people.more(page));
        QCOMPARE(people.incoming().size(), had + 1);
    }

    void invitesRunOutAndCanBeTakenBack()
    {
        People people = everybody();
        QCOMPARE(people.invites(4999).size(), 1);
        QVERIFY(people.invites(5000).isEmpty());
        QCOMPARE(people.apply(read("{\"t\":\"invite.gone\",\"id\":\"i1\"}")), People::Change::List);
        QVERIFY(people.invites(0).isEmpty());
    }

    // Declined or taken back on another PC of the same account: it goes here too, whichever of the two asked.
    void requestsThatAreOverGo()
    {
        People people;
        people.reset({ { "incoming", QJsonArray{ QJsonObject{ { "id", kBob }, { "name", "Bob" } } } },
                       { "outgoing", QJsonArray{ QJsonObject{ { "id", kAlice }, { "name", "Alice" } } } } });
        QCOMPARE(people.apply({ { "t", "request.gone" }, { "id", kAlice } }), People::Change::List);
        QVERIFY(people.outgoing().isEmpty());
        QCOMPARE(people.incoming().size(), 1);
        QCOMPARE(people.apply({ { "t", "request.gone" }, { "id", kBob } }), People::Change::List);
        QVERIFY(people.incoming().isEmpty());
        QCOMPARE(people.apply({ { "t", "request.gone" }, { "id", kBob } }), People::Change::None);
    }

    // The service's times are its own: on a PC whose clock is two hours wrong an invite still stands as long as it says.
    void timesOfTheServiceCountOnAWrongClock()
    {
        constexpr qint64 hour = 60 * 60 * 1000;
        const qint64 here = 100 * hour;
        QCOMPARE(People::aheadOf(here + 2 * hour + 900, here), 2 * hour);
        QCOMPARE(People::aheadOf(here - 2 * hour - 900, here), -2 * hour);
        QCOMPARE(People::aheadOf(here + 2500, here), qint64(0));
        QCOMPARE(People::aheadOf(0, here), qint64(0));
        // ten minutes passed, on a clock left alone and on one set right meanwhile
        QVERIFY(!People::clockMoved(here, here + hour / 6 + 900, hour / 6));
        QVERIFY(People::clockMoved(here, here + 2 * hour + hour / 6, hour / 6));
        QVERIFY(People::clockMoved(here, here - 2 * hour + hour / 6, hour / 6));

        for (const qint64 ahead : { 2 * hour, -2 * hour }) {
            const double theirs = static_cast<double>(here + ahead);
            const QJsonObject invite{ { "id", "w1" }, { "from", kBob }, { "name", "Bob" }, { "kind", "world" }, { "expires", theirs + hour / 2 } };
            People people;
            people.setAhead(People::aheadOf(here + ahead, here));
            people.reset({ { "friends", QJsonArray{ QJsonObject{ { "id", kBob }, { "name", "Bob" }, { "state", "playing" }, { "since", theirs } } } },
                           { "incoming", QJsonArray{ QJsonObject{ { "id", kCarol }, { "name", "Carol" }, { "created", theirs - hour } } } },
                           { "invites", QJsonArray{ invite } } });
            QCOMPARE(people.incoming().first().created, here - hour);
            QCOMPARE(people.find(kBob)->since, here);
            QCOMPARE(people.invites(here).size(), 1);
            QCOMPARE(people.invites(here).first().expires, here + hour / 2);
            QCOMPARE(people.invites(here + hour).size(), 0);
            people.apply({ { "t", "presence" }, { "id", kBob }, { "state", "playing" }, { "since", theirs + 1000 } });
            QCOMPARE(people.find(kBob)->since, here + 1000);
            // the clock is set right, and the list is read again
            people.setAhead(People::aheadOf(here + ahead, here + ahead));
            people.reset({ { "friends", QJsonArray{ QJsonObject{ { "id", kBob }, { "name", "Bob" }, { "state", "playing" }, { "since", theirs } } } },
                           { "invites", QJsonArray{ invite } } });
            QCOMPARE(people.find(kBob)->since, here + ahead);
            QCOMPARE(people.invites(here + ahead).size(), 1);
        }
    }

    // An invite to a pack and one to a world are two things; the same one again is not. With a service that keeps only
    // the last invite of a friend the others are gone there, so they are gone here.
    void invitesToTwoThingsStandBesideEachOther()
    {
        const auto invite = [](const char* id, const char* kind, const char* name) {
            return QJsonObject{ { "t", "invite" }, { "id", id }, { "from", kBob }, { "name", "Bob" }, { "kind", kind }, { "expires", 5000 },
                                { "game", QJsonObject{ { "name", name }, { "minecraft", "1.21.1" } } } };
        };
        const auto standing = [](const People& people) {
            QStringList out;
            for (const auto& one : people.invites(0))
                out.append(one.id);
            out.sort();
            return out;
        };
        People people;
        people.apply({ { "t", "hello" }, { "eachInvite", true }, { "friends", QJsonArray{ QJsonObject{ { "id", kBob }, { "name", "Bob" } } } } });
        people.apply(invite("p1", "pack", "Sky"));
        people.apply(invite("w1", "world", "Sky"));
        people.apply(invite("p2", "pack", "Sea"));
        QCOMPARE(standing(people), (QStringList{ "p1", "p2", "w1" }));
        people.apply(invite("p3", "pack", "Sky"));
        people.apply(invite("w2", "world", "Other"));
        QCOMPARE(standing(people), (QStringList{ "p2", "p3", "w2" }));
        // and after the list was asked for again
        people.reset({});
        people.apply(invite("p1", "pack", "Sky"));
        people.apply(invite("w1", "world", "Sky"));
        QCOMPARE(standing(people), (QStringList{ "p1", "w1" }));

        people.apply({ { "t", "hello" } });
        people.apply(invite("p1", "pack", "Sky"));
        people.apply(invite("w1", "world", "Sky"));
        QCOMPARE(standing(people), QStringList{ "w1" });
    }

    void theFriendsPageReadsThem()
    {
        const auto entries = PortalSocial::parseFriendList(friendListJson(everybody(), kAlice), kAlice);
        QCOMPARE(entries.size(), 3);
        QCOMPARE(entries.at(0).userId, kBob);
        QVERIFY(entries.at(0).accepted);
        QCOMPARE(entries.at(1).userId, kCarol);
        QVERIFY(!entries.at(1).accepted && entries.at(1).incoming);
        QCOMPARE(entries.at(1).sentAt, 2000);
        QVERIFY(!entries.at(2).accepted && !entries.at(2).incoming);
        // Who the service still wants a yes for is told on, and saying nothing about it means none is needed.
        QVERIFY(entries.at(0).confirmed);
        People one;
        one.reset({ { "friends", QJsonArray{ QJsonObject{ { "id", kBob }, { "name", "Bob" }, { "confirmed", false } } } } });
        const auto unsure = PortalSocial::parseFriendList(friendListJson(one, kAlice), kAlice);
        QCOMPARE(unsure.size(), 1);
        QVERIFY(!unsure.at(0).confirmed);
    }

    // ---- which instance joins

    void findsTheSamePack()
    {
        Game wanted = here("", "Sky", "1.21.1", "fabric", "modrinth:aaa:v2").game;
        const QList<Candidate> list{ here("other", "Other", "1.21.1", "fabric", "", 900), here("old", "Sky", "1.21.1", "fabric", "modrinth:aaa:v1", 800),
                                     here("same", "Sky 2", "1.21.1", "fabric", "modrinth:aaa:v2", 1), here("wrong", "Sky", "1.20.1", "fabric", "modrinth:aaa:v2", 999) };
        const Match match = matchInstance(wanted, list);
        QCOMPARE(match.id, QStringLiteral("same"));
        QCOMPARE(match.fit, Match::Fit::Pack);
        QVERIFY(match.sure);
    }

    void asksBeforeItGuesses()
    {
        const Game modded = here("", "My mods", "1.21.1", "fabric", "").game;
        const Match loader = matchInstance(modded, { here("a", "Something", "1.21.1", "quilt", ""), here("b", "Vanilla", "1.21.1", "", "", 50) });
        QCOMPARE(loader.id, QStringLiteral("a"));
        QCOMPARE(loader.fit, Match::Fit::Loader);
        QVERIFY2(!loader.sure, "other mods than the friend's");
        QVERIFY(matchInstance(modded, { here("a", " my MODS ", "1.21.1", "fabric", "") }).sure);

        const Game vanilla = here("", "1.21.1", "1.21.1", "", "").game;
        QVERIFY(matchInstance(vanilla, { here("a", "Anything", "1.21.1", "", "") }).sure);
        QVERIFY(!matchInstance(vanilla, { here("a", "Modded", "1.21.1", "forge", "") }).sure);

        QCOMPARE(matchInstance(vanilla, { here("a", "Old", "1.21", "", "") }).fit, Match::Fit::None);
        QVERIFY(matchInstance(Game(), { here("a", "Old", "", "", "") }).id.isEmpty());
    }

    // ---- who comes into the world here

    static People listOf(const QStringList& ids, const QJsonArray& outgoing = {})
    {
        QJsonArray friends;
        for (const QString& id : ids)
            friends.append(QJsonObject{ { "id", id }, { "name", id }, { "state", "offline" } });
        People out;
        out.reset({ { "friends", friends }, { "outgoing", outgoing } });
        return out;
    }

    // Asked of a copy, so that asking changes nothing.
    static bool inBy(WorldDoor door, const QString& id, const QString& audience)
    {
        door.setAudience(audience);
        return door.straightIn(id);
    }
    static QString toldBy(WorldDoor door, const QString& audience, const People& people)
    {
        door.setAudience(audience);
        return door.told(people);
    }

    // Everybody who was on the list when this began to be kept is known; who comes onto it later is not, until the
    // person at this PC adds them, accepts them or lets them in.
    void aDoorNobodySpokeToIsShut()
    {
        WorldDoor door = WorldDoor::read(QJsonObject(), People());
        door.newWorld();
        door.meet("ann");
        door.welcome("ann");
        QVERIFY(!door.straightIn("ann"));
        QCOMPARE(door.told(listOf({ "ann" })), QString("off"));
        door.setAudience("somebody");
        QVERIFY(!door.straightIn("ann"));
    }

    // Setting it to nobody takes back what was said before, and setting it back does not give it again.
    void nobodyTakesEveryYesBack()
    {
        WorldDoor door = WorldDoor::read(QJsonObject(), People());
        door.newWorld();
        door.welcome("ann");
        door.sendAway("bob");
        QVERIFY(inBy(door, "ann", "ask"));
        // Nobody, and then open again: the yes from before does not count any more.
        door.setAudience("off");
        QVERIFY(!door.straightIn("ann"));
        QVERIFY(!inBy(door, "ann", "ask"));
        // somebody the person knows comes in again with "friends", and who was sent away still asks
        door.meet("ann");
        door.meet("bob");
        QVERIFY(inBy(door, "ann", "friends"));
        QVERIFY(!inBy(door, "bob", "friends"));
    }

    void aFriendNobodyAddedHereAsksFirst()
    {
        WorldDoor door = WorldDoor::read(QJsonValue(), listOf({ "ann", "bob" }));
        QVERIFY(inBy(door, "ann", "friends"));
        QCOMPARE(toldBy(door, "friends", listOf({ "ann", "bob" })), QString("friends"));
        // kept, and read again: the list has grown by somebody this PC knows nothing of
        door = WorldDoor::read(door.json(), listOf({ "ann", "bob", "cat" }));
        QVERIFY(inBy(door, "bob", "friends"));
        QVERIFY(!inBy(door, "cat", "friends"));
        // so the service lets everybody ask, or she could not
        QCOMPARE(toldBy(door, "friends", listOf({ "ann", "bob", "cat" })), QString("ask"));
        door.meet("cat");
        QVERIFY(inBy(door, "cat", "friends"));
        QCOMPARE(toldBy(door, "friends", listOf({ "ann", "bob", "cat" })), QString("friends"));
        // taken off the list here, and on it again
        door.forget("cat");
        QVERIFY(!inBy(door, "cat", "friends"));
        // a first sign-in on this PC knows nobody
        QVERIFY(!inBy(WorldDoor::read(QJsonObject(), listOf({ "ann" })), "ann", "friends"));
        // and the other two audiences are what they were
        QVERIFY(!inBy(door, "ann", "ask"));
        QVERIFY(!inBy(door, "ann", "off"));
        QCOMPARE(toldBy(door, "off", listOf({ "dan" })), QString("off"));
        QCOMPARE(toldBy(door, "ask", listOf({ "ann" })), QString("ask"));
    }

    // With nothing kept, the list speaks: a friend the service says nobody confirmed in a launcher still asks, and one
    // it says nothing about (as before it kept this) is known.
    void aLostNoteDoesNotMakeEverybodyKnown()
    {
        People list;
        list.reset({ { "friends", QJsonArray{ QJsonObject{ { "id", "ann" }, { "name", "ann" }, { "confirmed", true } },
                                              QJsonObject{ { "id", "bob" }, { "name", "bob" }, { "confirmed", false } },
                                              QJsonObject{ { "id", "cat" }, { "name", "cat" } } } } });
        const WorldDoor door = WorldDoor::read(QJsonValue(), list);
        QVERIFY(inBy(door, "ann", "friends"));
        QVERIFY(!inBy(door, "bob", "friends"));
        QVERIFY(inBy(door, "cat", "friends"));
        QCOMPARE(toldBy(door, "friends", list), QString("ask"));
    }

    // Unfriended on another PC, on the website or by the friend: whoever is on the list again later is somebody new here.
    void whoLeftTheListIsNobodyWeKnow()
    {
        WorldDoor door = WorldDoor::read(QJsonValue(), listOf({ "ann", "bob" }));
        QVERIFY(!door.follow(listOf({ "ann", "bob" })));
        door.newWorld();
        door.welcome("bob");
        // A list that has not come yet, or was put away with the sign-in, says nothing about anybody.
        QVERIFY(!door.follow(People()));
        QVERIFY(inBy(door, "bob", "ask"));
        QVERIFY(door.follow(listOf({ "ann" })));
        QVERIFY(!inBy(door, "bob", "ask"));
        QVERIFY(!door.follow(listOf({ "ann", "bob" })));
        QVERIFY(!inBy(door, "bob", "friends"));
        QVERIFY(inBy(door, "ann", "friends"));
        // Somebody added here who has not answered yet is not gone, also after the launcher was closed.
        door.meet("cat");
        QVERIFY(!door.follow(listOf({ "ann" })));
        door = WorldDoor::read(door.json(), People());
        door.follow(listOf({ "ann" }));
        QVERIFY(door.follow(listOf({ "ann", "cat" })));
        QVERIFY(inBy(door, "cat", "friends"));
        QVERIFY(door.follow(listOf({ "ann" })));
        QVERIFY(!inBy(door, "cat", "friends"));
    }

    // Known at this PC is not enough while the service says that no launcher of theirs ever said yes.
    void aFriendWithoutAYesOfTheirOwnAsks()
    {
        People list;
        list.reset({ { "friends", QJsonArray{ QJsonObject{ { "id", "ann" }, { "name", "ann" }, { "confirmed", false } } } } });
        WorldDoor door = WorldDoor::read(QJsonObject(), People());
        door.meet("ann");
        door.follow(list);
        QVERIFY(!inBy(door, "ann", "friends"));
        door.setAudience("friends");
        door.welcome("ann");
        QVERIFY(door.straightIn("ann"));
        door.newWorld();
        QVERIFY(!door.straightIn("ann"));
        door.follow(listOf({ "ann" }));
        QVERIFY(door.straightIn("ann"));
    }

    // "These friends": who was picked for this world comes in, and nobody else can even ask.
    void aListLetsInWhoIsOnItAndNobodyElse()
    {
        const People list = listOf({ "ann", "bob", "cat" });
        WorldDoor door = WorldDoor::read(QJsonObject(), People());
        door.meet("bob");
        door.newWorld();
        door.setAudience("list", { "ann", "dan" });
        QVERIFY(door.straightIn("ann"));
        // known at this PC says nothing about this world
        QVERIFY(!door.straightIn("bob"));
        QCOMPARE(door.told(list), QString("list"));
        // and somebody picked who is no friend any more is not named to the service
        QCOMPARE(door.toldList(list), QStringList({ "ann" }));
        // an invite is a yes to them in particular, being sent away takes the place on the list back for this evening
        door.welcome("cat");
        door.sendAway("ann");
        QCOMPARE(door.toldList(list), QStringList({ "cat" }));
        // that invite taken back before they came
        door.unwelcome("cat");
        QCOMPARE(door.toldList(list), QStringList());
        // the people of a list are gone with it
        door.setAudience("ask", { "bob" });
        QVERIFY(!door.straightIn("bob"));
        QCOMPARE(door.toldList(list), QStringList());
        // a list with nobody on it lets nobody in
        door.newWorld();
        door.setAudience("list");
        QVERIFY(!door.straightIn("ann") && !door.straightIn("bob") && !door.straightIn("cat"));
        // one that friends keep going together stays theirs, whatever was picked
        door.setAudience("list", { "ann", "bob" });
        door.setOnly(QSet<QString>{ "bob" });
        QCOMPARE(door.toldList(list), QStringList({ "bob" }));
    }

    // Keeping a world going together is asked after the second evening, on that evening, and once for a world.
    void aSecondEveningIsAskedAboutOnce()
    {
        using PortalAccount::WorldKey;
        using PortalAccount::WorldNights;
        // after midnight is still the evening before
        QCOMPARE(WorldNights::evening(QDateTime(QDate(2026, 5, 2), QTime(1, 30))), QString("2026-05-01"));
        QCOMPARE(WorldNights::evening(QDateTime(QDate(2026, 5, 2), QTime(20, 0))), QString("2026-05-02"));

        const WorldKey world{ "inst", "Riverside", 1000, {} };
        WorldNights nights;
        QVERIFY(!nights.note(world, "Riverside", {}, "2026-05-01"));
        QVERIFY(nights.note(world, "Riverside", { "anna" }, "2026-05-01"));
        QVERIFY(nights.note(world, "Riverside", { "anna" }, "2026-05-01"));
        QVERIFY(!nights.offer("2026-05-01").has_value());
        QVERIFY(nights.note(world, "Riverside", { "ben" }, "2026-05-04"));
        const auto kept = nights.json();
        QVERIFY(kept.has_value());
        WorldNights later = WorldNights::read(*kept);
        const auto offer = later.offer("2026-05-04");
        QVERIFY(offer.has_value());
        QCOMPARE(offer->people, QStringList{ "ben" });
        QCOMPARE(offer->world, world);
        // the next day is too late, and a third evening doesn't bring it back
        QVERIFY(!later.offer("2026-05-05").has_value());
        QVERIFY(!later.note(world, "Riverside", { "ben" }, "2026-05-05"));
        later.done(world);
        QVERIFY(!later.offer("2026-05-04").has_value());
        QVERIFY(!later.note(world, "Riverside", { "ben" }, "2026-05-04"));
        // another world under the same name is another world, and one that is shared already needs no question
        QVERIFY(later.note({ "inst", "Riverside", 2000, {} }, "Riverside", { "ben" }, "2026-05-06"));
        QVERIFY(!later.offer("2026-05-06").has_value());
        QVERIFY(!later.note({ "inst", "Riverside", 1000, "shared" }, "Riverside", { "ben" }, "2026-05-06"));
    }

    void everyWorldHasItsOwnGuests()
    {
        const WorldKey home{ "pack", "Home", 1000, {} };
        const WorldKey away{ "pack", "Away", 2000, {} };
        GuestLists lists = GuestLists::read(QJsonValue());
        QVERIFY(lists.empty());
        QVERIFY(!lists.of(home));
        lists.choose(home, { "list", { "ann", "bob" } }, 1);
        lists.choose(away, { "friends", {} }, 2);
        lists = GuestLists::read(*lists.json());
        QCOMPARE(lists.of(home)->who, QString("list"));
        QCOMPARE(lists.of(home)->people, QSet<QString>({ "ann", "bob" }));
        QCOMPARE(lists.of(away)->who, QString("friends"));
        // the same folder name in another instance, or made anew after the old one was deleted, is another world
        QVERIFY(!lists.of({ "other", "Home", 1000, {} }));
        QVERIFY(!lists.of({ "pack", "Home", 5000, {} }));
        QVERIFY(!lists.of({ "pack", {}, 0, {} }));
        // no friend any more
        QVERIFY(lists.keepOnly([](const QString& id) { return id != "bob"; }));
        QCOMPARE(lists.of(home)->people, QSet<QString>({ "ann" }));
        QVERIFY(!lists.keepOnly([](const QString& id) { return id != "bob"; }));
        // nonsense is not taken for a yes
        lists.choose(home, { "everybody", { "ann" } }, 3);
        QCOMPARE(lists.of(home)->who, QString("list"));
        QVERIFY(!GuestLists::read(QJsonObject{ { "version", 1 }, { "worlds", QJsonObject{ { "pack/Home", QJsonObject{ { "who", "all" }, { "born", 1000 } } } } } }).of(home));
        // what a newer Portal wrote is neither read nor written over
        const GuestLists newer = GuestLists::read(QJsonObject{ { "version", 2 }, { "worlds", QJsonObject{ { "pack/Home", QJsonObject{ { "who", "friends" }, { "born", 1000 } } } } } });
        QVERIFY(!newer.of(home));
        QVERIFY(!newer.json());
        lists.clear();
        QVERIFY(lists.empty());
    }

    void aWorldNobodyChoseForNeverStartsWide()
    {
        const WorldKey home{ "pack", "Home", 1000, {} };
        const WorldKey together{ "pack", {}, 0, "w1" };
        const GuestLists::Choice wide{ "friends", {} };
        const auto who = [](const QString& account, const WorldKey& world, const std::optional<GuestLists::Choice>& choice) { return GuestLists::inForce(account, world, choice).who; };
        QCOMPARE(who("off", home, std::nullopt), QString("off"));
        QCOMPARE(who("ask", home, std::nullopt), QString("ask"));
        QCOMPARE(who("friends", home, std::nullopt), QString("ask"));
        QCOMPARE(who("nonsense", home, std::nullopt), QString("off"));
        // chosen for this one
        QCOMPARE(who("ask", home, wide), QString("friends"));
        QCOMPARE(who("friends", home, GuestLists::Choice{ "off", {} }), QString("off"));
        // not told apart yet: never more than a question, whatever was chosen
        QCOMPARE(who("friends", WorldKey(), wide), QString("ask"));
        QCOMPARE(who("off", WorldKey(), wide), QString("off"));
        // the people of a shared one were chosen already
        QCOMPARE(who("friends", together, std::nullopt), QString("friends"));
        QCOMPARE(who("ask", together, std::nullopt), QString("ask"));
    }

    void somebodyAddedByNameIsKnownOnceTheListSaysWho()
    {
        WorldDoor door = WorldDoor::read(QJsonObject(), People());
        door.asked(" Dan ");
        door = WorldDoor::read(door.json(), People());
        const People waiting = listOf({ "eve" }, { QJsonObject{ { "id", "d1" }, { "name", "dan" }, { "created", 1 } } });
        QVERIFY(door.recognise(waiting));
        QVERIFY(!door.recognise(waiting));
        QVERIFY(inBy(door, "d1", "friends"));
        QVERIFY(!inBy(door, "eve", "friends"));
    }

    void sentAwayLastsUntilTheWorldIsLeft()
    {
        const People list = listOf({ "ann", "bob" });
        WorldDoor door = WorldDoor::read(QJsonValue(), list);
        door.sendAway("ann");
        QVERIFY(!inBy(door, "ann", "friends"));
        QVERIFY(inBy(door, "bob", "friends"));
        QCOMPARE(toldBy(door, "friends", list), QString("ask"));
        // asked in again, or let in when they ask
        door.welcome("ann");
        QVERIFY(inBy(door, "ann", "friends"));
        QVERIFY(inBy(door, "ann", "ask"));
        door.sendAway("ann");
        QVERIFY(!inBy(door, "ann", "ask"));
        door.newWorld();
        QVERIFY(inBy(door, "ann", "friends"));
        QVERIFY(!inBy(door, "ann", "ask"));
        // the service may want a yes to them in particular too
        People strict;
        strict.reset({ { "friends", QJsonArray{ QJsonObject{ { "id", "ann" }, { "name", "ann" }, { "state", "offline" }, { "confirmed", false } } } } });
        QCOMPARE(toldBy(door, "friends", strict), QString("ask"));
    }

    // ---- the world in the game

    // A mod can enter a world while the one before is still being saved. The two are never taken for one.
    void theNextWorldEndsTheOneBefore()
    {
        QTemporaryDir keys;
        AgentWorld world;
        QString error;
        QVERIFY2(world.listen(keys.path(), &error), qPrintable(error));
        const QStringList options = world.agentOptions().split(QLatin1Char(','));
        QFile keyFile(options.at(0).section(QLatin1Char('='), 1));
        QVERIFY(keyFile.open(QIODevice::ReadOnly));
        const QByteArray token = keyFile.readAll();
        keyFile.close();
        QList<bool> said;
        connect(&world, &AgentWorld::playingChanged, this, [&] { said.append(world.playing()); });
        QTcpSocket game;
        game.connectToHost(QHostAddress::LocalHost, options.at(1).section(QLatin1Char('='), 1).toUShort());
        QVERIFY(game.waitForConnected());
        game.write("hello " + token + "\nworld open\n");
        QTRY_COMPARE(said, QList<bool>{ true });
        world.open();
        QTRY_VERIFY(game.canReadLine());
        game.write("port 54321\n");
        QTRY_COMPARE(world.port(), 54321);
        game.write("world open\n");
        QTRY_COMPARE(said, (QList<bool>{ true, false, true }));
        QCOMPARE(world.port(), 0);
    }

    void opensTheWorldOnlyForItsOwnGame()
    {
        QTemporaryDir keys;
        QVERIFY(keys.isValid());
        AgentWorld world;
        QString error;
        QVERIFY2(world.listen(keys.path(), &error), qPrintable(error));
        // the key is in a file only this user can read, and not on the command line
        const QStringList options = world.agentOptions().split(QLatin1Char(','));
        QCOMPARE(options.size(), 2);
        QVERIFY(options.at(0).startsWith(QLatin1String("worldKey=")));
        const QString keyPath = options.at(0).section(QLatin1Char('='), 1);
        QFile keyFile(keyPath);
        QVERIFY(keyFile.open(QIODevice::ReadOnly));
        const QByteArray token = keyFile.readAll();
        keyFile.close();
        QVERIFY(token.size() >= 16);
        QVERIFY(!world.agentOptions().contains(QString::fromLatin1(token)));
#ifndef Q_OS_WIN
        QCOMPARE(QFile::permissions(keyPath) & (QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther),
                 QFileDevice::Permissions());
#endif
        const quint16 port = options.at(1).section(QLatin1Char('='), 1).toUShort();
        QSignalSpy playing(&world, &AgentWorld::playingChanged);
        QSignalSpy opened(&world, &AgentWorld::opened);
        QSignalSpy failed(&world, &AgentWorld::failed);
        QSignalSpy closed(&world, &AgentWorld::closed);

        // one that connects and says nothing takes no place the game needs, and is gone after a moment
        QTcpSocket silent;
        silent.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(silent.waitForConnected());

        QTcpSocket stranger;
        stranger.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(stranger.waitForConnected());
        stranger.write("hello wrong\nworld open\n");
        QTRY_COMPARE(stranger.state(), QAbstractSocket::UnconnectedState);
        QVERIFY(!world.playing());

        QTcpSocket game;
        game.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(game.waitForConnected());
        game.write("hello " + token + "\nwor");
        game.flush();
        QTest::qWait(50);
        world.open();
        QCOMPARE(failed.size(), 1);  // no world to open yet
        game.write("ld open\n");
        QTRY_VERIFY(world.playing());
        // Whether friends could come in is asked at once, and nothing is opened for it.
        QCOMPARE(world.can(), AgentWorld::Can::Asking);
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("could\n"));
        game.write("can\n");
        QTRY_COMPARE(world.can(), AgentWorld::Can::Yes);
        QCOMPARE(world.port(), 0);
        // the key was used: gone from the disk, and nobody else gets in with it
        QVERIFY(!QFile::exists(keyPath));
        QTcpSocket again;
        again.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(again.waitForConnected());
        again.write("hello " + token + "\n");
        QTRY_COMPARE(again.state(), QAbstractSocket::UnconnectedState);
        QTRY_COMPARE_WITH_TIMEOUT(silent.state(), QAbstractSocket::UnconnectedState, 6000);

        world.open();
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("open\n"));
        game.write("port 54321\n");
        QTRY_COMPARE(opened.size(), 1);
        QCOMPARE(world.port(), 54321);
        // asked again, it just says where
        world.open();
        QCOMPARE(opened.size(), 2);

        // the door: the game says yes or no for each port, and nothing in time is a no
        QList<std::pair<int, bool>> doors;
        world.allow(5000, this, [&doors](bool yes) { doors.append({ 5000, yes }); });
        QCOMPARE(doors.size(), 0);  // never from inside the call
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("allow 5000\n"));
        game.write("allowed 5000\n");
        QTRY_COMPARE(doors.size(), 1);
        QCOMPARE(doors.at(0), std::make_pair(5000, true));
        world.allow(5001, this, [&doors](bool yes) { doors.append({ 5001, yes }); });
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("allow 5001\n"));
        game.write("refused 5001\n");
        QTRY_COMPARE(doors.size(), 2);
        QCOMPARE(doors.at(1), std::make_pair(5001, false));
        world.allow(5002, this, [&doors](bool yes) { doors.append({ 5002, yes }); });
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("allow 5002\n"));
        QTRY_COMPARE_WITH_TIMEOUT(doors.size(), 3, AgentWorld::answerMs + 2000);
        QCOMPARE(doors.at(2), std::make_pair(5002, false));

        // hosting off: the game closes, and says so
        world.close();
        QCOMPARE(world.port(), 0);
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("close\n"));
        game.write("closed\n");
        QTRY_COMPARE(closed.size(), 1);
        // nothing is let in while it is closed, and the game is not asked
        world.allow(5003, this, [&doors](bool yes) { doors.append({ 5003, yes }); });
        QTRY_COMPARE(doors.size(), 4);
        QCOMPARE(doors.at(3), std::make_pair(5003, false));
        QVERIFY(!game.canReadLine());

        // a port that is not one is not used, and what it was is closed again
        world.open();
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("open\n"));
        game.write("port 99999\n");
        QTRY_COMPARE(failed.size(), 2);
        QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("no-game"));
        QCOMPARE(failed.at(1).at(0).toString(), QStringLiteral("bad-port"));
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("close\n"));
        // the game found its world listening on the network: the reason comes along, and the port is not used
        world.open();
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("open\n"));
        game.write("failed not-local\n");
        QTRY_COMPARE(failed.size(), 3);
        QCOMPARE(failed.at(2).at(0).toString(), QStringLiteral("not-local"));
        QCOMPARE(world.port(), 0);
        // that holds for the rest of this world
        QCOMPARE(world.can(), AgentWorld::Can::No);
        QCOMPARE(world.cannot(), QStringLiteral("not-local"));
        // a game that does not answer: called off, and said
        world.open();
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("open\n"));
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 4, AgentWorld::openMs + 2000);
        QCOMPARE(failed.at(3).at(0).toString(), QStringLiteral("no-answer"));
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("close\n"));
        // and its late answer is closed again, not used
        game.write("port 4321\n");
        QTRY_VERIFY(game.canReadLine());
        QCOMPARE(game.readLine(), QByteArray("close\n"));
        QCOMPARE(opened.size(), 2);
        QCOMPARE(world.port(), 0);

        QVERIFY(!world.cut());
        game.disconnectFromHost();
        QTRY_VERIFY(!world.playing());
        QCOMPARE(world.port(), 0);
        QCOMPARE(playing.size(), 2);
        // it never said that the world closed, as a game that crashes does not
        QVERIFY(world.cut());
    }

    // What the world is called and how many are in it is only read together with a way in.
    void aWorldsNameComesWithTheWayIn()
    {
        using PortalAccount::Person;
        const auto seen = [](const char* join, const char* state = "playing") {
            Person one;
            one.readPresence(QJsonObject{ { "state", state }, { "join", join }, { "game", QJsonObject{ { "minecraft", "1.21" }, { "mark", "ab" }, { "server", "play.example.net" } } },
                                          { "world", QJsonObject{ { "name", "Riverside" }, { "inside", 2 } } } });
            return one;
        };
        QCOMPARE(seen("open").world, QString("Riverside"));
        QCOMPARE(seen("open").inside, 2);
        QCOMPARE(seen("ask").world, QString());
        QCOMPARE(seen("ask").inside, 2);
        QCOMPARE(seen("").world, QString());
        QCOMPARE(seen("").inside, 0);
        QCOMPARE(seen("open", "idle").world, QString());
        QCOMPARE(seen("open").game.server, QString("play.example.net"));
        QCOMPARE(PortalAccount::Game::read(seen("open").game.json()), seen("open").game);
        // and a game without either says nothing about them
        QVERIFY(!PortalAccount::Game{}.json().contains("server"));
        QVERIFY(!PortalAccount::Game{}.json().contains("mark"));
    }

    // ---- the link between two launchers

    // Two PCs that changed different settings both keep theirs; the same setting goes to the later change.
    void keepsWhatEachPcChanged()
    {
        using PortalAccount::Kept;
        Kept here;
        here.values = QJsonObject{ { "theme", "dark" }, { "language", "de" }, { "cardSize", "large" } };
        here.at = QJsonObject{ { "theme", 500.0 }, { "language", 100.0 }, { "cardSize", 0.0 } };
        Kept there;
        there.values = QJsonObject{ { "theme", "light" }, { "language", "fr" }, { "cardSize", "small" }, { "accent", "#ff0000" } };
        there.at = QJsonObject{ { "theme", 300.0 }, { "language", 400.0 }, { "cardSize", 0.0 }, { "accent", 50.0 } };

        const auto merged = PortalAccount::mergeKept(here, there);
        QCOMPARE(merged.result.values.value("theme").toString(), QString("dark"));
        QCOMPARE(merged.result.values.value("language").toString(), QString("fr"));
        // Changed at the same time, or never on either: what the account has stays.
        QCOMPARE(merged.result.values.value("cardSize").toString(), QString("small"));
        QCOMPARE(merged.result.values.value("accent").toString(), QString("#ff0000"));
        QVERIFY(merged.sendThere);
        QStringList take = merged.takeHere;
        take.sort();
        QCOMPARE(take, QStringList({ "accent", "cardSize", "language" }));
        QCOMPARE(merged.result.at.value("theme").toDouble(), 500.0);

        // A PC that has never been looked at changes nothing in the account, and takes all of it.
        Kept fresh;
        fresh.values = QJsonObject{ { "theme", "dark" } };
        fresh.at = QJsonObject{ { "theme", 0.0 } };
        const auto first = PortalAccount::mergeKept(fresh, there);
        QVERIFY(!first.sendThere);
        QCOMPARE(first.result, there);
        // And an account with nothing yet gets what this PC has.
        const auto empty = PortalAccount::mergeKept(here, Kept{});
        QVERIFY(empty.sendThere);
        QCOMPARE(empty.result, here);
        QVERIFY(empty.takeHere.isEmpty());
        // It reads back what it writes.
        QCOMPARE(Kept::read(here.json()), here);
    }

    // What counts as a change on this PC, and when it is said to have happened.
    void stampsChangesSoTheyWin()
    {
        using PortalAccount::Kept;
        Kept here;
        // The first look: everything is as it was found, so the account's values win over all of it.
        QVERIFY(PortalAccount::noteChanges(here, QJsonObject{ { "theme", "dark" }, { "language", "de" } }, 1000.0));
        QCOMPARE(here.at.value("theme").toDouble(), 0.0);
        QCOMPARE(here.at.value("language").toDouble(), 0.0);
        // Nothing different, nothing noted.
        QVERIFY(!PortalAccount::noteChanges(here, QJsonObject{ { "theme", "dark" }, { "language", "de" } }, 2000.0));
        // A change to a known value is a change, at the time it was seen.
        QVERIFY(PortalAccount::noteChanges(here, QJsonObject{ { "theme", "light" }, { "language", "de" } }, 3000.0));
        QCOMPARE(here.at.value("theme").toDouble(), 3000.0);
        QCOMPARE(here.at.value("language").toDouble(), 0.0);

        // Another PC, whose clock runs ahead, set the theme "at" 9000. This PC took that over.
        here.values.insert("theme", "blue");
        here.at.insert("theme", 9000.0);
        // Changed here afterwards, by a clock that says 4000: it still has to be the later one.
        QVERIFY(PortalAccount::noteChanges(here, QJsonObject{ { "theme", "green" } }, 4000.0));
        QVERIFY(here.at.value("theme").toDouble() > 9000.0);
        Kept there;
        there.values = QJsonObject{ { "theme", "blue" } };
        there.at = QJsonObject{ { "theme", 9000.0 } };
        QCOMPARE(PortalAccount::mergeKept(here, there).result.values.value("theme").toString(), QString("green"));

        // A field this build keeps and the last one did not: seen for the first time, so it does not
        // overwrite what was chosen on a PC that got the build earlier.
        QVERIFY(PortalAccount::noteChanges(here, QJsonObject{ { "cardSize", "large" } }, 5000.0));
        QCOMPARE(here.at.value("cardSize").toDouble(), 0.0);
        there.values.insert("cardSize", "small");
        there.at.insert("cardSize", 100.0);
        QCOMPARE(PortalAccount::mergeKept(here, there).result.values.value("cardSize").toString(), QString("small"));
    }

    // A session as the statistics take it, and the worlds whose counts changed while it ran.
    void notesASession()
    {
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        game.loader = "fabric";
        const QJsonObject play = PortalAccount::playRecord("abc", 1765000000000, 1765000090500, -360, game, true);
        QCOMPARE(play.value("seconds").toInt(), 90);
        QCOMPARE(play.value("offset").toInt(), -360);
        QCOMPARE(play.value("start").toDouble(), 1765000000000.0);
        QCOMPARE(play.value("pack").toString(), QString("Cobblestone Nights"));
        QVERIFY(play.value("crashed").toBool());
        // A clock that went backwards never gives a negative length.
        QCOMPARE(PortalAccount::playRecord("abc", 2000, 1000, 0, game, false).value("seconds").toInt(), 0);

        const QString key = PortalAccount::worldKey("account", "instance", "New World");
        QCOMPARE(key.size(), 40);
        QCOMPARE(key, PortalAccount::worldKey("account", "instance", "New World"));
        QVERIFY(key != PortalAccount::worldKey("account", "instance", "New World (2)"));
        QVERIFY(key != PortalAccount::worldKey("other", "instance", "New World"));
        QVERIFY(!key.contains("New"));
        // The seed tells two worlds of one name apart; without one the name is the one it always was.
        QCOMPARE(key, QString("226d74317b3b2834221b4a87aecf574983cf30ee"));
        QVERIFY(key != PortalAccount::worldKey("account", "instance", "New World", "42"));
        QVERIFY(PortalAccount::worldKey("account", "instance", "New World", "-42") != PortalAccount::worldKey("account", "instance", "New World", "42"));

        QTemporaryDir dir;
        const QString uuid = "069a79f4-44e9-4726-a5be-fca90e38aaf5";
        const auto write = [&](const QString& world, const QString& who, const QByteArray& text) {
            const QString folder = dir.filePath("saves/" + world + "/stats");
            QVERIFY(QDir().mkpath(folder));
            QFile file(folder + "/" + who + ".json");
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        };
        write("Mine", uuid, "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":12}},\"DataVersion\":3955}");
        write("Somebody else", "11111111-2222-3333-4444-555555555555", "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":1}}}");
        write("Broken", uuid, "not json");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const QJsonArray played = PortalAccount::worldsPlayed(dir.path(), uuid, now - 30000);
        QCOMPARE(played.size(), 1);
        QCOMPARE(played.at(0).toObject().value("folder").toString(), QString("Mine"));
        QCOMPARE(played.at(0).toObject().value("stats").toObject().value("minecraft:mined").toObject().value("minecraft:stone").toInt(), 12);
        // Nothing that was last written long before the session.
        QVERIFY(PortalAccount::worldsPlayed(dir.path(), uuid, now + 3600000).isEmpty());
        QVERIFY(PortalAccount::worldsPlayed(dir.path(), QString(), now - 30000).isEmpty());
    }

    // What a session says about itself, read from the launch and the game's log, and never more than the service takes.
    void readsWhatASessionSays()
    {
        using PortalAccount::LogLine;
        QVERIFY(PortalAccount::readLogLine("[12:00:00] [Render thread/INFO]: Backend library: LWJGL version 3.3.3+5").says == LogLine::Says::Window);
        QVERIFY(PortalAccount::readLogLine("[12:00:00] [main/INFO]: LWJGL Version: 2.9.4").says == LogLine::Says::Window);
        QVERIFY(PortalAccount::readLogLine("[portal] window-create 812").says == LogLine::Says::Window);
        QVERIFY(PortalAccount::readLogLine("[12:00:00] [Server thread/INFO]: Starting integrated minecraft server version 1.21.1").says == LogLine::Says::OwnWorld);
        QVERIFY(PortalAccount::readLogLine("[12:00:00] [Server thread/INFO]: Started serving on 51234").says == LogLine::Says::OpenedToLan);
        const LogLine connect = PortalAccount::readLogLine("[12:00:00] [Render thread/INFO] [net.minecraft.client.gui.screens.ConnectScreen/]: Connecting to mc.hypixel.net, 25565");
        QVERIFY(connect.says == LogLine::Says::Connecting);
        QCOMPARE(connect.what, QString("mc.hypixel.net"));
        QVERIFY(PortalAccount::readLogLine("[12:00:00] [Realms-connect/INFO]: Connecting to 203.0.113.9, 25565").says == LogLine::Says::Realms);
        const LogLine player = PortalAccount::readLogLine("PORTAL_PLAYER 069a79f4-44e9-4726-a5be-fca90e38aaf5 Notch");
        QVERIFY(player.says == LogLine::Says::Player);
        QCOMPARE(player.what, QString("069a79f444e94726a5befca90e38aaf5"));
        // Chat that looks like it is nothing.
        QVERIFY(PortalAccount::readLogLine("[12:00:00] [Render thread/INFO]: [CHAT] <Steve> Connecting to my.server.net, 25565 lol").says == LogLine::Says::Nothing);

        // Only a name anybody can look up: never an address, a home name or one with an address in it.
        QCOMPARE(PortalAccount::publicName("Play.Example-Server.NET."), QString("play.example-server.net"));
        QVERIFY(PortalAccount::publicName("192.168.1.20").isEmpty());
        QVERIFY(PortalAccount::publicName("nas.local").isEmpty());
        QVERIFY(PortalAccount::publicName("10-0-0-5.nip.io").isEmpty());
        QVERIFY(PortalAccount::publicName("localhost").isEmpty());
        QVERIFY(PortalAccount::privateAddress(QHostAddress("10.1.2.3")));
        QVERIFY(PortalAccount::privateAddress(QHostAddress("100.64.1.1")));
        QVERIFY(PortalAccount::privateAddress(QHostAddress("fe80::1")));
        QVERIFY(!PortalAccount::privateAddress(QHostAddress("203.0.113.9")));
        QVERIFY(PortalAccount::localAddress("192.168.1.20"));
        QVERIFY(!PortalAccount::localAddress("mc.hypixel.net"));

        QCOMPARE(PortalAccount::heapMbOf({ "-Xms512m", "-Xmx2G", "-Xmx4096m" }), 4096);
        QCOMPARE(PortalAccount::heapMbOf({ "-Xmx1048576k" }), 1024);
        QCOMPARE(PortalAccount::heapMbOf({ "-Xms1G" }), -1);

        const QJsonObject source = PortalAccount::sourceOf("flame", "123456", "4567890", "All the Mods 10");
        QCOMPARE(source.value("site").toString(), QString("curseforge"));
        QCOMPARE(source.value("project").toString(), QString("123456"));
        QCOMPARE(PortalAccount::sourceOf("modrinth", "", "", "A pack from a file").value("site").toString(), QString("import"));
        QVERIFY(PortalAccount::sourceOf("atlauncher", "x", "y", "z").isEmpty());

        const QString key = PortalAccount::instanceKey("account", "instance");
        QCOMPARE(key.size(), 40);
        QVERIFY(key != PortalAccount::instanceKey("other", "instance"));
    }

    // A statistics file from before 1.13, in the shape of a newer one; what has no counterpart is left out.
    void turnsAnOldStatisticsFileIntoANewOne()
    {
        QFile file(QFINDTESTDATA("testdata/PlayStats/stats-1.12.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject modern = PortalAccount::modernStats(QJsonDocument::fromJson(file.readAll()).object());
        const auto count = [&modern](const char* kind, const char* item) { return modern.value(kind).toObject().value(item).toInt(); };
        QCOMPARE(count("minecraft:mined", "minecraft:stone"), 120);
        QCOMPARE(count("minecraft:mined", "minecraft:grass_block"), 7);
        QCOMPARE(count("minecraft:mined", "minecraft:sugar_cane"), 9);
        QCOMPARE(count("minecraft:mined", "minecraft:log"), 30);
        QCOMPARE(count("minecraft:killed", "minecraft:zombie"), 5);
        QCOMPARE(count("minecraft:killed", "minecraft:cave_spider"), 2);
        QCOMPARE(count("minecraft:killed", "minecraft:zombified_piglin"), 1);
        QCOMPARE(count("minecraft:killed_by", "minecraft:creeper"), 3);
        QCOMPARE(count("minecraft:custom", "minecraft:walk_one_cm"), 51234);
        QCOMPARE(count("minecraft:custom", "minecraft:walk_on_water_one_cm"), 800);
        QCOMPARE(count("minecraft:custom", "minecraft:play_time"), 72000);
        QCOMPARE(count("minecraft:custom", "minecraft:leave_game"), 3);
        QCOMPARE(count("minecraft:crafted", "minecraft:crafting_table"), 1);
        QCOMPARE(count("minecraft:used", "minecraft:stone_pickaxe"), 44);
        QCOMPARE(count("minecraft:picked_up", "minecraft:cobblestone"), 118);
        QCOMPARE(count("minecraft:dropped", "minecraft:dirt"), 4);
        // Junk fished and the old achievements have nothing to be in now.
        QCOMPARE(modern.value("minecraft:custom").toObject().size(), 4);
        QCOMPARE(modern.size(), 8);
    }

    // The advancements that are done, at the time of their last criterion, recipes left out; and a world whose files
    // cannot be read whole is left out, never sent in part.
    void readsTheAdvancementsAndTheWorld()
    {
        QFile fixture(QFINDTESTDATA("testdata/PlayStats/advancements.json"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        const QByteArray advancements = fixture.readAll();
        bool ok = false;
        const QJsonObject done = PortalAccount::advancementsDone(QJsonDocument::fromJson(advancements).object(), &ok);
        QVERIFY(ok);
        QCOMPARE(done.size(), 3);
        QCOMPARE(done.value("minecraft:story/mine_stone").toDouble(), static_cast<double>(QDateTime::fromString("2024-03-01T17:04:11Z", Qt::ISODate).toMSecsSinceEpoch()));
        QCOMPARE(done.value("minecraft:husbandry/balanced_diet").toDouble(), static_cast<double>(QDateTime::fromString("2024-03-03T14:30:15Z", Qt::ISODate).toMSecsSinceEpoch()));
        QVERIFY(!done.contains("minecraft:adventure/adventuring_time"));
        QVERIFY(!done.contains("minecraft:recipes/misc/crafting_table"));

        QTemporaryDir dir;
        const QString uuid = "069a79f4-44e9-4726-a5be-fca90e38aaf5";
        writeWorld(dir.path(), "Mine", uuid, "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":12}}}", advancements, levelDat(1, true));
        // The game was writing its advancements when it went down: half a file.
        writeWorld(dir.path(), "Torn", uuid, "{\"stats\":{\"minecraft:mined\":{\"minecraft:dirt\":3}}}", advancements.left(advancements.size() / 2), levelDat(0, false));
        // Its statistics half written.
        writeWorld(dir.path(), "Torn too", uuid, "{\"stats\":{\"minecraft:mined\":{\"minecraft:di", {}, levelDat(0, false));
        // A level.dat that is not one.
        writeWorld(dir.path(), "Bad level", uuid, "{\"stats\":{\"minecraft:mined\":{\"minecraft:dirt\":3}}}", {}, "not nbt");
        // Before 1.13.
        writeWorld(dir.path(), "Old", uuid, "{\"stat.mineBlock.minecraft.stone\":4}", {}, levelDat(2, false));
        const QJsonArray played = PortalAccount::worldsPlayed(dir.path(), uuid, QDateTime::currentMSecsSinceEpoch() - 30000);
        QCOMPARE(played.size(), 2);
        QJsonObject mine;
        QJsonObject old;
        for (const auto& value : played)
            (value.toObject().value("folder").toString() == "Mine" ? mine : old) = value.toObject();
        QCOMPARE(old.value("folder").toString(), QString("Old"));
        QCOMPARE(old.value("stats").toObject().value("minecraft:mined").toObject().value("minecraft:stone").toInt(), 4);
        QCOMPARE(old.value("mode").toString(), QString("adventure"));
        QCOMPARE(mine.value("advancements").toObject(), done);
        QCOMPARE(mine.value("mode").toString(), QString("creative"));
        QVERIFY(mine.value("hardcore").toBool());
        // Never the world's name from level.dat, its seed or where anybody is.
        QVERIFY(!QJsonDocument(played).toJson().contains("Secret Base"));
    }

    // The layout of 26.1: what the game wrote is found where it writes it now.
    void readsTheWorldsOf26()
    {
        QTemporaryDir dir;
        const QString uuid = "069a79f4-44e9-4726-a5be-fca90e38aaf5";
        writeWorld(dir.path(), "New/players", uuid, "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":12}}}", "{\"DataVersion\":4700}", {});
        const QJsonArray played = PortalAccount::worldsPlayed(dir.path(), uuid, QDateTime::currentMSecsSinceEpoch() - 30000);
        QCOMPARE(played.size(), 1);
        QCOMPARE(played.first().toObject().value("folder").toString(), QString("New"));
        QCOMPARE(played.first().toObject().value("stats").toObject().value("minecraft:mined").toObject().value("minecraft:stone").toInt(), 12);
        QVERIFY(played.first().toObject().contains("advancements"));
    }

    // What the statistics agent keeps of servers and Realms: only the player's own, only whole files, a host only by name.
    void readsWhatTheAgentKeptOfServers()
    {
        QTemporaryDir dir;
        const QString uuid = "069a79f4-44e9-4726-a5be-fca90e38aaf5";
        QVERIFY(QDir().mkpath(dir.filePath(".portal/stats")));
        const auto write = [&](const QString& name, const QByteArray& text) {
            QFile file(dir.filePath(".portal/stats/" + name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        };
        // As the agent writes them: { v, kind, uuid, host, at, stats, advancements }.
        const auto kept = [](const QString& kind, const QString& who, const QString& host, const QJsonObject& counts, const QJsonObject& done = {}) {
            QJsonObject file{ { "v", 1 }, { "kind", kind }, { "uuid", who }, { "host", host }, { "at", 1 }, { "stats", counts } };
            if (!done.isEmpty())
                file.insert("advancements", done);
            return QJsonDocument(file).toJson();
        };
        const auto one = [](const char* kind, const char* item, int count) { return QJsonObject{ { kind, QJsonObject{ { item, count } } } }; };
        write("server-a1b2c3.json", kept("server", "069a79f444e94726a5befca90e38aaf5", "mc.hypixel.net", one("minecraft:custom", "minecraft:jump", 40),
                                         QJsonObject{ { "minecraft:story/root", 1709312651000.0 }, { "minecraft:recipes/misc/x", 1709312651000.0 } }));
        write("realms-77.json", kept("realms", "069a79f4-44e9-4726-a5be-fca90e38aaf5", "", one("minecraft:mined", "minecraft:stone", 3)));
        write("server-d4e5.json", kept("server", "069a79f444e94726a5befca90e38aaf5", "203.0.113.9", one("minecraft:mined", "minecraft:stone", 1)));
        write("server-other.json", kept("server", "11111111222233334444555555555555", "mc.hypixel.net", one("minecraft:mined", "minecraft:stone", 9)));
        write("server-torn.json", kept("server", "069a79f444e94726a5befca90e38aaf5", "", one("minecraft:mined", "minecraft:stone", 2)).left(60));
        const QJsonArray found = PortalAccount::serversPlayed(dir.path(), uuid, QDateTime::currentMSecsSinceEpoch() - 30000);
        QCOMPARE(found.size(), 3);
        QHash<QString, QJsonObject> byFolder;
        for (const auto& value : found)
            byFolder.insert(value.toObject().value("folder").toString(), value.toObject());
        const QJsonObject server = byFolder.value("server:a1b2c3");
        QCOMPARE(server.value("kind").toString(), QString("server"));
        QCOMPARE(server.value("host").toString(), QString("mc.hypixel.net"));
        QCOMPARE(server.value("advancements").toObject().size(), 1);
        QCOMPARE(byFolder.value("realms:77").value("kind").toString(), QString("realms"));
        QVERIFY(!byFolder.value("realms:77").contains("host"));
        // An address is never a host.
        QVERIFY(!byFolder.value("server:d4e5").contains("host"));
        QVERIFY(!byFolder.contains("server:other"));
    }

    // A server that is kept private: a join without its name, its numbers not at all, also in what still waits.
    void leavesOutServersKeptPrivate()
    {
        QTemporaryDir dir;
        // The launcher's own list is kept in the folder the process works in.
        const QString oldFolder = QDir::currentPath();
        QVERIFY(QDir::setCurrent(dir.path()));
        PrivateServers::Store& hidden = PrivateServers::Store::get();
        const auto putBack = qScopeGuard([&] {
            hidden.set("home.example.org", false);
            QDir::setCurrent(oldFolder);
        });

        const auto join = [](const char* kind, const char* host) {
            QJsonObject one{ { "kind", kind } };
            if (*host)
                one.insert("host", host);
            return one;
        };
        const QJsonObject session{ { "id", "a" },
                                   { "seconds", 60 },
                                   { "joins", QJsonArray{ join("server", "home.example.org"), join("server", ""), join("server", "mc.hypixel.net") } } };
        const QJsonObject worlds{ { "w1", QJsonObject{ { "kind", "server" }, { "host", "home.example.org" } } },
                                  { "w2", QJsonObject{ { "kind", "server" }, { "host", "mc.hypixel.net" } } },
                                  { "w3", QJsonObject{ { "kind", "world" } } } };
        QCOMPARE(PortalAccount::sessionsWithoutPrivate({ session }, hidden), QJsonArray{ session });
        QCOMPARE(PortalAccount::worldsWithoutPrivate(worlds, hidden), worlds);

        QVERIFY(hidden.set("home.example.org:25570", true) && hidden.set("home.example.org:25570", false));
        QVERIFY(hidden.set("home.example.org", true));
        const QJsonObject sent = PortalAccount::sessionsWithoutPrivate({ session }, hidden).at(0).toObject();
        QCOMPARE(sent.value("joins").toArray(), (QJsonArray{ join("server", ""), join("server", "mc.hypixel.net") }));
        QCOMPARE(sent.value("seconds").toInt(), 60);
        QCOMPARE(PortalAccount::worldsWithoutPrivate(worlds, hidden).keys(), (QStringList{ "w2", "w3" }));

        // What the agent kept: known by the host in the file, or by the hash of the address its name is made of.
        const QString uuid = "069a79f4-44e9-4726-a5be-fca90e38aaf5";
        QVERIFY(QDir().mkpath(dir.filePath(".portal/stats")));
        const auto write = [&](const QString& name, const QString& host) {
            const QJsonObject file{ { "v", 1 }, { "kind", "server" }, { "uuid", uuid }, { "host", host }, { "at", 1 },
                                    { "stats", QJsonObject{ { "minecraft:mined", QJsonObject{ { "minecraft:stone", 3 } } } } } };
            QFile out(dir.filePath(".portal/stats/" + name));
            QVERIFY(out.open(QIODevice::WriteOnly));
            out.write(QJsonDocument(file).toJson());
        };
        const QByteArray id = QCryptographicHash::hash("server home.example.org:25565", QCryptographicHash::Sha256).toHex().left(24);
        write("server-" + QString::fromLatin1(id) + ".json", "");
        write("server-a1b2c3.json", "home.example.org");
        write("server-d4e5f6.json", "mc.hypixel.net");
        const QJsonArray found = PortalAccount::serversPlayed(dir.path(), uuid, QDateTime::currentMSecsSinceEpoch() - 30000);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.at(0).toObject().value("host").toString(), QString("mc.hypixel.net"));

        // While playing: the address itself, and the other name it leads to, which older games write to their log.
        const QString who("069a79f444e94726a5befca90e38aaf5");
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        FakeAccount account(dir.filePath("box.json"));
        account.box().setNote(who, "stats:on", true);
        account.box().setNote(who, "help:on", true);
        account.offlineAs(who);
        PortalAccount::Later later(&account);
        PortalAccount::PlayStats stats(&account, &later);
        qint64 clock = 5000;
        stats.setClock([&clock] { return clock; });
        QStringList resolved;
        stats.setResolver([&resolved](const QString& host, QObject*, std::function<void(bool)> then) {
            resolved.append(host);
            then(true);
        });
        stats.setPrivateLookup([](const QString& name, QObject*, const std::function<void(bool)>& then) { then(name == "node7.example.net"); });
        stats.started("one", game, dir.path());
        PortalAccount::PlayStats::Launch launch;
        launch.player = who;
        stats.launched("one", launch);
        stats.gameUp("one");
        stats.gameLine("one", "[12:10:00] [Render thread/INFO]: Connecting to home.example.org, 25565");
        stats.gameLine("one", "[12:11:00] [Render thread/INFO]: Connecting to node7.example.net, 25565");
        stats.gameLine("one", "[12:12:00] [Render thread/INFO]: Connecting to mc.hypixel.net, 25565");
        clock += 60 * 1000;
        stats.stopped("one", false);
        QTRY_COMPARE(account.box().note(who, "stats:waiting").toArray().size(), 1);
        const QJsonObject played = account.box().note(who, "stats:waiting").toArray().at(0).toObject();
        QCOMPARE(played.value("joins").toArray(), (QJsonArray{ join("server", ""), join("server", "mc.hypixel.net") }));
        QVERIFY(!resolved.contains("home.example.org"));
    }

    // After the game: the worlds of the player the session was played as, and only what changed since the service
    // last took them. Never another account's numbers, an offline name's, or anything half written.
    void sendsOnlyThePlayersOwnWorldsAndWhatChanged()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const QString dashedWho("069a79f4-44e9-4726-a5be-fca90e38aaf5");
        const QString other("11111111-2222-3333-4444-555555555555");
        const QString offline = MinecraftAccount::uuidFromUsername("Steve").toString(QUuid::WithoutBraces);
        const QJsonObject statsOn{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } };
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        FakeAccount account(dir.filePath("box.json"));
        account.box().setNote(who, "stats:on", true);
        account.box().setNote(who, "help:on", true);
        account.offlineAs(who);
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        qint64 clock = 5000;
        stats.setClock([&clock] { return clock; });
        const QString root = dir.filePath("game");
        QFile fixture(QFINDTESTDATA("testdata/PlayStats/advancements.json"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        const QByteArray advancements = fixture.readAll();
        int shots = 0;
        // A session played as `player`, with a screenshot taken: the screenshot is counted by the same worker that
        // reads the worlds, so when it is in the record the worlds have been read.
        const auto play = [&](const QString& player) {
            PortalAccount::PlayStats::Launch launch;
            launch.player = player;
            stats.started("one", game, root);
            stats.launched("one", launch);
            stats.gameUp("one");
            QDir(root + "/screenshots").removeRecursively();
            QVERIFY(QDir().mkpath(root + "/screenshots"));
            QFile shot(root + QString("/screenshots/%1.png").arg(++shots));
            QVERIFY(shot.open(QIODevice::WriteOnly));
            shot.write("png");
            shot.close();
            clock += 60 * 1000;
            stats.stopped("one", false);
            QTRY_COMPARE(account.box().note(who, "stats:waiting").toArray().last().toObject().value("shots").toInt(), 1);
        };
        const auto worlds = [&] { return account.box().note(who, "stats:worlds").toObject(); };
        const QString mine = PortalAccount::worldKey(who, "one", "Mine");

        writeWorld(root, "Mine", dashedWho, "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":12}}}", advancements, levelDat(0, false));
        writeWorld(root, "Mine", other, "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":999}}}", {}, levelDat(0, false));
        writeWorld(root, "Torn", dashedWho, "{\"stats\":{\"minecraft:mined\":{\"mine", {}, levelDat(0, false));
        play(dashedWho);
        QCOMPARE(worlds().size(), 1);
        const QJsonObject first = worlds().value(mine).toObject();
        QCOMPARE(first.value("stats").toObject().value("minecraft:mined").toObject().value("minecraft:stone").toInt(), 12);
        QCOMPARE(first.value("advancements").toObject().size(), 3);
        QCOMPARE(first.value("mode").toString(), QString("survival"));
        QVERIFY(first.value("at").toDouble() > 0);

        // The service takes it.
        account.signIn(who, statsOn);
        later.sendNow();
        QTRY_VERIFY(worlds().isEmpty());
        QVERIFY(std::any_of(account.bundles.cbegin(), account.bundles.cend(), [&](const QJsonObject& one) {
            return one.value("worlds").toArray().size() == 1 && one.value("worlds").toArray().at(0).toObject().value("key").toString() == mine;
        }));
        account.offlineAs(who);

        // Played again, nothing new in it: nothing goes.
        writeWorld(root, "Mine", dashedWho, "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":12}}}", advancements, levelDat(0, false));
        play(dashedWho);
        QVERIFY(worlds().isEmpty());

        // One advancement more: the numbers go again, and of the advancements only the new one.
        QJsonObject more = QJsonDocument::fromJson(advancements).object();
        more.insert("minecraft:story/smelt_iron", QJsonObject{ { "criteria", QJsonObject{ { "iron", "2024-04-01 12:00:00 +0000" } } }, { "done", true } });
        writeWorld(root, "Mine", dashedWho, "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":12}}}", QJsonDocument(more).toJson(), levelDat(0, false));
        play(dashedWho);
        QCOMPARE(worlds().value(mine).toObject().value("advancements").toObject().keys(), QStringList{ "minecraft:story/smelt_iron" });
        account.box().setNote(who, "stats:worlds", QJsonValue());

        // Played under an offline name on the same PC: the files that name writes are not the account's.
        writeWorld(root, "Mine", offline, "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":50}}}", {}, levelDat(0, false));
        play(offline);
        QVERIFY(worlds().isEmpty());

        // Played as another Minecraft account while this Portal account is chosen: nobody's numbers go.
        writeWorld(root, "Mine", other, "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":1000}}}", {}, levelDat(0, false));
        play(other);
        QVERIFY(worlds().isEmpty());
    }

    // Worlds had one key for each folder name, also when it was another world on another PC or the one made after it was
    // deleted. One the service has under that key moves to its own, once the service can follow, and a new one never does.
    void tellsWorldsOfOneNameApart()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const QString dashedWho("069a79f4-44e9-4726-a5be-fca90e38aaf5");
        const auto reads = [](int most) { return QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } }, { "reads", most } }; };
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        FakeAccount account(dir.filePath("box.json"));
        account.box().setNote(who, "stats:on", true);
        account.box().setNote(who, "help:on", true);
        account.offlineAs(who);
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        qint64 clock = 5000;
        stats.setClock([&clock] { return clock; });
        const QString root = dir.filePath("game");
        const auto mineIt = [&](int stone, int ticks, qint64 seed) {
            const QJsonObject counts{ { "minecraft:mined", QJsonObject{ { "minecraft:stone", stone } } }, { "minecraft:custom", QJsonObject{ { "minecraft:play_time", ticks } } } };
            writeWorld(root, "New World", dashedWho, QJsonDocument(QJsonObject{ { "stats", counts } }).toJson(), {}, levelDat(0, false, seed));
        };
        int shots = 0;
        const auto play = [&](const std::function<void()>& meanwhile) {
            PortalAccount::PlayStats::Launch launch;
            launch.player = dashedWho;
            stats.started("one", game, root);
            stats.launched("one", launch);
            stats.gameUp("one");
            meanwhile();
            QDir(root + "/screenshots").removeRecursively();
            QVERIFY(QDir().mkpath(root + "/screenshots"));
            QFile shot(root + QString("/screenshots/%1.png").arg(++shots));
            QVERIFY(shot.open(QIODevice::WriteOnly));
            shot.write("png");
            shot.close();
            clock += 60 * 1000;
            stats.stopped("one", false);
            QTRY_COMPARE(account.box().note(who, "stats:waiting").toArray().last().toObject().value("shots").toInt(), 1);
        };
        const auto waiting = [&] { return account.box().note(who, "stats:worlds").toObject(); };
        const auto taken = [&] { return account.box().note(who, "stats:worldsSent").toObject(); };
        // What the service gets of the worlds in one round.
        const auto send = [&](int most) {
            account.bundles.clear();
            account.signIn(who, reads(most));
            later.sendNow();
            [&] { QTRY_VERIFY(waiting().isEmpty()); }();
            account.offlineAs(who);
            QJsonArray out;
            for (const QJsonObject& round : std::as_const(account.bundles)) {
                for (const auto& world : round.value("worlds").toArray())
                    out.append(world);
            }
            return out;
        };
        const QString old = PortalAccount::worldKey(who, "one", "New World");
        const QString mine = PortalAccount::worldKey(who, "one", "New World", "7");

        // The service has it from a launcher before this one, and cannot move it yet: it goes on as it was.
        account.box().setNote(who, "stats:worldsSent", QJsonObject{ { old, QJsonObject{ { "h", "before" }, { "a", 0 }, { "n", 0 } } } });
        mineIt(100, 10 * 72000, 7);
        play([] {});
        QCOMPARE(waiting().keys(), QStringList{ mine });
        QCOMPARE(waiting().value(mine).toObject().value("from").toString(), old);
        QVERIFY(!QJsonDocument(waiting()).toJson().contains("seed"));
        QJsonArray went = send(2);
        QCOMPARE(went.size(), 1);
        QCOMPARE(went.at(0).toObject().value("key").toString(), old);
        QVERIFY(!went.at(0).toObject().contains("from"));
        QCOMPARE(taken().keys(), QStringList{ old });
        // Nothing new in it: it does not go for the sake of its key.
        play([] {});
        QVERIFY(waiting().isEmpty());

        // The service can: it moves, once.
        mineIt(120, 11 * 72000, 7);
        play([] {});
        went = send(3);
        QCOMPARE(went.size(), 1);
        QCOMPARE(went.at(0).toObject().value("key").toString(), mine);
        QCOMPARE(went.at(0).toObject().value("from").toString(), old);
        // What the version before knows of it stays, for whoever goes back to that one.
        QVERIFY(taken().contains(old));
        QVERIFY(taken().contains(mine));
        // It says each time which one it was: the version before may have sent more of it meanwhile.
        mineIt(130, 12 * 72000, 7);
        play([] {});
        went = send(3);
        QCOMPARE(went.size(), 1);
        QCOMPARE(went.at(0).toObject().value("key").toString(), mine);
        QCOMPARE(went.at(0).toObject().value("from").toString(), old);
        play([] {});
        QVERIFY(waiting().isEmpty());

        // Another PC of the account may have sent it: this one names the old key without knowing of it.
        account.box().setNote(who, "stats:worldsSent", QJsonValue());
        mineIt(140, 13 * 72000, 7);
        play([] {});
        QCOMPARE(waiting().value(mine).toObject().value("from").toString(), old);
        QCOMPARE(send(3).size(), 1);

        // Deleted, and another one made under its name while playing: that one is new. It names the old key as well, which
        // the version before would send it under.
        const QString next = PortalAccount::worldKey(who, "one", "New World", "8");
        play([&] {
            QDir(root + "/saves/New World").removeRecursively();
            QTest::qWait(20);
            mineIt(5, 600, 8);
        });
        QCOMPARE(waiting().keys(), QStringList{ next });
        if (QFileInfo(root + "/saves/New World").birthTime().isValid()) {
            QVERIFY(waiting().value(next).toObject().value("fresh").toBool());
            QCOMPARE(waiting().value(next).toObject().value("from").toString(), old);
            // Played again before a round: it is still that new one.
            mineIt(9, 1200, 8);
            play([] {});
            QVERIFY(waiting().value(next).toObject().value("fresh").toBool());
            QCOMPARE(waiting().value(next).toObject().value("from").toString(), old);
        }
        // A backup put back while playing is in a new folder too, and has hours on its clock.
        play([&] {
            QDir(root + "/saves/New World").removeRecursively();
            QTest::qWait(20);
            mineIt(125, 11 * 72000, 7);
        });
        QVERIFY(waiting().contains(mine));
        QVERIFY(!waiting().value(mine).toObject().value("fresh").toBool());
    }

    // Played on New Year's Eve and again on New Year's Day before anything went: the old year keeps its last evening.
    void keepsTheLastReadingOfAYear()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const QString dashedWho("069a79f4-44e9-4726-a5be-fca90e38aaf5");
        const QJsonObject statsOn{ { "prefs", QJsonObject{ { "stats", true } } } };
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        FakeAccount account(dir.filePath("box.json"));
        account.box().setNote(who, "stats:on", true);
        account.offlineAs(who);
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        qint64 clock = 5000;
        qint64 passed = 9000;
        qint64 wall = QDateTime::currentMSecsSinceEpoch();
        stats.setClock([&clock] { return clock; });
        stats.setPassed([&passed] { return passed; });
        stats.setWall([&wall] { return wall; });
        const QString root = dir.filePath("game");
        const QString file = root + "/saves/Mine/stats/" + dashedWho + ".json";
        const auto waiting = [&] { return account.box().note(who, "stats:worlds").toObject(); };
        const QString mine = PortalAccount::worldKey(who, "one", "Mine");
        QString key = mine;
        qint64 seed = 0;
        // On the clock of the world, in ticks.
        qint64 ticks = 0;
        // A session that ends at `end` by the PC's clock, with that much stone in the world.
        const auto play = [&](const QDateTime& end, int stone) {
            wall = end.toMSecsSinceEpoch() - 60 * 1000;
            PortalAccount::PlayStats::Launch launch;
            launch.player = dashedWho;
            stats.started("one", game, root);
            stats.launched("one", launch);
            stats.gameUp("one");
            clock += 60 * 1000;
            passed += 60 * 1000;
            wall += 60 * 1000;
            writeWorld(root, "Mine", dashedWho, "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":" + QByteArray::number(stone) + "},\"minecraft:custom\":{\"minecraft:play_time\":" + QByteArray::number(ticks) + "}}}", {}, levelDat(0, false, seed));
            stats.stopped("one", false);
            QTRY_COMPARE(waiting().value(key).toObject().value("stats").toObject().value("minecraft:mined").toObject().value("minecraft:stone").toInt(), stone);
        };
        const int year = QDate::currentDate().year() - 1;
        play(QDateTime(QDate(year - 1, 12, 31), QTime(18, 0)), 10);
        play(QDateTime(QDate(year - 1, 12, 31), QTime(21, 0)), 25);
        QCOMPARE(waiting().size(), 1);
        play(QDateTime(QDate(year, 1, 1), QTime(15, 0)), 40);
        play(QDateTime(QDate(year, 1, 1), QTime(17, 0)), 55);
        QCOMPARE(waiting().size(), 2);

        // Both go in one round, the old year's first.
        account.signIn(who, statsOn);
        later.sendNow();
        QTRY_VERIFY(waiting().isEmpty());
        QJsonArray went;
        for (const QJsonObject& round : std::as_const(account.bundles)) {
            for (const auto& world : round.value("worlds").toArray())
                went.append(world);
        }
        QCOMPARE(went.size(), 2);
        const auto said = [&went](int i) {
            const QJsonObject world = went.at(i).toObject();
            return QList<int>{ world.value("year").toInt(), world.value("stats").toObject().value("minecraft:mined").toObject().value("minecraft:stone").toInt() };
        };
        QCOMPARE(said(0), (QList<int>{ year - 1, 25 }));
        QCOMPARE(said(1), (QList<int>{ year, 55 }));
        QCOMPARE(went.at(0).toObject().value("key").toString(), mine);
        QCOMPARE(went.at(1).toObject().value("key").toString(), mine);

        // The old year's reading is from 2.3.0, which knew the world by the old key, and the new year's from after the
        // update: both name the old key, or the first one would go as a world nobody knows.
        account.offlineAs(who);
        account.bundles.clear();
        const double eve = static_cast<double>(QDateTime(QDate(year - 1, 12, 31), QTime(23, 0)).toMSecsSinceEpoch());
        account.box().setNote(who, "stats:worlds", QJsonObject{ { mine, QJsonObject{ { "key", mine }, { "year", year - 1 }, { "at", eve }, { "fresh", false }, { "stats", QJsonObject() } } } });
        seed = 7;
        // Its folder is from today, long after that January. The hours on its clock say that it is no new world.
        ticks = 100LL * 365 * 24 * 72000;
        key = PortalAccount::worldKey(who, "one", "Mine", "7");
        play(QDateTime(QDate(year, 1, 2), QTime(17, 0)), 70);
        QCOMPARE(waiting().size(), 2);
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true } } }, { "reads", 3 } });
        later.sendNow();
        QTRY_VERIFY(waiting().isEmpty());
        went = account.bundles.constLast().value("worlds").toArray();
        QCOMPARE(went.size(), 2);
        for (int i = 0; i < 2; ++i) {
            const QJsonObject world = went.at(i).toObject();
            QCOMPARE(world.value("year").toInt(), year - 1 + i);
            QCOMPARE(world.value("key").toString(), key);
            QCOMPARE(world.value("from").toString(), mine);
        }
    }

    // Feature use counted by day, the instances played sent only when they change, and the PC once a day.
    void keepsTheLedger()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        FakeAccount account(dir.filePath("box.json"));
        account.box().setNote(who, "stats:on", true);
        account.box().setNote(who, "help:on", true);
        account.offlineAs(who);
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        PortalAccount::PlayLedger* ledger = stats.ledger();
        QString today = "2026-12-18";
        ledger->setToday([&today] { return today; });
        ledger->setSetup(QJsonObject{ { "osBuild", "Windows 11 Home" }, { "ramGb", 16 }, { "cores", 8 }, { "gpu", "nvidia" } });

        PortalAccount::PlayLedger::count("discover.open");
        PortalAccount::PlayLedger::count("discover.open");
        PortalAccount::PlayLedger::count("made.up");
        PortalAccount::PlayLedger::count(PortalAccount::PlayLedger::accentUse("#49D6BD"));
        PortalAccount::PlayLedger::count(PortalAccount::PlayLedger::accentUse("#123456"));
        QCOMPARE(account.box().note(who, "stats:uses").toObject().value(today).toObject(),
                 (QJsonObject{ { "discover.open", 2 }, { "accent.prismarine", 1 }, { "accent.custom", 1 } }));
        QVERIFY(PortalAccount::PlayLedger::newSearch("", "cob"));
        QVERIFY(!PortalAccount::PlayLedger::newSearch("cob", "cobble"));
        QVERIFY(!PortalAccount::PlayLedger::newSearch("cobble", "cob"));
        QVERIFY(PortalAccount::PlayLedger::newSearch("cobble", "diamond"));
        QVERIFY(!PortalAccount::PlayLedger::newSearch("cobble", ""));
        // A search says where it was, a failure its reason in one of the service's own words, and neither what it was about.
        using PortalAccount::PlayLedger;
        for (const char* known : { "search.none.discover", "fail.install.full", "fail.join.other", "from.collection", "review.write", "stats.open" })
            QVERIFY2(PlayLedger::knownUse(known), known);
        for (const char* unknown : { "fail.install.C:/Users", "fail.play.network", "from.my-pack", "search.none.cobble", "fail.install" })
            QVERIFY2(!PlayLedger::knownUse(unknown), unknown);
        QCOMPARE(PlayLedger::reasonOf("diskFull"), QString("full"));
        QCOMPARE(PlayLedger::reasonOf("offline"), QString("network"));
        QCOMPARE(PlayLedger::reasonOf("Could not open C:/Users/somebody"), QString("other"));
        for (const char* problem : { "offline", "rateLimited", "server", "notFound", "withdrawn", "missing", "browser", "inUse", "noPermission", "disk", "diskFull",
                                     "hashMismatch", "refused", "expired", "version", "" })
            QVERIFY2(PlayLedger::knownUse("fail.install." + PlayLedger::reasonOf(problem)), problem);
        PlayLedger::searched("library", "", "cob");
        PlayLedger::searched("library", "cob", "cobble");
        PlayLedger::failed("install", "hashMismatch");
        const QJsonObject counted = account.box().note(who, "stats:uses").toObject().value(today).toObject();
        QCOMPARE(counted.value("search.library").toInt(), 1);
        QCOMPARE(counted.value("search.used").toInt(), 1);
        QCOMPARE(counted.value("fail.install.damaged").toInt(), 1);

        const QJsonObject instance{ { "instance", QString(40, 'a') }, { "pack", "Cobblestone Nights" }, { "minecraft", "1.21.1" }, { "loader", "fabric" }, { "mods", QJsonArray() } };
        ledger->describe(who, instance);

        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } });
        later.sendNow();
        // The day's total stays on this PC, as the service has it.
        QTRY_COMPARE(account.box().note(who, "stats:usesTaken").toObject().value(today), account.box().note(who, "stats:uses").toObject().value(today));
        const auto withUses = std::find_if(account.bundles.cbegin(), account.bundles.cend(), [](const QJsonObject& one) { return one.contains("uses"); });
        QVERIFY(withUses != account.bundles.cend());
        const QJsonObject round = *withUses;
        QCOMPARE(round.value("uses").toArray().at(0).toObject().value("day").toString(), today);
        QCOMPARE(round.value("instances").toArray().size(), 1);
        QCOMPARE(round.value("setup").toObject().value("osBuild").toString(), QString("Windows 11 Home"));
        QCOMPARE(account.box().note(who, "stats:setupDay").toString(), today);

        // The same instance again: as the service has it, it does not go. Changed, it does.
        ledger->describe(who, instance);
        QVERIFY(account.box().note(who, "stats:instances").toObject().isEmpty());
        QJsonObject changed = instance;
        changed.insert("loader", "neoforge");
        ledger->describe(who, changed);
        QCOMPARE(account.box().note(who, "stats:instances").toObject().size(), 1);

        // The same day: the PC is not sent again.
        const int rounds = account.bundles.size();
        later.sendNow();
        QTRY_COMPARE(account.bundles.size(), rounds + 1);
        QVERIFY(!account.bundles.last().contains("setup"));

        // Play statistics off: a start that waits no longer says which pack it was.
        account.holdLater = true;
        ledger->start(who, QJsonObject{ { "id", "33333333-cccc" }, { "ended", "closed" }, { "source", QJsonObject{ { "site", "modrinth" }, { "project", "AbCd1234" } } } });
        QVERIFY(QJsonDocument(account.box().note(who, "help:starts").toArray()).toJson().contains("AbCd1234"));
        ledger->clearSources(who);
        QVERIFY(!QJsonDocument(account.box().note(who, "help:starts").toArray()).toJson().contains("AbCd1234"));
        account.holdLater = false;

        // Switched off: what waited is dropped and nothing more is counted.
        ledger->describe(who, instance);
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", false } } } });
        PortalAccount::PlayLedger::count("discover.open");
        QVERIFY(account.box().note(who, "stats:instances").toObject().isEmpty());
        QVERIFY(account.box().note(who, "stats:uses").toObject().isEmpty());
    }

    // Feature use goes as each day's total so far, so a round sent twice counts once on the service. A day stays on
    // this PC until it is more than a week old and the service has its total.
    void sendsEachDayAsItsTotal()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        FakeAccount account(dir.filePath("box.json"));
        account.box().setNote(who, "stats:on", true);
        account.box().setNote(who, "help:on", true);
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        PortalAccount::PlayLedger* ledger = stats.ledger();
        QString today = "2026-12-01";
        ledger->setToday([&today] { return today; });
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } });
        const auto uses = [&account, &who] { return account.box().note(who, "stats:uses").toObject(); };
        const auto taken = [&account, &who] { return account.box().note(who, "stats:usesTaken").toObject(); };
        // The uses of every round sent since `from`, one after another. The mark that keeps two PCs' days apart is
        // looked at on its own, below.
        QMap<QString, QSet<QString>> parts;
        const auto sentSince = [&account, &parts](qsizetype from) {
            QJsonArray all;
            for (qsizetype i = from; i < account.bundles.size(); ++i)
                for (const auto& value : account.bundles.at(i).value("uses").toArray()) {
                    QJsonObject one = value.toObject();
                    parts[one.value("day").toString()].insert(one.take("part").toString());
                    all.append(one);
                }
            return all;
        };
        const auto day = [](const QString& when, const QJsonObject& counts) { return QJsonObject{ { "day", when }, { "counts", counts } }; };

        qsizetype from = account.bundles.size();
        PortalAccount::PlayLedger::count("discover.open");
        PortalAccount::PlayLedger::count("discover.open");
        later.sendNow();
        QTRY_COMPARE(taken().value(today).toObject(), (QJsonObject{ { "discover.open", 2 } }));
        QVERIFY(!sentSince(from).isEmpty());
        // The first round may go as soon as the first use is counted; whatever went, each was the total at the time.
        QCOMPARE(sentSince(from).last(), QJsonValue(day("2026-12-01", { { "discover.open", 2 } })));
        // Kept as the day's total, and counted on from it.
        QCOMPARE(uses().value(today).toObject(), (QJsonObject{ { "discover.open", 2 } }));

        PortalAccount::PlayLedger::count("discover.open");
        from = account.bundles.size();
        later.sendNow();
        QTRY_COMPARE(taken().value(today).toObject(), (QJsonObject{ { "discover.open", 3 } }));
        QCOMPARE(sentSince(from), (QJsonArray{ day("2026-12-01", { { "discover.open", 3 } }) }));

        // Nothing new: the day does not go again.
        from = account.bundles.size();
        later.sendNow();
        QTest::qWait(100);
        QVERIFY(sentSince(from).isEmpty());

        // Away from the service for weeks. The day it has is let go of once it is more than a week old; the day it
        // never had stays, however old.
        account.offlineAs(who);
        today = "2026-12-05";
        PortalAccount::PlayLedger::count("search.used");
        today = "2026-12-20";
        PortalAccount::PlayLedger::count("discover.open");
        QCOMPARE(uses().keys(), (QStringList{ "2026-12-05", "2026-12-20" }));
        QVERIFY(!taken().contains("2026-12-01"));

        // Back: both go, oldest first, and the old one is let go of once taken.
        from = account.bundles.size();
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } });
        later.sendNow();
        QTRY_COMPARE(uses().keys(), (QStringList{ "2026-12-20" }));
        QCOMPARE(sentSince(from), (QJsonArray{ day("2026-12-05", { { "search.used", 1 } }), day("2026-12-20", { { "discover.open", 1 } }) }));
        QCOMPARE(taken().keys(), (QStringList{ "2026-12-20" }));

        // Every round of a day said the same mark, and no two days share one.
        QCOMPARE(parts.keys(), (QStringList{ "2026-12-01", "2026-12-05", "2026-12-20" }));
        QSet<QString> marks;
        for (const QSet<QString>& ofDay : std::as_const(parts)) {
            QCOMPARE(ofDay.size(), 1);
            QCOMPARE(ofDay.constBegin()->size(), 8);
            marks.unite(ofDay);
        }
        QCOMPARE(marks.size(), 3);
    }

    // No jar is added to the game unless it is the one this launcher was built with: not one with the agent's name
    // next to the launcher, not one in its jars folder that is anything else, for the account's own player with
    // statistics on and the service allowing it.
    void neverAddsAnUncheckedAgent()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::Later later(&account);
        PortalAccount::PlayStats stats(&account, &later);
        stats.setAgentAllowed([](const PortalAccount::Game&) { return true; });
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } });
        const QDir program(QCoreApplication::applicationDirPath());
        PutFor beside(program.filePath("portal-stats-agent.jar"), "PK\x03\x04 not the agent");
        PutFor inJars(program.filePath("jars/portal-stats-agent.jar"), "PK\x03\x04 not the agent either");
        QString why;
        QVERIFY(stats.agentArgument(who, known(), false, 21, &why).isEmpty());
        QVERIFY2(why.contains("portal-stats-agent.jar"), qPrintable(why));
        QVERIFY(stats.agentArgument("069a79f4-44e9-4726-a5be-fca90e38aaf5", known(), false, 21).isEmpty());
        // the very jar the launcher ships, but next to the program rather than in its jars folder
        PutFor shipped(program.filePath("portal-stats-agent.jar"), shippedAgent());
        QVERIFY(stats.agentArgument(who, known(), false, 21).isEmpty());
    }

    // The jar this launcher was built with, in its jars folder, is added; and then only as everything else allows.
    void addsThePinnedAgent()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const QString jar = QDir(QCoreApplication::applicationDirPath()).filePath("jars/portal-stats-agent.jar");
        QVERIFY(PortalAccount::StatsAgent::isShipped(shippedAgent()));
        PutFor pinned(jar, shippedAgent());
        const QString added = "-javaagent:" + QDir::toNativeSeparators(jar) + "=mc=1.21.1,loader=neoforge";
        {
            FakeAccount account(dir.filePath("box.json"));
            PortalAccount::Later later(&account);
            PortalAccount::PlayStats stats(&account, &later);
            account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } });
            QString why = "unchanged";
            QCOMPARE(stats.agentArgument(who, known(), false, 21, &why), added);
            QCOMPARE(why, QString());
            QCOMPARE(stats.agentArgument("069a79f4-44e9-4726-a5be-fca90e38aaf5", known(), false, 8), added);
            // another player, an instance that says no, a Java it is not checked on
            QVERIFY(stats.agentArgument("11111111111111111111111111111111", known(), false, 21).isEmpty());
            QVERIFY(stats.agentArgument(who, known(), true, 21, &why).isEmpty());
            QVERIFY2(why.contains("No Portal agent"), qPrintable(why));
            QVERIFY(stats.agentArgument(who, known(), false, 26, &why).isEmpty());
            QVERIFY2(why.contains("Java 26"), qPrintable(why));
            // a game nobody played it with
            QVERIFY(stats.agentArgument(who, older(), false, 8, &why).isEmpty());
            QVERIFY2(why.contains("not played"), qPrintable(why));
            // the service holds it back from this one game, and lets it in again
            PortalAccount::StatsAgent::hear(account, QJsonObject{ { "t", "hello" }, { "statsAgentOff", QJsonArray{ "neoforge 1.21.1" } } });
            QVERIFY(stats.agentArgument(who, known(), false, 21).isEmpty());
            PortalAccount::StatsAgent::hear(account, QJsonObject{ { "t", "statsAgent" }, { "on", true }, { "off", QJsonArray{ "forge 1.20.1" } } });
            QCOMPARE(stats.agentArgument(who, known(), false, 21), added);
            // the service holds it back: from its next hello on, and on this PC until it says otherwise
            PortalAccount::StatsAgent::hear(account, QJsonObject{ { "t", "hello" }, { "statsAgent", false } });
            QVERIFY(stats.agentArgument(who, known(), false, 21, &why).isEmpty());
            QVERIFY2(why.contains("service"), qPrintable(why));
        }
        {
            // the launcher started again, with no line to the service: still held back
            FakeAccount account(dir.filePath("box.json"));
            PortalAccount::Later later(&account);
            PortalAccount::PlayStats stats(&account, &later);
            account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } });
            QVERIFY(stats.agentArgument(who, known(), false, 21).isEmpty());
            PortalAccount::StatsAgent::hear(account, QJsonObject{ { "t", "hello" } });
            QCOMPARE(stats.agentArgument(who, known(), false, 21), added);
            // statistics switched off
            account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", false } } } });
            QVERIFY(stats.agentArgument(who, known(), false, 21).isEmpty());
        }
    }

    // The admin's switch reaches a launcher whose line stays open for days: the service sends it to every open line
    // the moment it is flipped, as {t:"statsAgent", on}, and the next launch goes by it. The service's own shapes.
    void killSwitchOnAnOpenLine()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const QString jar = QDir(QCoreApplication::applicationDirPath()).filePath("jars/portal-stats-agent.jar");
        PutFor pinned(jar, shippedAgent());
        const QString added = "-javaagent:" + QDir::toNativeSeparators(jar) + "=mc=1.21.1,loader=neoforge";
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::Later later(&account);
        PortalAccount::PlayStats stats(&account, &later);
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } });
        PortalAccount::StatsAgent::hear(account, QJsonObject{ { "t", "hello" }, { "statsAgent", true } });
        QCOMPARE(stats.agentArgument(who, known(), false, 21), added);
        PortalAccount::StatsAgent::hear(account, QJsonObject{ { "t", "statsAgent" }, { "on", false } });
        QString why;
        QVERIFY(stats.agentArgument(who, known(), false, 21, &why).isEmpty());
        QVERIFY2(why.contains("service"), qPrintable(why));
        // other messages on the line change nothing
        PortalAccount::StatsAgent::hear(account, QJsonObject{ { "t", "pace" }, { "on", true } });
        QVERIFY(stats.agentArgument(who, known(), false, 21).isEmpty());
        PortalAccount::StatsAgent::hear(account, QJsonObject{ { "t", "statsAgent" }, { "on", true } });
        QCOMPARE(stats.agentArgument(who, known(), false, 21), added);
        PortalAccount::StatsAgent::hear(account, QJsonObject{ { "t", "statsAgent" }, { "on", false } });
        QVERIFY(stats.agentArgument(who, known(), false, 21).isEmpty());
        // a hello with no word on the agent lets it in
        PortalAccount::StatsAgent::hear(account, QJsonObject{ { "t", "hello" } });
        QCOMPARE(stats.agentArgument(who, known(), false, 21), added);
    }

    // A signed-in account starts with statistics on; one the player switched off stays off.
    void startsWithStatisticsOn()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::Later later(&account);
        PortalAccount::PlayStats stats(&account, &later);
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{} } });
        QCOMPARE(account.box().note(who, "stats:on").toBool(false), true);
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", false }, { "statsChosen", true } } } });
        QCOMPARE(account.box().note(who, "stats:on").toBool(true), false);
    }

    // "Help make Portal better": nothing of the kind is kept or sent until somebody answers, whatever the year says.
    void helpsOnlyAfterAYes()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const auto said = [](bool year, const QJsonValue& help) { return QJsonObject{ { "prefs", QJsonObject{ { "stats", year }, { "help", help } } } }; };
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        stats.ledger()->setSetup(QJsonObject{ { "osBuild", "Windows 11 Home" }, { "ramGb", 16 } });
        qint64 clock = 5000;
        stats.setClock([&clock] { return clock; });
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        game.loader = "Fabric";
        const auto crash = [&](const QString& instance) {
            PortalAccount::PlayStats::Launch launch;
            launch.memoryMb = 4096;
            launch.java = 21;
            stats.started(instance, game, dir.path());
            stats.launched(instance, launch);
            stats.gameUp(instance);
            clock += 60 * 1000;
            stats.exited(instance, 1, false, true);
            stats.stopped(instance, true);
        };
        const auto sent = [&account](const QString& part) {
            return std::any_of(account.bundles.cbegin(), account.bundles.cend(), [&part](const QJsonObject& one) { return one.contains(part); });
        };

        QSignalSpy rounds(&later, &PortalAccount::Later::sent);

        // Nobody has answered: the session is kept for the year, without that it crashed or what it ran with.
        account.signIn(who, said(true, QJsonValue::Null));
        QVERIFY(stats.helpAnswer().isNull());
        PortalAccount::PlayLedger::count("discover.open");
        crash("one");
        const QStringList ofACrash = account.box().note(who, "stats:waiting").toArray().at(0).toObject().keys();
        later.sendNow();
        // Until the first round is answered, no second one goes out.
        QTRY_COMPARE(rounds.size(), 1);
        QCOMPARE(account.plays.size(), 1);
        const QJsonObject play = account.plays.at(0).toObject();
        QCOMPARE(play.value("pack").toString(), QString("Cobblestone Nights"));
        for (const char* key : { "crashed", "crash", "ended", "fixed", "memoryMb", "java" })
            QVERIFY2(!play.contains(key), key);
        // Nor does what is missing tell which one crashed: a session that ended well has the same fields.
        stats.started("well", game, dir.path());
        stats.launched("well", [] {
            PortalAccount::PlayStats::Launch launch;
            launch.memoryMb = 4096;
            launch.java = 21;
            return launch;
        }());
        stats.gameUp("well");
        // Not even on this PC, while the game is up.
        const QJsonObject open = account.box().note(who, "stats:open").toObject();
        QCOMPARE(open.size(), 1);
        QVERIFY(!open.begin().value().toObject().contains("memoryMb") && !open.begin().value().toObject().contains("java"));
        clock += 60 * 1000;
        stats.exited("well", 0, false, false);
        stats.stopped("well", false);
        const QJsonArray waiting = account.box().note(who, "stats:waiting").toArray();
        QCOMPARE(waiting.size(), 1);
        QCOMPARE(waiting.at(0).toObject().keys(), ofACrash);
        QVERIFY(!sent("uses") && !sent("setup") && !sent("crashes"));
        QVERIFY(account.box().note(who, "stats:uses").toObject().isEmpty());

        // A yes with the year off: use, the PC, and a crash by itself, which says nothing about what was played.
        account.bundles.clear();
        account.plays = {};
        account.signIn(who, said(false, true));
        QCOMPARE(stats.helpAnswer(), QJsonValue(true));
        PortalAccount::PlayLedger::count("discover.open");
        crash("two");
        const QJsonArray alone = account.box().note(who, "help:crashes").toArray();
        QCOMPARE(alone.size(), 1);
        QCOMPARE(alone.at(0).toObject().value("minecraft").toString(), QString("1.21.1"));
        QVERIFY(!QJsonDocument(alone).toJson().contains("Cobblestone"));
        later.sendNow();
        QTRY_VERIFY(sent("uses") && sent("setup") && sent("crashes"));
        QTRY_VERIFY(account.box().note(who, "help:crashes").toArray().isEmpty());
        QVERIFY(account.plays.isEmpty() && !sent("worlds") && !sent("instances"));

        // No: what waited goes with it, and nothing more is counted.
        PortalAccount::PlayLedger::count("discover.open");
        QVERIFY(!account.box().note(who, "stats:uses").toObject().isEmpty());
        account.signIn(who, said(true, false));
        QVERIFY(account.box().note(who, "stats:uses").toObject().isEmpty());
        PortalAccount::PlayLedger::count("discover.open");
        QVERIFY(account.box().note(who, "stats:uses").toObject().isEmpty());
        QCOMPARE(account.box().note(who, "stats:on").toBool(false), true);
    }

    // Somebody who signed in, helps, and has not played yet: their PC goes by itself, once, and again when it changes.
    void sendsThePcBeforeAnyGame()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const auto said = [](const QString& pc, const QJsonValue& help = true) {
            return QJsonObject{ { "pc", pc }, { "prefs", QJsonObject{ { "stats", false }, { "help", help }, { "names", QJsonValue::Null } } } };
        };
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        stats.ledger()->setSetup(QJsonObject{ { "osBuild", "Windows 11 Home" }, { "ramGb", 16 }, { "displays", 1 }, { "scale", 1 } });
        stats.ledger()->setParts(partsOf({ PortalAccount::GraphicsCard{ "NVIDIA GeForce RTX 3080", "e4f5" } }));
        const auto setups = [&account] {
            QList<QJsonObject> out;
            for (const QJsonObject& one : std::as_const(account.bundles)) {
                if (one.contains("setup"))
                    out.append(one.value("setup").toObject());
            }
            return out;
        };
        QSignalSpy rounds(&later, &PortalAccount::Later::sent);
        // Nobody has answered: nothing about the PC goes.
        account.signIn(who, said("", QJsonValue::Null));
        later.sendNow();
        QTest::qWait(50);
        QVERIFY(setups().isEmpty());

        account.signIn(who, said(""));
        later.nudge();
        QTRY_COMPARE(setups().size(), 1);
        const QJsonObject first = setups().first();
        QCOMPARE(first.value("osBuild").toString(), QString("Windows 11 Home"));
        QCOMPARE(first.value("tag").toString().isEmpty(), false);
        // Their yes was to words that name no hardware.
        QVERIFY(!first.contains("cpu") && !first.contains("gpus"));
        QVERIFY(stats.namesUnasked());
        QVERIFY(account.plays.isEmpty());

        // The service has it, whatever the copy of the account here says; and so it does after a restart.
        QTRY_VERIFY(!rounds.isEmpty());
        later.sendNow();
        QTest::qWait(50);
        account.signIn(who, said(""));
        later.sendNow();
        QTest::qWait(50);
        account.signIn(who, said(first.value("tag").toString()));
        later.sendNow();
        QTest::qWait(50);
        QCOMPARE(setups().size(), 1);

        // More memory: it goes again.
        stats.ledger()->setSetup(QJsonObject{ { "osBuild", "Windows 11 Home" }, { "ramGb", 32 }, { "displays", 1 }, { "scale", 1 } });
        later.sendNow();
        QTRY_COMPARE(setups().size(), 2);
        QCOMPARE(setups().last().value("ramGb").toInt(), 32);
        QTest::qWait(20);

        // No, which takes it off the service, and yes again: it is not taken for sent.
        account.signIn(who, said(first.value("tag").toString(), false));
        account.signIn(who, said(first.value("tag").toString()));
        later.sendNow();
        QTRY_COMPARE(setups().size(), 3);
    }

    // The names of the processor and the graphics cards: after a yes to words that name them, and gone with a no.
    void namesHardwareOnlyAfterAYesToThat()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const auto said = [](const QJsonValue& help, const QJsonValue& names) {
            return QJsonObject{ { "pc", "" }, { "prefs", QJsonObject{ { "stats", false }, { "help", help }, { "names", names } } } };
        };
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        PortalAccount::PlayLedger* ledger = stats.ledger();
        ledger->setSetup(QJsonObject{ { "osBuild", "Windows 11 Home" }, { "ramGb", 16 } });
        ledger->setParts(partsOf({ PortalAccount::GraphicsCard{ "NVIDIA GeForce RTX 3080", "e4f5" }, PortalAccount::GraphicsCard{ "AMD Radeon Graphics", "f0a1" } }));
        const auto last = [&account] {
            return std::find_if(account.calls.crbegin(), account.calls.crend(), [](const FakeAccount::Call& one) { return one.verb == "PATCH"; })->body;
        };
        const auto lastSetup = [&account] {
            QJsonObject out;
            for (const QJsonObject& one : std::as_const(account.bundles)) {
                if (one.contains("setup"))
                    out = one.value("setup").toObject();
            }
            return out;
        };
        const QString words = "Ryzen|GeForce|Radeon";
        const auto namedAnywhere = [&] {
            QByteArray all;
            for (const FakeAccount::Call& one : std::as_const(account.calls))
                all += QJsonDocument(one.body).toJson();
            return QString::fromUtf8(all).contains(QRegularExpression(words));
        };

        // A yes from before: helped with, but nothing is named, not even in what waits on this PC.
        account.signIn(who, said(true, QJsonValue::Null));
        QVERIFY(stats.namesUnasked());
        QVERIFY(stats.namesAnswer().isNull());
        ledger->usedCard(who, "NVIDIA GeForce RTX 3080");
        ledger->start(who, QJsonObject{ { "id", "11111111-aaaa" }, { "gpu", "NVIDIA GeForce RTX 3080" }, { "ended", "closed" } });
        later.sendNow();
        QTRY_VERIFY(!lastSetup().isEmpty());
        QTest::qWait(50);
        QVERIFY(!namedAnywhere());
        QVERIFY(!QString::fromUtf8(QJsonDocument(account.box().note(who, "help:starts").toArray()).toJson()).contains(QRegularExpression(words)));

        // Yes to the names, and that alone is told. They go once the account has it.
        stats.answerNames(true);
        QCOMPARE(stats.namesAnswer(), QJsonValue(true));
        QVERIFY(!stats.namesUnasked());
        QTRY_COMPARE(account.count("PATCH", "/me"), 1);
        QCOMPARE(last(), (QJsonObject{ { "names", true } }));
        QTRY_VERIFY(!account.box().note(who, "names:answer").isBool());
        account.signIn(who, said(true, true));
        ledger->usedCard(who, "NVIDIA GeForce RTX 3080");
        later.sendNow();
        QTRY_COMPARE(lastSetup().value("cpu").toString(), QString("AMD Ryzen 7 5800X"));
        QCOMPARE(lastSetup().value("gpus").toArray(),
                 (QJsonArray{ QJsonObject{ { "name", "NVIDIA GeForce RTX 3080" }, { "used", true } }, QJsonObject{ { "name", "AMD Radeon Graphics" } } }));
        QTest::qWait(20);

        // No to the names: nothing that waits has one, and the PC goes again without them.
        account.holdLater = true;
        ledger->start(who, QJsonObject{ { "id", "22222222-bbbb" }, { "gpu", "NVIDIA GeForce RTX 3080" }, { "ended", "closed" } });
        QVERIFY(QJsonDocument(account.box().note(who, "help:starts").toArray()).toJson().contains("GeForce"));
        stats.answerNames(false);
        QVERIFY(!QJsonDocument(account.box().note(who, "help:starts").toArray()).toJson().contains("GeForce"));
        QTRY_COMPARE(last(), (QJsonObject{ { "names", false } }));
        account.signIn(who, said(true, false));
        QCOMPARE(stats.namesAnswer(), QJsonValue(false));
        QCOMPARE(stats.helpAnswer(), QJsonValue(true));

        // No to all of it takes the names along, and the question itself answers both.
        QTRY_VERIFY(!account.box().note(who, "names:answer").isBool());
        stats.answerHelp(false, true);
        QTRY_COMPARE(last(), (QJsonObject{ { "help", false } }));
        QVERIFY(stats.namesAnswer().isNull());
        QTRY_VERIFY(!account.box().note(who, "help:answer").isBool());
        account.signIn(who, said(false, QJsonValue::Null));
        stats.answerNames(true);
        QVERIFY2(stats.namesAnswer().isNull(), "names alone are no yes to the rest");
        stats.answerHelp(true, true);
        QTRY_COMPARE(last(), (QJsonObject{ { "help", true }, { "names", true } }));
    }

    // Each start once, with how it ended, and how far somebody got who has not played yet.
    void countsEachStart()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const QJsonObject said{ { "pc", "" }, { "prefs", QJsonObject{ { "stats", false }, { "help", true }, { "names", QJsonValue::Null } } } };
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        stats.ledger()->setSetup(QJsonObject{ { "ramGb", 16 } });
        qint64 clock = 5000;
        stats.setClock([&clock] { return clock; });
        account.signIn(who, said);
        account.holdLater = true;
        const auto waiting = [&] { return account.box().note(who, "help:starts").toArray(); };
        const auto steps = [&] { return account.box().note(who, "help:steps").toObject(); };

        // Changed their mind: no start, but it is known that they pressed Play.
        stats.started("one", known(), dir.path());
        stats.stopped("one", false, "cancelled");
        QVERIFY(waiting().isEmpty());
        QVERIFY(steps().contains("play") && !steps().contains("up"));
        QCOMPARE(steps().value("stopped").toString(), QString("cancelled"));

        // No Java for it.
        stats.started("one", known(), dir.path());
        stats.stopped("one", false, "java");
        QCOMPARE(waiting().size(), 1);
        QCOMPARE(waiting().at(0).toObject().value("ended").toString(), QString("failed"));
        QCOMPARE(steps().value("stopped").toString(), QString("java"));

        // It comes up, and is closed.
        PortalAccount::PlayStats::Launch launch;
        launch.memoryMb = 4096;
        launch.java = 21;
        stats.started("one", known(), dir.path());
        stats.launched("one", launch);
        stats.gameUp("one");
        clock += 10 * 60 * 1000;
        stats.exited("one", 0, false, false);
        stats.stopped("one", false);
        QCOMPARE(waiting().size(), 2);
        const QJsonObject good = waiting().at(1).toObject();
        QCOMPARE(good.value("ended").toString(), QString("closed"));
        QCOMPARE(good.value("minecraft").toString(), QString("1.21.1"));
        QCOMPARE(good.value("loader").toString(), QString("neoforge"));
        QCOMPARE(good.value("memoryMb").toInt(), 4096);
        QCOMPARE(good.value("java").toInt(), 21);
        QCOMPARE(good.value("ramGb").toInt(), 16);
        // Nothing of what was played.
        QVERIFY(!QJsonDocument(good).toJson().contains("Cobblestone"));
        QVERIFY(good.value("id").toString() != waiting().at(0).toObject().value("id").toString());
        QVERIFY(steps().contains("up") && !steps().contains("stopped"));

        // And one that crashed.
        stats.started("one", known(), dir.path());
        stats.launched("one", launch);
        stats.gameUp("one");
        clock += 60 * 1000;
        stats.exited("one", 1, false, true);
        stats.stopped("one", true);
        QCOMPARE(waiting().at(2).toObject().value("ended").toString(), QString("crashed"));
        QVERIFY2(!steps().contains("stopped"), "they have played by now");

        // All of them go, each once.
        account.holdLater = false;
        account.signIn(who, said);
        QTRY_VERIFY((later.sendNow(), waiting().isEmpty()));
        QStringList ids;
        for (const QJsonObject& one : std::as_const(account.bundles)) {
            for (const auto& start : one.value("starts").toArray())
                ids.append(start.toObject().value("id").toString());
        }
        QCOMPARE(ids.size(), 3);
        QCOMPARE(QSet<QString>(ids.cbegin(), ids.cend()).size(), 3);

        // No: what waits goes with it.
        account.holdLater = true;
        stats.started("one", known(), dir.path());
        stats.stopped("one", false, "java");
        QCOMPARE(waiting().size(), 1);
        account.signIn(who, QJsonObject{ { "pc", "" }, { "prefs", QJsonObject{ { "stats", true }, { "help", false } } } });
        QVERIFY(waiting().isEmpty() && steps().isEmpty());
    }

    // Somebody who said yes after they had played has played, since when they did. A game that died while it started, and
    // the hours an imported instance brings along, are no game that came up.
    void knowsWhoHadPlayedBefore()
    {
        using Portal::Home::Session;
        using PortalAccount::PlayLedger;
        const qint64 t = 1'790'000'000'000;
        const qint64 now = t + 100'000;
        QCOMPARE(PlayLedger::firstUp({}, now), qint64(0));
        for (const QString& ended : { QString("crashed"), QString("killed"), QString() })
            QCOMPARE(PlayLedger::firstUp({ Session{ "a", t, 8, ended, {}, {} } }, now), qint64(0));
        QCOMPARE(PlayLedger::firstUp({ Session{ "a", t, 8, "crashed", {}, {} }, Session{ "a", t + 9000, 600, "crashed", {}, {} }, Session{ "b", t + 5000, 20, "closed", {}, {} } }, now), t + 5000);
        // The clock stood in 2000, and once in a year to come.
        QCOMPARE(PlayLedger::firstUp({ Session{ "a", 946'684'800'000, 600, "closed", {}, {} }, Session{ "a", t, 600, "closed", {}, {} }, Session{ "a", now + 1, 600, "closed", {}, {} } }, now), t);

        const QString who("069a79f444e94726a5befca90e38aaf5");
        const QJsonObject said{ { "pc", "" }, { "prefs", QJsonObject{ { "stats", true }, { "help", true }, { "names", QJsonValue::Null } } } };
        const auto stepsAfter = [&](qint64 first, bool died, const QJsonObject& had = {}, qint64 gaveUpAfter = 0) {
            qint64 clock = 5000;
            QTemporaryDir dir;
            FakeAccount account(dir.filePath("box.json"));
            PortalAccount::Later later(&account);
            later.setSpread(0, 0);
            PortalAccount::PlayStats stats(&account, &later);
            stats.ledger()->setSetup(QJsonObject{ { "ramGb", 16 } });
            stats.ledger()->setParts(partsOf({}));
            // The history knows of a first game that died only once that game is over.
            bool over = !died;
            stats.ledger()->setFirstPlayed([first, &over] { return over ? first : 0; });
            account.signIn(who, said);
            if (!had.isEmpty())
                account.box().setNote(who, "help:steps", had);
            if (died) {
                stats.started("one", known(), dir.path());
                stats.stopped("one", false, "crash");
                over = true;
            }
            if (gaveUpAfter > 0) {
                stats.setClock([&clock] { return clock; });
                stats.started("one", known(), dir.path());
                stats.launched("one", {});
                stats.gameUp("one");
                clock += gaveUpAfter;
                stats.exited("one", 0, true, false);
                stats.stopped("one", false);
            }
            later.sendNow();
            QTest::qWait(50);
            return account.box().note(who, "help:steps").toObject();
        };
        const double day = 1.79e12;
        QJsonObject steps = stepsAfter(static_cast<qint64>(day), false);
        QCOMPARE(steps.value("up").toDouble(), day);
        QCOMPARE(steps.value("play").toDouble(), day);
        QVERIFY(!stepsAfter(0, false).contains("up"));
        // A step noted while the clock stood in 2000 gets a moment the service takes, and the good one keeps its own.
        steps = stepsAfter(0, false, QJsonObject{ { "play", 946684800000.0 }, { "up", day } });
        QVERIFY(steps.value("play").toDouble() > day);
        QCOMPARE(steps.value("up").toDouble(), day);
        // The clock is a week behind just now: what was right stays.
        const double ahead = static_cast<double>(QDateTime::currentMSecsSinceEpoch()) + 7 * 86400000.0;
        QCOMPARE(stepsAfter(0, false, QJsonObject{ { "play", day }, { "up", ahead } }).value("up").toDouble(), ahead);
        // No window yet, and they pressed Stop. After a while it was up, also when nobody saw the window come.
        steps = stepsAfter(0, false, {}, 30 * 1000);
        QVERIFY(steps.contains("play") && !steps.contains("up"));
        QCOMPARE(steps.value("stopped").toString(), QString("cancelled"));
        QVERIFY(stepsAfter(0, false, {}, 10 * 60 * 1000).contains("up"));
        // What Portal saw itself stands: the first game died, whatever the history says by now.
        steps = stepsAfter(static_cast<qint64>(day), true);
        QCOMPARE(steps.value("stopped").toString(), QString("crash"));
        QVERIFY(!steps.contains("up"));
    }

    // A PC that goes off takes the game and the launcher along: the start is still counted, once, and as what it was.
    void countsTheStartThatTookThePcDown()
    {
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const QJsonObject said{ { "pc", "" }, { "prefs", QJsonObject{ { "stats", false }, { "help", true }, { "names", true } } } };
        const auto play = [&](PortalAccount::PlayStats& stats, const QString& folder) {
            stats.ledger()->setParts(partsOf({ { "NVIDIA GeForce RTX 3080", {} }, { "AMD Radeon Graphics", {} } }));
            // The last game ran on this one. That says nothing about a game nobody could look at.
            stats.ledger()->usedCard(who, "NVIDIA GeForce RTX 3080");
            PortalAccount::PlayStats::Launch launch;
            launch.memoryMb = 4096;
            stats.started("one", known(), folder);
            stats.launched("one", launch);
            stats.gameUp("one");
            stats.mark();
        };
        // The PC went off; the launcher was closed and the game played on; the launcher alone went down.
        for (const QString& how : { QString("pc"), QString("closed"), QString("launcher") }) {
            QTemporaryDir dir;
            {
                FakeAccount account(dir.filePath("box.json"));
                PortalAccount::Later later(&account);
                PortalAccount::PlayStats stats(&account, &later);
                account.signIn(who, said);
                account.holdLater = true;
                // Long before this PC was last switched on, or just now.
                if (how != "launcher")
                    stats.setWall([] { return QDateTime::currentMSecsSinceEpoch() - qint64(60) * 24 * 3600 * 1000; });
                play(stats, dir.path());
                if (how == "closed")
                    QVERIFY(QMetaObject::invokeMethod(qApp, "aboutToQuit"));
                QCOMPARE(account.box().note(who, "help:openStarts").toObject().size(), 1);
                QVERIFY(account.box().note(who, "help:starts").toArray().isEmpty());
                account.box().flush();
            }
            FakeAccount account(dir.filePath("box.json"));
            account.offlineAs(who);
            PortalAccount::Later later(&account);
            QString id;
            for (int run = 0; run < 2; ++run) {
                PortalAccount::PlayStats stats(&account, &later);
                const QJsonArray starts = account.box().note(who, "help:starts").toArray();
                QCOMPARE(starts.size(), 1);
                const QJsonObject one = starts.at(0).toObject();
                QCOMPARE(one.value("ended").toString(), how == "pc" ? QString("down") : QString());
                QVERIFY(!one.contains("left"));
                QCOMPARE(one.value("memoryMb").toInt(), 4096);
                QCOMPARE(one.value("cpu").toString(), QString("AMD Ryzen 7 5800X"));
                QVERIFY(!one.contains("gpu"));
                QVERIFY(account.box().note(who, "help:openStarts").toObject().isEmpty());
                QVERIFY(account.box().note(who, "help:steps").toObject().contains("up"));
                QVERIFY(id.isEmpty() || id == one.value("id").toString());
                id = one.value("id").toString();
            }
        }
    }

    // Up to 1.7.10 the game counts blocks and items by number, and keeps some counts as { "value": n }.
    void readsTheNumbersOfOldGames()
    {
        const QJsonObject flat{ { "stat.mineBlock.1", 5 }, { "stat.mineBlock.56", QJsonObject{ { "value", 3 } } }, { "stat.useItem.278", 2 },
                                { "stat.mineBlock.4000", 9 }, { "stat.jump", 7 }, { "achievement.openInventory", 1 },
                                { "achievement.exploreAllBiomes", QJsonObject{ { "value", 0 }, { "progress", QJsonArray() } } } };
        const QJsonObject modern = PortalAccount::modernStats(flat, PortalAccount::OldStats::idsFor(flat));
        const auto count = [&modern](const char* kind, const char* item) { return modern.value(kind).toObject().value(item).toInt(); };
        QCOMPARE(count("minecraft:mined", "minecraft:stone"), 5);
        QCOMPARE(count("minecraft:mined", "minecraft:diamond_ore"), 3);
        QCOMPARE(count("minecraft:used", "minecraft:diamond_pickaxe"), 2);
        QCOMPARE(count("minecraft:custom", "minecraft:jump"), 7);
        // A number nobody can name is left out rather than shown as one.
        QCOMPARE(modern.value("minecraft:mined").toObject().size(), 2);
        QCOMPARE(PortalAccount::OldStats::achievementsIn(flat), (QStringList{ "achievement:open_inventory" }));
        // The names were in use from 1.8 on: nothing to look up, and nothing is opened for it.
        QVERIFY(PortalAccount::OldStats::idsFor(QJsonObject{ { "stat.mineBlock.minecraft.stone", 5 } }).isEmpty());
    }

    // A plain name, or none: nothing that could be a serial number, an address, or a person.
    void namesPartsPlainly()
    {
        const QList<QPair<QString, QString>> parts{
            { "AMD Ryzen 7 5800X 8-Core Processor             ", "AMD Ryzen 7 5800X" },
            { "Intel(R) Core(TM) i7-8700K CPU @ 3.70GHz", "Intel Core i7-8700K" },
            { "12th Gen Intel(R) Core(TM) i5-12400F", "Intel Core i5-12400F" },
            { "AMD Ryzen 5 5600G with Radeon Graphics", "AMD Ryzen 5 5600G" },
            { "Apple M2 Pro", "Apple M2 Pro" },
            { "NVIDIA GeForce RTX 3080", "NVIDIA GeForce RTX 3080" },
            { "GeForce GTX 1060 6GB/PCIe/SSE2", "NVIDIA GeForce GTX 1060 6GB" },
            { "AMD Radeon(TM) Graphics", "AMD Radeon Graphics" },
            { "Intel(R) UHD Graphics 630", "Intel UHD Graphics 630" },
            { "", "" },
            { "Unknown", "" },
            { "DESKTOP-7QK2LMN", "" },
            { "NVIDIA GPU-1f2e3d4c5b6a", "" },
            { "Intel 192837465", "" },
            { "Tinsley's graphics card", "" },
        };
        for (const auto& [raw, plain] : parts)
            QCOMPARE(PortalAccount::plainPart(raw), plain);
        QCOMPARE(PortalAccount::adapterOf("pid_4_luid_0x00000000_0x0000E4F5_phys_0"), QString("e4f5"));
        QCOMPARE(PortalAccount::adapterOf("pid_4"), QString());
    }

    // Linux: the cards by what the system has them under, NVIDIA's own driver first, then the lists of names.
    void findsTheCardsOfLinux()
    {
#ifdef Q_OS_WIN
        QSKIP("a PCI slot has colons in its name, which no folder on Windows can have");
#endif
        QTemporaryDir dir;
        const auto put = [&dir](const QString& path, const QByteArray& text) {
            const QString full = dir.filePath(path);
            QDir().mkpath(QFileInfo(full).absolutePath());
            QFile file(full);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        };
        const auto card = [&put](const QString& slot, const char* kind, const char* vendor, const char* device, const char* revision) {
            const QString at = "sys/bus/pci/devices/" + slot + "/";
            put(at + "class", kind);
            put(at + "vendor", vendor);
            put(at + "device", device);
            put(at + "revision", revision);
        };
        card("0000:00:02.0", "0x030000\n", "0x8086\n", "0x3e92\n", "0x00\n");
        card("0000:01:00.0", "0x030000\n", "0x10de\n", "0x2206\n", "0xa1\n");
        card("0000:02:00.0", "0x030000\n", "0x1002\n", "0x73bf\n", "0xc1\n");
        card("0000:03:00.0", "0x020000\n", "0x8086\n", "0x15bc\n", "0x00\n");
        put("proc/driver/nvidia/gpus/0000:01:00.0/information", "Model: \t\t NVIDIA GeForce RTX 3080\nGPU UUID: \t GPU-1f2e3d4c\n");
        put("amdgpu.ids", "# a list\n1.0.0\n73BF,\tC1,\tAMD Radeon RX 6800 XT\n");
        put("pci.ids", "# a list\n8086  Intel Corporation\n\t3e92  CoffeeLake-S GT2 [UHD Graphics 630]\n");
        const auto cards = PortalAccount::cardsOfLinux(dir.filePath("sys"), dir.filePath("proc"), { dir.filePath("amdgpu.ids") }, { dir.filePath("pci.ids") });
        QCOMPARE(cards.size(), 3);
        QCOMPARE(cards.at(0).name, QString("Intel UHD Graphics 630"));
        QCOMPARE(cards.at(1).name, QString("NVIDIA GeForce RTX 3080"));
        QCOMPARE(cards.at(2).name, QString("AMD Radeon RX 6800 XT"));
    }

    // An answer from setup, before anybody is signed in: it waits, counts for nothing yet, and is told once.
    void anAnswerWaitsForTheAccount()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        qint64 clock = 5000;
        stats.setClock([&clock] { return clock; });
        QSignalSpy changed(&stats, &PortalAccount::PlayStats::helpChanged);
        QVERIFY(stats.helpAnswer().isNull());
        stats.answerHelp(true, true);
        QCOMPARE(stats.helpAnswer(), QJsonValue(true));
        QVERIFY(changed.size() > 0);
        QCOMPARE(account.count("PATCH", "/me"), 0);

        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", QJsonValue::Null } } } });
        QTRY_COMPARE(account.count("PATCH", "/me"), 1);
        QCOMPARE(std::find_if(account.calls.cbegin(), account.calls.cend(), [](const FakeAccount::Call& one) { return one.verb == "PATCH"; })->body,
                 (QJsonObject{ { "help", true } }));
        QVERIFY(!account.box().note("pc", "help:answer").isBool());
        QTRY_VERIFY(!account.box().note(who, "help:answer").isBool());
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } });
        QCOMPARE(stats.helpAnswer(), QJsonValue(true));
        QCOMPARE(account.count("PATCH", "/me"), 1);

        // Changed twice in a row: the last one is what the account hears last.
        const auto last = [&account] {
            return std::find_if(account.calls.crbegin(), account.calls.crend(), [](const FakeAccount::Call& one) { return one.verb == "PATCH"; })->body;
        };
        stats.answerHelp(false, true);
        stats.answerHelp(true, true);
        QCOMPARE(stats.helpAnswer(), QJsonValue(true));
        QTRY_VERIFY(!account.box().note(who, "help:answer").isBool());
        QCOMPARE(account.count("PATCH", "/me"), 3);
        QCOMPARE(last(), (QJsonObject{ { "help", true } }));

        // Refused: the answer is kept and holds here, and is not offered again each time the account is read.
        account.refuse = true;
        stats.answerHelp(false, true);
        QTRY_COMPARE(account.count("PATCH", "/me"), 4);
        QTest::qWait(20);
        for (int i = 0; i < 5; ++i)
            account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } });
        QTest::qWait(20);
        QCOMPARE(account.count("PATCH", "/me"), 4);
        QCOMPARE(stats.helpAnswer(), QJsonValue(false));
        QVERIFY2(stats.helpWaiting(), "Settings says the service has not taken it");
        account.refuse = false;
        clock += 11 * 60 * 1000;
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } });
        QTRY_VERIFY(!account.box().note(who, "help:answer").isBool());
        QCOMPARE(last(), (QJsonObject{ { "help", false } }));
        QVERIFY(!stats.helpWaiting());

        // A service from before the question is never asked about it.
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true } } } });
        const int before = account.count("PATCH", "/me");
        stats.answerHelp(true, true);
        QTest::qWait(20);
        QCOMPARE(account.count("PATCH", "/me"), before);

        // Another person's account on this PC is asked about by nobody: it has not answered, and the answer that still
        // waits is not theirs.
        account.signIn(QString(32, 'b'), QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", QJsonValue::Null } } } });
        QVERIFY(stats.helpAnswer().isNull());
        QTest::qWait(20);
        QCOMPARE(account.count("PATCH", "/me"), before);
        // The first person's reaches their own account.
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", QJsonValue::Null } } } });
        QTRY_COMPARE(account.count("PATCH", "/me"), before + 1);
        QCOMPARE(last(), (QJsonObject{ { "help", true } }));
    }

    // One PC, two people. What one answers is never the other's, and a no is not lost on the way.
    void anAnswerStaysWithWhoeverGaveIt()
    {
        QTemporaryDir dir;
        const QString anna(32, 'a');
        const QString ben(32, 'b');
        const auto said = [](const QJsonValue& help) { return QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", help } } } }; };
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        const auto last = [&account] {
            return std::find_if(account.calls.crbegin(), account.calls.crend(), [](const FakeAccount::Call& one) { return one.verb == "PATCH"; })->body;
        };

        // Anna helps, and says no with no connection.
        account.signIn(anna, said(true));
        account.offlineAs(anna);
        QVERIFY(stats.helpKnown());
        QCOMPARE(stats.helpAnswer(), QJsonValue(true));
        stats.answerHelp(false, true);
        QCOMPARE(stats.helpAnswer(), QJsonValue(false));
        QVERIFY(stats.helpWaiting());

        // Ben is chosen next: his yes is his own.
        account.signIn(ben, said(true));
        QCOMPARE(stats.helpAnswer(), QJsonValue(true));
        QVERIFY(!stats.helpWaiting());
        QTest::qWait(20);
        QCOMPARE(account.count("PATCH", "/me"), 0);

        // Anna comes back, and her no reaches her account.
        account.signIn(anna, said(true));
        QCOMPARE(stats.helpAnswer(), QJsonValue(false));
        QTRY_COMPARE(account.count("PATCH", "/me"), 1);
        QCOMPARE(last(), (QJsonObject{ { "help", false } }));
        QTRY_VERIFY(!account.box().note(anna, "help:answer").isBool());

        // Chosen away while an answer is out: the reply is about Anna, and Ben's own goes after it.
        account.signIn(anna, said(false));
        stats.answerHelp(true, true);
        account.offlineAs(ben);
        stats.answerHelp(false, true);
        account.signIn(ben, said(true));
        QTRY_COMPARE(account.count("PATCH", "/me"), 3);
        QCOMPARE(last(), (QJsonObject{ { "help", false } }));
        QTRY_VERIFY(!account.box().note(ben, "help:answer").isBool());
        QVERIFY(!account.box().note(anna, "help:answer").isBool());

        // Answered with no account: only one that has not answered takes it, and it is used once.
        account.offlineAs({});
        stats.answerHelp(true, true);
        account.signIn(ben, said(false));
        QCOMPARE(stats.helpAnswer(), QJsonValue(false));
        QTest::qWait(20);
        QCOMPARE(account.count("PATCH", "/me"), 3);
        account.signIn(anna, said(QJsonValue::Null));
        QVERIFY(stats.helpAnswer().isNull());
        QTest::qWait(20);
        QCOMPARE(account.count("PATCH", "/me"), 3);

        // A no given with no account counts for whoever signs in, also where the service holds a yes: it holds one for
        // everybody who had statistics on before this was a question.
        account.offlineAs({});
        stats.answerHelp(false, true);
        account.offlineAs(ben);
        QCOMPARE(stats.helpAnswer(), QJsonValue(false));
        account.signIn(ben, said(true));
        QCOMPARE(stats.helpAnswer(), QJsonValue(false));
        QTRY_COMPARE(account.count("PATCH", "/me"), 4);
        QCOMPARE(last(), (QJsonObject{ { "help", false } }));
        QTRY_VERIFY(!account.box().note(ben, "help:answer").isBool());
        // What the account took is known at the next start without a connection.
        QCOMPARE(account.box().note(ben, "help:on"), QJsonValue(false));
        // Used once: the next account keeps its own.
        account.signIn(anna, said(true));
        QCOMPARE(stats.helpAnswer(), QJsonValue(true));

        // A yes for an account nobody could read yet never undoes the no it turns out to hold.
        const QString dora(32, 'd');
        const int patches = account.count("PATCH", "/me");
        account.offlineAs(dora);
        stats.answerHelp(true, true);
        QCOMPARE(stats.helpAnswer(), QJsonValue(true));
        account.signIn(dora, said(false));
        QCOMPARE(stats.helpAnswer(), QJsonValue(false));
        QTest::qWait(20);
        QCOMPARE(account.count("PATCH", "/me"), patches);

        // Nor is it anybody else's: the next account here has not answered, and stays so. Whoever gave it still has it.
        const QString eve(32, 'e');
        account.offlineAs(eve);
        stats.answerHelp(true, true);
        account.signIn(QString(32, 'f'), said(QJsonValue::Null));
        QVERIFY(stats.helpAnswer().isNull());
        QTest::qWait(20);
        QCOMPARE(account.count("PATCH", "/me"), patches);
        account.signIn(eve, said(QJsonValue::Null));
        QCOMPARE(stats.helpAnswer(), QJsonValue(true));
        QTRY_COMPARE(account.count("PATCH", "/me"), patches + 1);
        QCOMPARE(last(), (QJsonObject{ { "help", true } }));
        QTRY_VERIFY(!account.box().note(eve, "help:answer").isBool());

        // An account whose choices nobody has read yet is not asked as if it had none.
        account.offlineAs(QString(32, 'c'));
        QVERIFY(!stats.helpKnown());
    }

    // A yes from before more was sent: nothing goes until the words were on the screen here, and then it does.
    void nothingGoesBeforeTheWords()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        FakeAccount account(dir.filePath("box.json"));
        account.told = false;
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        stats.ledger()->setSetup(QJsonObject{ { "ramGb", 16 } });
        stats.ledger()->setParts(partsOf({}));
        account.signIn(who, QJsonObject{ { "pc", "" }, { "prefs", QJsonObject{ { "stats", false }, { "help", true }, { "names", QJsonValue::Null } } } });
        stats.started("one", known(), dir.path());
        stats.stopped("one", false, "java");
        QCOMPARE(account.box().note(who, "help:starts").toArray().size(), 1);
        const auto sent = [&account](const QString& section) {
            return std::any_of(account.bundles.cbegin(), account.bundles.cend(), [&section](const QJsonObject& one) { return one.contains(section); });
        };
        later.sendNow();
        QTest::qWait(50);
        QVERIFY(!sent("starts") && !sent("setup") && !sent("uses"));
        account.box().setNote(who, "help:shown", true);
        QTRY_VERIFY((later.sendNow(), sent("starts")));

        // Read with no account, then answered as somebody: the next account here has not read them.
        const QString anna(32, 'a');
        const QString ben(32, 'b');
        account.offlineAs({});
        account.box().setNote("pc", "help:shown", true);
        account.offlineAs(anna);
        stats.answerHelp(false, false);
        QVERIFY(PortalAccount::PlayLedger::told(account.box(), anna));
        QVERIFY(!PortalAccount::PlayLedger::told(account.box(), ben));
    }

    // The two switches: what goes along with `stats` never says what this PC remembers of the other one.
    void switchesOneWithoutTheOther()
    {
        using PortalAccount::Service;
        for (const QJsonValue& help : { QJsonValue(true), QJsonValue(false), QJsonValue(QJsonValue::Null) })
            QCOMPARE(Service::prefChange("stats", false, QJsonObject{ { "stats", true }, { "help", help } }),
                     (QJsonObject{ { "stats", false }, { "help", QJsonValue::Null } }));
        // a service from before the second switch
        QCOMPARE(Service::prefChange("stats", false, QJsonObject{ { "stats", true } }), (QJsonObject{ { "stats", false } }));
        QCOMPARE(Service::prefChange("presence", "nobody", QJsonObject{ { "help", true } }), (QJsonObject{ { "presence", "nobody" } }));
    }

    void saysWhatPortalHolds()
    {
        const auto what = [](const QVariantList& all, int i) { return all.at(i).toMap().value("what").toString(); };
        const QJsonObject me{ { "name", "Steve" }, { "links", QJsonArray{ QJsonObject{ { "name", "steve-mods" } } } }, { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } };
        const QJsonObject one;
        const QVariantList full = PortalAccount::heldWords(
            me, QJsonObject{ { "friends", QJsonArray{ one, one } }, { "incoming", QJsonArray{ one } }, { "blocked", QJsonArray{ one } } },
            QJsonObject{ { "sessions", QJsonArray{ one } } },
            QJsonObject{ { "documents", QJsonArray{ QJsonObject{ { "key", "packs" } }, QJsonObject{ { "key", "brand-new" } } } }, { "files", QJsonObject{ { "files", 3 } } } },
            QJsonObject{ { "years", QJsonArray{ 2026, 2025 } }, { "used", QJsonObject{ { "plays", 12 }, { "worlds", 1 }, { "pc", true }, { "uses", 2 }, { "crashes", 1 } } } });
        QCOMPARE(full.size(), 8);
        QCOMPARE(what(full, 0), QString("Steve"));
        QCOMPARE(what(full, 2), QString("2 friends, 1 waiting request, 1 blocked player"));
        QCOMPARE(what(full, 3), QString("1 PC or browser"));
        QCOMPARE(what(full, 5), QString("Instances, brand-new, 3 small files"));
        QCOMPARE(what(full, 6), QString("12 sessions, 1 world, from 2025"));
        QCOMPARE(what(full, 7), QString("what kind of PC you have, the country you connect from and how far you got, how your sessions ended, 2 days of feature use, 1 crash"));

        const QVariantList empty = PortalAccount::heldWords(QJsonObject{ { "name", "Steve" }, { "prefs", QJsonObject{ { "stats", false }, { "help", QJsonValue::Null } } } }, {}, {}, {}, {});
        QCOMPARE(empty.size(), full.size());
        QCOMPARE(what(empty, 4), QString("Nothing"));
        QCOMPARE(what(empty, 6), QString("Nothing (turned off)"));
        QCOMPARE(what(empty, 7), QString("Nothing (not turned on)"));
    }

    // ---- one PC, several accounts; several PCs, one account

    // Two people share a PC. Neither finds the other's theme, language or privacy choices in their account.
    void keepsEachAccountsOwnOnASharedPc()
    {
        QTemporaryDir dir;
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::AccountSync sync(&account);
        sync.setPace(20, 60);
        FakePc pc;
        pc.sync = &sync;
        pc.values = QJsonObject{ { "theme", "dark" }, { "showPlaying", true } };
        sync.add(pc.source());
        const QString a(32, 'a');
        const QString b(32, 'b');

        account.signIn(a);
        QTRY_COMPARE(account.keptValues(a, "settings"), pc.values);
        pc.set("theme", "light");
        QTRY_COMPARE(account.keptValues(a, "settings").value("theme").toString(), QString("light"));

        // The second person signs in for the first time: with nothing of their own yet, they start from what is here.
        account.signOut();
        account.signIn(b);
        QTRY_COMPARE(account.keptValues(b, "settings"), pc.values);
        pc.set("theme", "blue");
        pc.set("showPlaying", false);
        QTRY_COMPARE(account.keptValues(b, "settings"), (QJsonObject{ { "theme", "blue" }, { "showPlaying", false } }));
        const int sentForA = static_cast<int>(std::count_if(account.calls.begin(), account.calls.end(), [](const FakeAccount::Call& one) { return one.verb == "PUT"; }));

        // The first comes back: their own choices are on the PC again, and nothing of the second's went to their account.
        account.signOut();
        account.signIn(a);
        QCOMPARE(pc.values, (QJsonObject{ { "theme", "light" }, { "showPlaying", true } }));
        QTest::qWait(200);
        QCOMPARE(account.keptValues(a, "settings"), (QJsonObject{ { "theme", "light" }, { "showPlaying", true } }));
        QCOMPARE(static_cast<int>(std::count_if(account.calls.begin(), account.calls.end(), [](const FakeAccount::Call& one) { return one.verb == "PUT"; })), sentForA);

        // And the second, the same.
        account.signOut();
        account.signIn(b);
        QCOMPARE(pc.values, (QJsonObject{ { "theme", "blue" }, { "showPlaying", false } }));
        QTest::qWait(200);
        QCOMPARE(account.keptValues(b, "settings"), (QJsonObject{ { "theme", "blue" }, { "showPlaying", false } }));
        QCOMPARE(account.keptValues(a, "settings"), (QJsonObject{ { "theme", "light" }, { "showPlaying", true } }));
    }

    // What comes from the account is not a change made here: it is not stamped as new and not sent back.
    void takesWithoutSendingBack()
    {
        QTemporaryDir dir;
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::AccountSync sync(&account);
        sync.setPace(20, 60);
        FakePc pc;
        pc.sync = &sync;
        pc.values = QJsonObject{ { "theme", "dark" }, { "accent", "#0000ff" }, { "language", "de" } };
        sync.add(pc.source());
        const QString a(32, 'a');
        const QJsonObject theirs{ { "theme", "light" }, { "accent", "#ff0000" }, { "language", "fr" } };
        const QJsonObject when{ { "theme", 100.0 }, { "accent", 200.0 }, { "language", 300.0 } };
        account.kept.insert(a + "/settings", { 3, QJsonObject{ { "values", theirs }, { "at", when } } });

        account.signIn(a);
        QTRY_COMPARE(pc.values, theirs);
        QTest::qWait(200);
        QCOMPARE(account.count("PUT", "/sync/settings"), 0);
        QCOMPARE(account.kept.value(a + "/settings").second.value("at").toObject(), when);

        // "Keep my settings" off, a change, and on again: it starts from the account's copy.
        sync.setEnabled(false);
        pc.set("theme", "green");
        sync.setEnabled(true, true);
        QTRY_COMPARE(pc.values.value("theme").toString(), QString("light"));
        QTest::qWait(200);
        QCOMPARE(account.count("PUT", "/sync/settings"), 0);

        // A change made here afterwards does go.
        pc.set("language", "nl");
        QTRY_COMPARE(account.keptValues(a, "settings").value("language").toString(), QString("nl"));
        QCOMPARE(account.keptValues(a, "settings").value("theme").toString(), QString("light"));
    }

    // Another PC shares more than this one will without a yes. This PC keeps its own, and the other keeps its choice.
    void whatItRefusesStaysHere()
    {
        QTemporaryDir dir;
        FakeAccount account(dir.filePath("box.json"));
        const QString a(32, 'a');
        const auto sent = [&account] { return account.count("PUT", "/sync/settings"); };
        const auto onAccount = [&account, a](const char* field) { return account.keptValues(a, "settings").value(QLatin1String(field)); };
        account.kept.insert(a + "/settings", { 3, QJsonObject{ { "values", QJsonObject{ { "showPlaying", true }, { "theme", "light" } } },
                                                               { "at", QJsonObject{ { "showPlaying", 500.0 }, { "theme", 100.0 } } } } });
        FakePc pc;
        pc.careful = { "showPlaying" };
        pc.values = QJsonObject{ { "theme", "dark" }, { "showPlaying", false } };
        {
            PortalAccount::AccountSync sync(&account);
            sync.setPace(20, 60);
            pc.sync = &sync;
            sync.add(pc.source());
            account.signIn(a);
            QTRY_COMPARE(pc.values.value("theme").toString(), QString("light"));
            QCOMPARE(pc.values.value("showPlaying").toBool(), false);
            QTest::qWait(150);
            QCOMPARE(sent(), 0);

            // Something else changes here, and only that goes.
            pc.set("theme", "sepia");
            QTRY_COMPARE(onAccount("theme").toString(), QString("sepia"));
            QCOMPARE(onAccount("showPlaying").toBool(), true);
            QCOMPARE(account.kept.value(a + "/settings").second.value("at").toObject().value("showPlaying").toDouble(), 500.0);

            // Somebody else uses this PC and shares; the first comes back to what this PC had for them.
            const QString b(32, 'b');
            account.signOut();
            account.signIn(b);
            pc.set("showPlaying", true);
            QTRY_COMPARE(account.keptValues(b, "settings").value("showPlaying").toBool(), true);
            account.signOut();
            account.signIn(a);
            QCOMPARE(pc.values.value("showPlaying").toBool(), false);
            QTest::qWait(150);
            QCOMPARE(onAccount("showPlaying").toBool(), true);
            account.signOut();
        }
        // Portal is closed and started again: it still knows that this was no choice.
        PortalAccount::AccountSync later(&account);
        later.setPace(20, 60);
        pc.sync = &later;
        later.add(pc.source());
        account.signIn(a);
        pc.set("theme", "blue");
        QTRY_COMPARE(onAccount("theme").toString(), QString("blue"));
        QCOMPARE(onAccount("showPlaying").toBool(), true);

        // A yes on this PC is what the account has already. A no after that is a choice, and goes everywhere.
        pc.set("showPlaying", true);
        QTest::qWait(150);
        QCOMPARE(account.kept.value(a + "/settings").second.value("at").toObject().value("showPlaying").toDouble(), 500.0);
        pc.set("showPlaying", false);
        QTRY_COMPARE(onAccount("showPlaying").toBool(), false);
    }

    // A service from before that document: it is asked once and then left alone, and what is here stays.
    void leavesAnOlderServiceAlone()
    {
        QTemporaryDir dir;
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::AccountSync sync(&account);
        sync.setPace(10, 40);
        FakePc pc;
        pc.sync = &sync;
        pc.values = QJsonObject{ { "theme", "dark" } };
        account.unknown = QStringList{ "settings" };
        sync.add(pc.source());
        const QString a(32, 'a');
        account.signIn(a);
        QTRY_COMPARE(account.count("GET", "/sync/settings"), 1);
        QTest::qWait(60);
        pc.set("theme", "light");
        QTest::qWait(150);
        QCOMPARE(account.count("GET", "/sync/settings"), 1);
        QCOMPARE(account.count("PUT", "/sync/settings"), 0);
        QCOMPARE(pc.values.value("theme").toString(), QString("light"));
    }

    // What this PC was found with is no choice against the account: both keep theirs until somebody changes one.
    void whatWasFoundHereIsHeld()
    {
        QTemporaryDir dir;
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::AccountSync sync(&account);
        sync.setPace(10, 40);
        FakePc pc;
        pc.sync = &sync;
        const QString a(32, 'a');
        account.kept.insert(a + "/settings", { 3, QJsonObject{ { "values", QJsonObject{ { "theme", "light" } } }, { "at", QJsonObject{ { "theme", 100.0 } } } } });
        sync.add(pc.source());
        account.signIn(a);
        QTRY_COMPARE(pc.values.value("theme").toString(), QString("light"));
        pc.values.insert("theme", "dark");
        sync.asFound("settings");
        QTest::qWait(150);
        QCOMPARE(account.count("PUT", "/sync/settings"), 0);
        QCOMPARE(account.keptValues(a, "settings").value("theme").toString(), QString("light"));
        pc.set("theme", "sepia");
        QTRY_COMPARE(account.keptValues(a, "settings").value("theme").toString(), QString("sepia"));
    }

    // Other PCs keep being first. It rests and comes back; what changed here still arrives.
    void sendsThoughOthersWereFirst()
    {
        QTemporaryDir dir;
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::AccountSync sync(&account);
        sync.setPace(10, 40);
        FakePc pc;
        pc.sync = &sync;
        pc.values = QJsonObject{ { "theme", "dark" } };
        sync.add(pc.source());
        const QString a(32, 'a');
        account.signIn(a);
        QTRY_COMPARE(account.keptValues(a, "settings"), pc.values);

        account.othersFirst = 5;
        pc.set("theme", "light");
        QTRY_COMPARE(account.keptValues(a, "settings").value("theme").toString(), QString("light"));
        QCOMPARE(account.othersFirst, 0);
        // And the one after that is an ordinary send again.
        pc.set("theme", "sepia");
        QTRY_COMPARE(account.keptValues(a, "settings").value("theme").toString(), QString("sepia"));
    }

    // A change the service did not get, or could not take just then, goes without waiting for the next change.
    void sendsAgainWhatDidNotGetThere()
    {
        QTemporaryDir dir;
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::AccountSync sync(&account);
        sync.setPace(10, 40);
        FakePc pc;
        pc.sync = &sync;
        pc.values = QJsonObject{ { "theme", "dark" } };
        sync.add(pc.source());
        const QString a(32, 'a');
        const auto theme = [&] { return account.keptValues(a, "settings").value("theme").toString(); };
        const auto puts = [&] { return account.count("PUT", "/sync/settings"); };
        account.signIn(a);
        QTRY_COMPARE(theme(), QString("dark"));

        account.syncFails = 2;
        account.syncStatus = 0;
        const int before = puts();
        pc.set("theme", "light");
        QTRY_COMPARE(theme(), QString("light"));
        QCOMPARE(puts(), before + 3);
        QTest::qWait(200);
        QCOMPARE(puts(), before + 3);

        // Held: not before the time the service said.
        account.syncFails = 1;
        account.syncStatus = 503;
        account.syncRetryAfter = 1;
        pc.set("theme", "sepia");
        QTRY_COMPARE(account.syncFails, 0);
        QTest::qWait(300);
        QCOMPARE(puts(), before + 4);
        QTRY_COMPARE(theme(), QString("sepia"));

        // One the service will not take is not sent over and over, and once more when the line comes back.
        account.syncFails = 1;
        account.syncStatus = 413;
        account.syncRetryAfter = 0;
        pc.set("theme", "green");
        QTRY_COMPARE(account.syncFails, 0);
        const int refused = puts();
        QTest::qWait(300);
        QCOMPARE(puts(), refused);
        account.says(QJsonObject{ { "settings", account.kept.value(a + "/settings").first } });
        QTRY_COMPARE(theme(), QString("green"));

        // The account's copy could not be read: that is tried again too.
        const QString b(32, 'b');
        account.kept.insert(b + "/settings", { 3, QJsonObject{ { "values", QJsonObject{ { "theme", "blue" } } }, { "at", QJsonObject{ { "theme", 100.0 } } } } });
        account.syncFails = 1;
        account.syncStatus = 500;
        account.signIn(b);
        QTRY_COMPARE(pc.values.value("theme").toString(), QString("blue"));
    }

    // ---- play statistics on their bad days

    void keepsASessionPlayedWithNoConnection()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const QJsonObject statsOn{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } };
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        game.loader = "fabric";
        {
            // Statistics were switched on while there was a connection.
            FakeAccount account(dir.filePath("box.json"));
            PortalAccount::Later later(&account);
            later.setSpread(0, 0);
            PortalAccount::PlayStats stats(&account, &later);
            account.signIn(who, statsOn);
            account.box().flush();
        }
        FakeAccount account(dir.filePath("box.json"));
        account.offlineAs(who);
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        qint64 clock = 5000;
        stats.setClock([&clock] { return clock; });

        // A start that never reached the game is not a session, however long it took.
        stats.started("one", game, dir.path());
        clock += 120 * 1000;
        stats.stopped("one", false);
        QVERIFY(account.box().note(who, "stats:waiting").toArray().isEmpty());

        // Neither is a game that was up for a moment.
        stats.started("one", game, dir.path());
        stats.gameUp("one");
        clock += 3000;
        stats.stopped("one", false);
        QVERIFY(account.box().note(who, "stats:waiting").toArray().isEmpty());

        // A real one, with the PC asleep for more than a day in the middle: kept, and no longer than a day.
        stats.started("two", game, dir.path());
        clock += 90 * 1000;
        stats.gameUp("two");
        clock += 30LL * 60 * 60 * 1000;
        stats.stopped("two", true);
        const QJsonArray waiting = account.box().note(who, "stats:waiting").toArray();
        QCOMPARE(waiting.size(), 1);
        QCOMPARE(waiting.at(0).toObject().value("seconds").toInt(), 24 * 60 * 60);
        QVERIFY(waiting.at(0).toObject().value("crashed").toBool());
        QVERIFY(account.plays.isEmpty());

        // The connection is back: it goes, once.
        account.signIn(who, statsOn);
        QTRY_COMPARE(account.plays.size(), 1);
        QTRY_VERIFY(account.box().note(who, "stats:waiting").toArray().isEmpty());
        QCOMPARE(account.plays.at(0).toObject().value("pack").toString(), QString("Cobblestone Nights"));

        // Switched off on the account: nothing is noted any more, with or without a connection.
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", false } } } });
        account.offlineAs(who);
        stats.started("three", game, dir.path());
        stats.gameUp("three");
        clock += 60 * 1000;
        stats.stopped("three", false);
        QVERIFY(account.box().note(who, "stats:waiting").toArray().isEmpty());

        // Another account is chosen before the game ends: the session waits for the one it was played as, and goes then.
        account.signIn(who, statsOn);
        stats.started("four", game, dir.path());
        stats.gameUp("four");
        clock += 60 * 1000;
        account.offlineAs(QString(32, 'd'));
        stats.stopped("four", false);
        QCOMPARE(account.box().note(who, "stats:waiting").toArray().size(), 1);
        QVERIFY(account.box().note(QString(32, 'd'), "stats:waiting").toArray().isEmpty());
        QCOMPARE(account.plays.size(), 1);
        account.signIn(who, statsOn);
        later.sendNow();
        QTRY_VERIFY(account.box().note(who, "stats:waiting").toArray().isEmpty());
        QCOMPARE(account.plays.size(), 2);

        // Nothing is kept for an account that was removed meanwhile.
        stats.started("five", game, dir.path());
        stats.gameUp("five");
        clock += 60 * 1000;
        account.offlineAs(QString(32, 'd'));
        account.box().forget(who);
        stats.stopped("five", false);
        QVERIFY(account.box().note(who, "stats:waiting").toArray().isEmpty());
    }

    // What a real PC does to a session: it sleeps, its clock is changed, two games run at once, and one world is opened
    // twice. Nothing is counted twice and nothing is lost.
    void countsThroughSleepClocksAndTwoGames()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const QString dashedWho("069a79f4-44e9-4726-a5be-fca90e38aaf5");
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        FakeAccount account(dir.filePath("box.json"));
        account.box().setNote(who, "stats:on", true);
        account.box().setNote(who, "help:on", true);
        account.offlineAs(who);
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        PortalAccount::PlayStats stats(&account, &later);
        constexpr qint64 kMinute = 60 * 1000;
        qint64 awake = 5000;
        // Not from now on: on the last evening of a year it would go on into the next one, which is counted apart.
        qint64 wall = QDateTime(QDate(QDate::currentDate().year(), 1, 10), QTime(12, 0)).toMSecsSinceEpoch();
        stats.setClock([&awake] { return awake; });
        stats.setWall([&wall] { return wall; });
        // Time that goes by: awake, and asleep on top of it. Setting the clock is `wall` alone.
        qint64 passed = 9000;
        stats.setPassed([&passed] { return passed; });
        const auto pass = [&](qint64 minutes, qint64 asleep = 0) {
            awake += minutes * kMinute;
            wall += (minutes + asleep) * kMinute;
            passed += (minutes + asleep) * kMinute;
        };
        stats.setResolver([](const QString&, QObject*, const std::function<void(bool)>& then) { then(true); });
        stats.setPrivateLookup([](const QString&, QObject*, const std::function<void(bool)>& then) { then(false); });
        const auto waiting = [&] { return account.box().note(who, "stats:waiting").toArray(); };
        const auto worlds = [&] { return account.box().note(who, "stats:worlds").toObject(); };
        const auto mined = [](const QJsonValue& world) {
            return world.toObject().value("stats").toObject().value("minecraft:mined").toObject().value("minecraft:stone").toInt();
        };
        // A game writes its files by the PC's clock, which is this test's own here.
        const auto writtenNow = [&wall](const QString& path) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(QDateTime::fromMSecsSinceEpoch(wall), QFileDevice::FileModificationTime));
        };
        const auto mineIt = [&](const QString& root, int stone) {
            writeWorld(root, "Mine", dashedWho, "{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":" + QByteArray::number(stone) + "}}}", {}, levelDat(0, false));
            writtenNow(root + "/saves/Mine/stats/" + dashedWho + ".json");
        };
        const auto play = [&](const QString& id, const QString& root) {
            PortalAccount::PlayStats::Launch launch;
            launch.player = dashedWho;
            stats.started(id, game, root);
            stats.launched(id, launch);
            stats.gameUp(id);
        };
        // The worlds have been read once the session says how many screenshots there were.
        const auto stop = [&](const QString& id, qsizetype sessions) {
            stats.stopped(id, false);
            QCOMPARE(waiting().size(), sessions);
            QTRY_VERIFY(waiting().last().toObject().contains("shots"));
        };

        // An hour played, eight asleep, half an hour played: an hour and a half, and the world is of the time it ended.
        const QString one = dir.filePath("one");
        const qint64 began = wall;
        play("one", one);
        pass(90, 480);
        mineIt(one, 12);
        stop("one", 1);
        QCOMPARE(waiting().last().toObject().value("seconds").toInt(), 90 * 60);
        QCOMPARE(waiting().last().toObject().value("start").toDouble(), static_cast<double>(began));
        const QString mine = PortalAccount::worldKey(who, "one", "Mine");
        QTRY_COMPARE(worlds().value(mine).toObject().value("at").toDouble(), static_cast<double>(wall));

        // The clock is put forward a day and back again while playing: as long as it was.
        play("one", one);
        wall += 24 * 60 * kMinute;
        pass(10);
        stats.mark();
        wall -= 24 * 60 * kMinute;
        pass(10);
        stop("one", 2);
        QCOMPARE(waiting().last().toObject().value("seconds").toInt(), 20 * 60);

        // It was two hours ahead when the game began and is put right while playing: the session ends now, not in two
        // hours, where the service would turn it away.
        wall += 120 * kMinute;
        play("one", one);
        pass(30);
        wall -= 120 * kMinute;
        stop("one", 3);
        QCOMPARE(waiting().last().toObject().value("seconds").toInt(), 30 * 60);
        QCOMPARE(waiting().last().toObject().value("start").toDouble(), static_cast<double>(wall - 30 * kMinute));

        // The same world opened twice in one session is one world, with the numbers it had at the end.
        play("one", one);
        mineIt(one, 20);
        stats.gameLine("one", "[12:00:00] [Server thread/INFO]: Starting integrated minecraft server version 1.21.1");
        stats.gameLine("one", "[12:10:00] [Server thread/INFO]: Starting integrated minecraft server version 1.21.1");
        mineIt(one, 31);
        pass(20);
        stop("one", 4);
        QTRY_COMPARE(mined(worlds().value(mine)), 31);
        QCOMPARE(worlds().size(), 1);

        // Two games at once on the same server. The one that ends last read its numbers first: the newer ones stay.
        const QString two = dir.filePath("two");
        const auto server = [&](const QString& root, qint64 at, int stone) {
            QVERIFY(QDir().mkpath(root + "/.portal/stats"));
            QFile out(root + "/.portal/stats/server-d4e5f6.json");
            QVERIFY(out.open(QIODevice::WriteOnly));
            out.write(QJsonDocument(QJsonObject{ { "v", 1 }, { "kind", "server" }, { "uuid", dashedWho }, { "host", "mc.hypixel.net" }, { "at", static_cast<double>(at) },
                                                 { "stats", QJsonObject{ { "minecraft:mined", QJsonObject{ { "minecraft:stone", stone } } } } } }).toJson());
            out.close();
            writtenNow(root + "/.portal/stats/server-d4e5f6.json");
        };
        play("one", one);
        play("two", two);
        pass(40);
        server(one, wall - 10 * kMinute, 500);
        server(two, wall - 30 * kMinute, 300);
        stop("one", 5);
        const auto ofServer = [&] {
            const QJsonObject all = worlds();
            const auto found = std::find_if(all.constBegin(), all.constEnd(), [](const QJsonValue& value) { return value.toObject().value("kind").toString() == "server"; });
            return found == all.constEnd() ? QJsonObject() : (*found).toObject();
        };
        QTRY_COMPARE(mined(ofServer()), 500);
        QCOMPARE(ofServer().value("at").toDouble(), static_cast<double>(wall - 10 * kMinute));
        pass(5);
        stop("two", 6);
        QCOMPARE(waiting().last().toObject().value("seconds").toInt(), 45 * 60);
        QCOMPARE(mined(ofServer()), 500);
        QCOMPARE(worlds().size(), 2);

        // A PC that woke up over a year behind, slept, and got its time from the internet while the game ran: the session is
        // of today, not of the year before.
        constexpr qint64 kFar = 400 * 24 * 60 * kMinute;
        wall -= kFar;
        play("one", one);
        pass(10, 60);
        wall += kFar;
        stop("one", 7);
        QCOMPARE(waiting().last().toObject().value("seconds").toInt(), 10 * 60);
        QCOMPARE(waiting().last().toObject().value("start").toDouble(), static_cast<double>(wall - 70 * kMinute));

        // Each of the seven is a session of its own, and all of them go with what time it is on this PC.
        QSet<QString> ids;
        for (const auto& session : waiting())
            ids.insert(session.toObject().value("id").toString());
        QCOMPARE(ids.size(), 7);
        account.signIn(who, QJsonObject{ { "prefs", QJsonObject{ { "stats", true }, { "help", true } } } });
        later.sendNow();
        QTRY_VERIFY(waiting().isEmpty());
        QVERIFY(std::all_of(account.bundles.cbegin(), account.bundles.cend(), [](const QJsonObject& bundle) { return bundle.value("clock").toDouble() > 1.7e12; }));
    }

    void keepsAGameTheLauncherWentDownWith()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        {
            FakeAccount account(dir.filePath("box.json"));
            account.box().setNote(who, "stats:on", true);
            account.box().setNote(who, "help:on", true);
            account.offlineAs(who);
            PortalAccount::Later later(&account);
            PortalAccount::PlayStats stats(&account, &later);
            qint64 clock = 5000;
            stats.setClock([&clock] { return clock; });
            stats.setFriends([](const QString& id) { return id == QString(32, 'f'); });
            stats.setResolver([](const QString& host, QObject*, std::function<void(bool)> then) { then(host == "mc.hypixel.net"); });
            stats.started("one", game, dir.path());
            PortalAccount::PlayStats::Launch launch;
            launch.source = PortalAccount::sourceOf("modrinth", "AANobbMI", "tFw0iWAk", "Cobblestone Nights");
            launch.mods = 42;
            launch.memoryMb = 4096;
            launch.java = 21;
            launch.player = who;
            stats.launched("one", launch);
            stats.gameUp("one");
            clock += 15 * 1000;
            stats.gameLine("one", "[12:00:00] [Render thread/INFO]: Backend library: LWJGL version 3.3.3+5");
            stats.gameLine("one", "[12:00:01] [Render thread/INFO]: Backend library: LWJGL version 3.3.3+5");
            stats.gameLine("one", "[12:00:05] [Server thread/INFO]: Starting integrated minecraft server version 1.21.1");
            stats.gameLine("one", "[12:05:00] [Render thread/INFO]: Connecting to 192.168.1.20, 25565");
            stats.gameLine("one", "[12:10:00] [Render thread/INFO]: Connecting to mc.hypixel.net, 25565");
            stats.gameLine("one", "[12:11:00] [Render thread/INFO]: Connecting to private.server.example.org, 25565");
            stats.gameLine("one", "[12:12:00] [Render thread/INFO]: Connecting to mc.hypixel.net, 25565");
            stats.gameLine("one", "PORTAL_PLAYER ffffffff-ffff-ffff-ffff-ffffffffffff Friend");
            stats.gameLine("one", "PORTAL_PLAYER eeeeeeee-eeee-eeee-eeee-eeeeeeeeeeee Stranger");
            clock += 20 * 60 * 1000 - 15 * 1000;
            stats.mark();
            // Played on after the last mark, then the PC went off: those minutes are not known.
            clock += 3 * 60 * 1000;
            account.box().flush();
        }
        FakeAccount account(dir.filePath("box.json"));
        account.offlineAs(who);
        PortalAccount::Later later(&account);
        PortalAccount::PlayStats stats(&account, &later);
        const QJsonArray waiting = account.box().note(who, "stats:waiting").toArray();
        QCOMPARE(waiting.size(), 1);
        QCOMPARE(waiting.at(0).toObject().value("seconds").toInt(), 20 * 60);
        QVERIFY(!waiting.at(0).toObject().value("crashed").toBool());
        QVERIFY(account.box().note(who, "stats:open").isUndefined() || account.box().note(who, "stats:open").isNull());
        // Everything known about the session when the last mark was written comes back with it.
        const QJsonObject kept = waiting.at(0).toObject();
        QCOMPARE(kept.value("ended").toString(), QString("lost"));
        QCOMPARE(kept.value("instance").toString(), PortalAccount::instanceKey(who, "one"));
        QCOMPARE(kept.value("source").toObject().value("project").toString(), QString("AANobbMI"));
        QCOMPARE(kept.value("source").toObject().value("site").toString(), QString("modrinth"));
        QCOMPARE(kept.value("mods").toInt(), 42);
        QCOMPARE(kept.value("memoryMb").toInt(), 4096);
        QCOMPARE(kept.value("java").toInt(), 21);
        QCOMPARE(kept.value("launchMs").toInt(), 15000);
        QCOMPARE(kept.value("shots").toInt(), 0);
        QCOMPARE(kept.value("with").toArray(), QJsonArray{ QString(32, 'f') });
        const QJsonArray joins{ QJsonObject{ { "kind", "single" } }, QJsonObject{ { "kind", "lan" } },
                                QJsonObject{ { "kind", "server" }, { "host", "mc.hypixel.net" } }, QJsonObject{ { "kind", "server" } } };
        QCOMPARE(kept.value("joins").toArray(), joins);
        QVERIFY(!kept.contains("crash"));
        QVERIFY(!kept.contains("fixed"));

        // How the games after it ended: a crash with its exit code, fixed by the next game after "Fix it", and a
        // game the launcher stopped, which is not a crash.
        qint64 clock = 5000;
        stats.setClock([&clock] { return clock; });
        const auto run = [&](const QString& id, int code, bool stoppedByLauncher, bool crashed) {
            stats.started(id, game, dir.path());
            stats.gameUp(id);
            clock += 60 * 1000;
            stats.exited(id, code, stoppedByLauncher, false);
            stats.stopped(id, crashed);
            return account.box().note(who, "stats:waiting").toArray().last().toObject();
        };
        const QJsonObject crash = run("two", -1073740791, false, true);
        QCOMPARE(crash.value("ended").toString(), QString("crashed"));
        QCOMPARE(crash.value("crash").toObject().value("code").toDouble(), -1073740791.0);
        stats.fixTried("two");
        const QJsonObject after = run("two", 0, false, false);
        QCOMPARE(after.value("ended").toString(), QString("closed"));
        const QJsonArray all = account.box().note(who, "stats:waiting").toArray();
        QVERIFY(std::any_of(all.cbegin(), all.cend(), [&](const QJsonValue& one) {
            return one.toObject().value("id") == crash.value("id") && one.toObject().value("fixed").toBool();
        }));
        const QJsonObject killed = run("three", 1, true, true);
        QCOMPARE(killed.value("ended").toString(), QString("killed"));
        QVERIFY(!killed.value("crashed").toBool());
        QVERIFY(!killed.contains("crash"));

        // Found once: the next start does not count it again.
        PortalAccount::PlayStats again(&account, &later);
        QCOMPARE(account.box().note(who, "stats:waiting").toArray().size(), 4);
    }

    // And what was done in its worlds: nobody may ever open them again.
    void keepsTheWorldsOfAGameTheLauncherWentDownWith()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const QString dashedWho("069a79f4-44e9-4726-a5be-fca90e38aaf5");
        const QString other("11111111-2222-3333-4444-555555555555");
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        const QString one = dir.filePath("one");
        const QString two = dir.filePath("two");
        {
            FakeAccount account(dir.filePath("box.json"));
            account.box().setNote(who, "stats:on", true);
            account.offlineAs(who);
            PortalAccount::Later later(&account);
            PortalAccount::PlayStats stats(&account, &later);
            qint64 clock = 5000;
            stats.setClock([&clock] { return clock; });
            const auto play = [&](const QString& id, const QString& root, const QString& player) {
                PortalAccount::PlayStats::Launch launch;
                launch.player = player;
                stats.started(id, game, root);
                stats.launched(id, launch);
                stats.gameUp(id);
            };
            play("one", one, dashedWho);
            play("two", two, other);
            clock += 20 * 60 * 1000;
            stats.mark();
            account.box().flush();
        }
        // The game wrote them once more after the last mark.
        const QByteArray stone("{\"stats\":{\"minecraft:mined\":{\"minecraft:stone\":12}}}");
        writeWorld(one, "Mine", dashedWho, stone, {}, levelDat(0, false));
        writeWorld(two, "Theirs", dashedWho, stone, {}, levelDat(0, false));

        FakeAccount account(dir.filePath("box.json"));
        account.offlineAs(who);
        PortalAccount::Later later(&account);
        PortalAccount::PlayStats stats(&account, &later);
        QCOMPARE(account.box().note(who, "stats:waiting").toArray().size(), 2);
        const auto worlds = [&] { return account.box().note(who, "stats:worlds").toObject(); };
        QTRY_COMPARE(worlds().keys(), QStringList{ PortalAccount::worldKey(who, "one", "Mine") });
        const QJsonObject mine = worlds().constBegin().value().toObject();
        QCOMPARE(mine.value("stats").toObject().value("minecraft:mined").toObject().value("minecraft:stone").toInt(), 12);
        QCOMPARE(mine.value("pack").toString(), QString("Cobblestone Nights"));
        const double written = static_cast<double>(QFileInfo(one + "/saves/Mine/stats/" + dashedWho + ".json").lastModified().toMSecsSinceEpoch());
        QCOMPARE(mine.value("at").toDouble(), written);
        QVERIFY(!QJsonDocument(account.box().note(who, "stats:waiting").toArray()).toJson().contains("files"));
    }

    // ---- what can wait goes together, and not often

    void sendsWhatCanWaitTogether()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::Later later(&account);
        later.setSpread(0, 0);
        qint64 now = 1'800'000'000'000;
        later.setNow([&now] { return now; });

        // Two things that wait, one of them for a new day.
        QJsonArray plays{ QJsonObject{ { "id", "a" } }, QJsonObject{ { "id", "b" } } };
        bool dayDue = false;
        PortalAccount::Later::Section sessions;
        sessions.name = "plays";
        sessions.take = [&](const QString&) { return QJsonValue(plays); };
        sessions.done = [&](const QString&, const QJsonValue&, const QJsonValue& answer) {
            if (!answer.toObject().contains("error"))
                plays = {};
        };
        later.add(sessions);
        PortalAccount::Later::Section day;
        day.name = "checkIn";
        day.take = [&](const QString&) { return dayDue ? QJsonValue(QJsonObject{ { "os", "windows" } }) : QJsonValue(); };
        day.done = [&](const QString&, const QJsonValue&, const QJsonValue&) { dayDue = false; };
        day.soon = [&](const QString&) { return dayDue; };
        later.add(day);

        // Sent an hour ago: the sessions wait for the round six hours after that one.
        account.box().setNote(who, "later:sent", static_cast<double>(now - 3600 * 1000));
        account.signIn(who);
        QTest::qWait(50);
        QCOMPARE(account.count("POST", "/me/later"), 0);
        QCOMPARE(later.plannedAt(), now - 3600 * 1000 + PortalAccount::Later::kEvery);

        // A new day: it goes now, and the sessions with it, in one request.
        dayDue = true;
        later.nudge();
        QTRY_COMPARE(account.count("POST", "/me/later"), 1);
        QCOMPARE(account.bundles.at(0).value("plays").toArray().size(), 2);
        QVERIFY(account.bundles.at(0).contains("checkIn"));
        QTRY_VERIFY(plays.isEmpty());
        QVERIFY(!dayDue);
        QTest::qWait(50);
        QCOMPARE(account.count("POST", "/me/later"), 1);
        QCOMPARE(later.plannedAt(), qint64(-1));

        // The service is busy: once a day, even for a new day.
        later.hearPace(QJsonObject{ { "level", "slow" } });
        plays = QJsonArray{ QJsonObject{ { "id", "c" } } };
        dayDue = true;
        now += 7LL * 3600 * 1000;
        later.nudge();
        QTest::qWait(50);
        QCOMPARE(account.count("POST", "/me/later"), 1);
        QCOMPARE(later.plannedAt(), now - 7LL * 3600 * 1000 + PortalAccount::Later::kEverySlow);

        // Held: nothing before the time it names, and a refusal to take it now loses nothing.
        const qint64 until = now + 2LL * 3600 * 1000;
        later.hearPace(QJsonObject{ { "level", "hold" }, { "until", static_cast<double>(until) } });
        QCOMPARE(later.plannedAt(), until);
        later.sendNow();
        QTest::qWait(50);
        QCOMPARE(account.count("POST", "/me/later"), 1);
        now = until + 1;
        account.holdLater = true;
        account.holdUntil = static_cast<double>(now + 3600 * 1000);
        later.sendNow();
        QTRY_COMPARE(account.count("POST", "/me/later"), 2);
        QTest::qWait(50);
        QVERIFY(later.pace() == PortalAccount::Later::Pace::Hold);
        QCOMPARE(plays.size(), 1);
        QVERIFY(dayDue);
        QCOMPARE(later.plannedAt(), now + 3600 * 1000);

        // The service is back to normal and takes it: everything that waited goes.
        account.holdLater = false;
        later.hearPace(QJsonObject{ { "level", "normal" } });
        QTRY_COMPARE(account.count("POST", "/me/later"), 3);
        QTRY_VERIFY(plays.isEmpty());
        QVERIFY(!dayDue);
    }

    // ---- a game that ended is told soon, and a crash at once

    void tellsOfAGameSoon()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));

        // Something else that waits is in no hurry.
        at.plays.append(QJsonObject{ { "id", "other" } });
        at.later.nudge();
        QCOMPARE(at.later.plannedAt(), at.last + PortalAccount::Later::kEvery);

        // A game ended: a minute later, and what waited goes with it.
        at.ends("a");
        QCOMPARE(at.later.plannedAt(), at.now + PortalAccount::Later::kAfterGame);
        QTest::qWait(50);
        QCOMPARE(at.sent(), 0);
        at.wait(PortalAccount::Later::kAfterGame);
        QTRY_COMPARE(at.sent(), 1);
        QTRY_VERIFY(at.plays.isEmpty());
        QCOMPARE(at.account.bundles.at(0).value("plays").toArray().size(), 2);

        // That was it: the next thing that waits is in no hurry again, counted from this round.
        at.plays.append(QJsonObject{ { "id", "other" } });
        at.later.nudge();
        QCOMPARE(at.later.plannedAt(), at.now + PortalAccount::Later::kEvery);
        QTest::qWait(50);
        QCOMPARE(at.sent(), 1);
    }

    void tellsOfACrashAtOnce()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));

        // What it left behind is read first, so that its cause goes with it.
        at.later.reading(true);
        at.ends("a", true);
        QCOMPARE(at.later.plannedAt(), at.last + PortalAccount::Later::kEvery);
        QTest::qWait(50);
        QCOMPARE(at.sent(), 0);
        at.later.reading(false);
        QCOMPARE(at.later.plannedAt(), at.now);
        QTRY_COMPARE(at.sent(), 1);
        QTRY_VERIFY(at.plays.isEmpty());

        // "At once" is still a little different on every PC.
        at.later.setSpread(60 * 1000, 60 * 1000);
        at.ends("b", true);
        QCOMPARE(at.later.plannedAt(), at.now);
        QTest::qWait(50);
        QCOMPARE(at.sent(), 1);
    }

    // Portal was closed right after the game: it goes soon after Portal is opened again, not hours later.
    void tellsOfAGameAfterARestart()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));
        at.ends("a");
        PortalAccount::Later again(&at.account);
        again.setSpread(0, 0);
        again.setNow([&at] { return at.now + 5 * Rounds::kMinute; });
        PortalAccount::Later::Section sessions;
        sessions.name = "plays";
        sessions.take = [&at](const QString&) { return QJsonValue(at.plays); };
        sessions.done = [](const QString&, const QJsonValue&, const QJsonValue&) {};
        again.add(sessions);
        QCOMPARE(again.plannedAt(), at.now + 5 * Rounds::kMinute);
    }

    void keepsToThePaceAfterAGame()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));

        // Busy: once a day, a crash included.
        at.later.hearPace(QJsonObject{ { "level", "slow" } });
        at.ends("a", true);
        QCOMPARE(at.later.plannedAt(), at.last + PortalAccount::Later::kEverySlow);
        at.wait(Rounds::kHour);
        QTest::qWait(50);
        QCOMPARE(at.sent(), 0);

        // Held: nothing before the time it names.
        const qint64 until = at.now + 2 * Rounds::kHour;
        at.later.hearPace(QJsonObject{ { "level", "hold" }, { "until", static_cast<double>(until) } });
        at.ends("b", true);
        QCOMPARE(at.later.plannedAt(), until);
        at.wait(Rounds::kHour);
        QTest::qWait(50);
        QCOMPARE(at.sent(), 0);

        // The time has come: both go, in one round.
        at.wait(Rounds::kHour);
        QTRY_COMPARE(at.sent(), 1);
        QTRY_VERIFY(at.plays.isEmpty());
        QCOMPARE(at.account.bundles.at(0).value("plays").toArray().size(), 2);
    }

    // A launcher that is told "not before midnight" is not the only one: they do not all come at midnight sharp.
    void spreadsWhatWasHeld()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));
        at.later.setSpread(1000, 1000);
        at.ends("a", true);
        QElapsedTimer passed;
        passed.start();
        at.later.hearPace(QJsonObject{ { "level", "hold" }, { "until", static_cast<double>(at.now + 1000) } });
        at.now += 1000;
        QTRY_COMPARE(at.sent(), 1);
        // The time it named and the spread. A slow PC can only make it more.
        QVERIFY2(passed.elapsed() >= 1700, qPrintable(QString::number(passed.elapsed())));
    }

    // Once it is due, clicking around in Portal does not put it off again and again.
    void isNotPutOffByWhatElseHappens()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));
        at.later.setSpread(300, 300);
        at.ends("a", true);
        for (int i = 0; i < 60 && at.sent() == 0; ++i) {
            QTest::qWait(50);
            at.later.nudge();
        }
        QCOMPARE(at.sent(), 1);
    }

    void triesAGameAgainAfterAFailedRound()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));
        at.account.unreachable = true;
        at.ends("a", true);
        QTRY_COMPARE(at.sent(), 1);
        QTRY_COMPARE(at.later.plannedAt(), at.now + PortalAccount::Later::kAfterFailure);
        QCOMPARE(at.plays.size(), 1);

        // Another crash does not hurry it.
        const qint64 again = at.later.plannedAt();
        at.wait(5 * Rounds::kMinute);
        at.ends("b", true);
        QCOMPARE(at.later.plannedAt(), again);
        QTest::qWait(50);
        QCOMPARE(at.sent(), 1);

        at.account.unreachable = false;
        at.wait(10 * Rounds::kMinute);
        QTRY_COMPARE(at.sent(), 2);
        QTRY_VERIFY(at.plays.isEmpty());
        QCOMPARE(at.account.bundles.at(0).value("plays").toArray().size(), 2);
    }

    // A clock that was a month ahead and is put right: neither a failed round nor a hold from then keeps anything back.
    void waitsForNoTimeThatIsGone()
    {
        QTemporaryDir dir;
        constexpr qint64 kMonth = 30LL * 24 * Rounds::kHour;
        Rounds failed(dir.filePath("failed.json"));
        failed.account.unreachable = true;
        failed.now += kMonth;
        failed.ends("a", true);
        QTRY_COMPARE(failed.later.plannedAt(), failed.now + PortalAccount::Later::kAfterFailure);
        failed.account.unreachable = false;
        failed.wait(-kMonth);
        QCOMPARE(failed.later.plannedAt(), failed.now + PortalAccount::Later::kAfterGame);
        failed.later.sendNow();
        QTRY_VERIFY(failed.plays.isEmpty());

        Rounds held(dir.filePath("held.json"));
        held.now += kMonth;
        held.later.hearPace(QJsonObject{ { "level", "hold" }, { "until", static_cast<double>(held.now + Rounds::kHour) } });
        held.ends("a", true);
        QCOMPARE(held.later.plannedAt(), held.now + Rounds::kHour);
        held.wait(-kMonth);
        QCOMPARE(held.later.plannedAt(), held.now + PortalAccount::Later::kAfterGame);
        held.later.sendNow();
        QTRY_VERIFY(held.plays.isEmpty());
    }

    // A network that opens what goes through it answers with a page of its own: nothing that waits is gone for it.
    void losesNothingToSomebodyElsesPage()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));
        const auto page = [](bool ok, int status, const QJsonObject& body) {
            PortalAccount::Reply reply;
            reply.ok = ok;
            reply.status = status;
            reply.body = body;
            return reply;
        };
        // A page is kept as it is; a filter may also answer with an object of its own, or with nothing at all.
        const QJsonObject raw{ { "raw", "PGh0bWw+" } };
        const QList<PortalAccount::Reply> pages{ page(false, 403, raw), page(false, 302, raw), page(false, 408, raw), page(false, 400, raw), page(true, 200, raw),
                                                 page(true, 200, QJsonObject{ { "status", "blocked" }, { "clock", 1 } }), page(true, 200, QJsonObject()) };
        at.ends("a", true);
        for (int i = 0; i < pages.size(); ++i) {
            at.account.instead = pages.at(i);
            at.later.nudge();
            QTRY_COMPARE(at.sent(), i + 1);
            QTRY_COMPARE(at.later.plannedAt(), at.now + PortalAccount::Later::kAfterFailure);
            QCOMPARE(at.plays.size(), 1);
            QCOMPARE(at.account.box().note(at.who, "later:sent").toDouble(), static_cast<double>(at.last));
            at.now += PortalAccount::Later::kAfterFailure;
        }

        // A round the service itself cannot read does not come back for ever.
        PortalAccount::Reply bad;
        bad.status = 400;
        bad.error = "bad_bundle";
        bad.body = QJsonObject{ { "error", "bad_bundle" } };
        at.account.instead = bad;
        at.later.nudge();
        QTRY_VERIFY(at.plays.isEmpty());
        QCOMPARE(at.sent(), static_cast<int>(pages.size()) + 1);
    }

    // The first two games of an hour are told soon. From the third on, what ends waits for the ordinary round.
    void isNotHurriedByNothing()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));
        // In a hurry for as long as nothing was sent, as the profile's summary is, and with nothing to send.
        QJsonValue summary;
        PortalAccount::Later::Section card;
        card.name = "card";
        card.take = [&](const QString&) { return summary; };
        card.done = [&](const QString&, const QJsonValue&, const QJsonValue&) { summary = QJsonValue(); };
        card.soon = [](const QString&) { return true; };
        at.later.add(card);

        // What else waits keeps its pace.
        at.plays.append(QJsonObject{ { "id", "a" } });
        at.later.nudge();
        QCOMPARE(at.later.plannedAt(), at.last + PortalAccount::Later::kEvery);
        // A game's end keeps its own.
        at.ends("b");
        QCOMPARE(at.later.plannedAt(), at.now + PortalAccount::Later::kAfterGame);
        QTest::qWait(50);
        QCOMPARE(at.sent(), 0);

        // With something to send it does go at once, and takes the rest along.
        summary = QJsonObject{ { "hours", 1 } };
        at.later.nudge();
        QTRY_COMPARE(at.sent(), 1);
        QCOMPARE(at.account.bundles.at(0).value("plays").toArray().size(), 2);
        QTRY_VERIFY(at.plays.isEmpty());
        const qint64 first = at.now;

        // The third game in an hour waits for the ordinary round.
        at.wait(10 * Rounds::kMinute);
        at.ends("c", true);
        QTRY_COMPARE(at.sent(), 2);
        QTRY_VERIFY(at.plays.isEmpty());
        at.wait(10 * Rounds::kMinute);
        at.ends("d", true);
        QTest::qWait(50);
        QCOMPARE(at.sent(), 2);
        QCOMPARE(at.later.plannedAt(), first + 10 * Rounds::kMinute + PortalAccount::Later::kEvery);
    }
    void waitsWhenManyGamesEnd()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));

        // Two in a row, each with its own round.
        at.ends("a", true);
        QTRY_COMPARE(at.sent(), 1);
        QTRY_VERIFY(at.plays.isEmpty());
        at.wait(10 * Rounds::kMinute);
        at.ends("b", true);
        QTRY_COMPARE(at.sent(), 2);
        QTRY_VERIFY(at.plays.isEmpty());
        const qint64 second = at.now;

        // The third and the fourth: with the round six hours after the last one, a crash as well.
        at.wait(10 * Rounds::kMinute);
        at.ends("c", true);
        QCOMPARE(at.later.plannedAt(), second + PortalAccount::Later::kEvery);
        at.wait(10 * Rounds::kMinute);
        at.ends("d");
        QCOMPARE(at.later.plannedAt(), second + PortalAccount::Later::kEvery);
        QTest::qWait(50);
        QCOMPARE(at.sent(), 2);

        // An hour after the third only the fourth is left in the hour: the next one is told soon, and takes the others along.
        at.wait(55 * Rounds::kMinute);
        at.ends("e", true);
        QTRY_COMPARE(at.sent(), 3);
        QTRY_VERIFY(at.plays.isEmpty());
        QCOMPARE(at.account.bundles.at(2).value("plays").toArray().size(), 3);
    }

    void makesOneRoundOfGamesCloseTogether()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));

        // The second game does not put the first one off, and a crash takes both along.
        at.ends("a");
        const qint64 due = at.later.plannedAt();
        at.wait(Rounds::kMinute / 2);
        at.ends("b");
        QCOMPARE(at.later.plannedAt(), due);
        // A third takes nothing back that was planned, and adds no round.
        at.ends("c");
        QCOMPARE(at.later.plannedAt(), due);
        at.now = due;
        at.later.nudge();
        QTRY_COMPARE(at.sent(), 1);
        QTRY_VERIFY(at.plays.isEmpty());
        QCOMPARE(at.account.bundles.at(0).value("plays").toArray().size(), 3);
        QTest::qWait(50);
        QCOMPARE(at.sent(), 1);
    }

    // One that ends while a round is out was not in it, and has a round of its own.
    void tellsOfAGameThatEndsWhileARoundIsOut()
    {
        QTemporaryDir dir;
        Rounds at(dir.filePath("box.json"));
        at.ends("a", true);
        at.later.sendNow();
        QCOMPARE(at.sent(), 1);
        at.ends("b");
        QTRY_COMPARE(at.later.plannedAt(), at.now + PortalAccount::Later::kAfterGame);
        QCOMPARE(at.plays.size(), 1);
        at.wait(PortalAccount::Later::kAfterGame);
        QTRY_COMPARE(at.sent(), 2);
        QCOMPARE(at.account.bundles.at(1).value("plays").toArray().at(0).toObject().value("id").toString(), QString("b"));
        QTRY_VERIFY(at.plays.isEmpty());

        // A crash while one is out, and then an ordinary game: the crash is not made to wait for it.
        at.wait(2 * Rounds::kHour);
        at.plays.append(QJsonObject{ { "id", "other" } });
        at.later.sendNow();
        QCOMPARE(at.sent(), 3);
        at.ends("c", true);
        at.ends("d");
        QTRY_COMPARE(at.sent(), 4);
        QCOMPARE(at.account.bundles.at(3).value("plays").toArray().size(), 2);
    }

    // From the game itself: a crash goes as soon as its files are read, a game that was closed after a minute. When it
    // comes does not say what is left out: that it crashed, or without the year how long was played.
    void tellsHowAGameEndedSoon()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const auto said = [](bool year, const QJsonValue& help) { return QJsonObject{ { "pc", "held" }, { "prefs", QJsonObject{ { "stats", year }, { "help", help } } } }; };
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        int box = 0;
        bool readFirst = false;
        // When the round for one game is planned, from its end; -1 for none at all.
        const auto after = [&](bool year, const QJsonValue& help, bool crashed, bool up = true) -> qint64 {
            FakeAccount account(dir.filePath(QString("box%1.json").arg(++box)));
            PortalAccount::Later later(&account);
            // Long enough that no round goes while this looks.
            later.setSpread(60 * 1000, 60 * 1000);
            const qint64 now = 1'800'000'000'000;
            later.setNow([now] { return now; });
            PortalAccount::PlayStats stats(&account, &later);
            qint64 clock = 5000;
            stats.setClock([&clock] { return clock; });
            account.box().setNote(who, "later:sent", static_cast<double>(now - 1000));
            account.signIn(who, said(year, help));
            stats.started("one", game, dir.path());
            if (up) {
                stats.gameUp("one");
                clock += 10 * 60 * 1000;
                stats.exited("one", crashed ? 1 : 0, false, crashed);
            }
            stats.stopped("one", crashed, up ? QString() : QString("java"));
            const qint64 ordinary = now - 1000 + PortalAccount::Later::kEvery;
            // Its files are read on another thread, and until that is done no round is planned for it.
            readFirst = later.plannedAt() == ordinary;
            for (int i = 0; i < 250 && up && (year || crashed) && later.plannedAt() == ordinary; ++i)
                QTest::qWait(20);
            return later.plannedAt() < 0 ? -1 : later.plannedAt() - now;
        };
        QCOMPARE(after(true, true, true), qint64(0));
        QVERIFY(readFirst);
        QCOMPARE(after(true, true, false), PortalAccount::Later::kAfterGame);
        QVERIFY(readFirst);
        // No year, and helping: the crash by itself. A game that was closed is in no hurry.
        QCOMPARE(after(false, true, true), qint64(0));
        QVERIFY(readFirst);
        QCOMPARE(after(false, true, false), PortalAccount::Later::kEvery - 1000);
        // It never came up.
        QCOMPARE(after(true, true, true, false), qint64(0));
        // Nobody said yes to telling that it crashed.
        QCOMPARE(after(true, QJsonValue::Null, true), PortalAccount::Later::kAfterGame);
        // Neither: nothing is kept, and nothing goes.
        QCOMPARE(after(false, false, true), qint64(-1));
    }

    // The PC went off with the game up. What is known of it goes soon after Portal is opened again; with both choices
    // taken back, not even that there was a game is remembered.
    void tellsSoonOfAGameItFindsAtTheStart()
    {
        QTemporaryDir dir;
        const QString who("069a79f444e94726a5befca90e38aaf5");
        const auto said = [](bool on) { return QJsonObject{ { "pc", "held" }, { "prefs", QJsonObject{ { "stats", on }, { "help", on } } } }; };
        PortalAccount::Game game;
        game.name = "Cobblestone Nights";
        game.minecraft = "1.21.1";
        const qint64 now = 1'800'000'000'000;
        {
            FakeAccount account(dir.filePath("box.json"));
            PortalAccount::Later later(&account);
            later.setSpread(60 * 1000, 60 * 1000);
            PortalAccount::PlayStats stats(&account, &later);
            qint64 clock = 5000;
            stats.setClock([&clock] { return clock; });
            account.signIn(who, said(true));
            stats.started("one", game, dir.path());
            stats.gameUp("one");
            clock += 20 * 60 * 1000;
            stats.mark();
            account.box().setNote(who, "later:sent", static_cast<double>(now - 1000));
            account.box().flush();
        }
        FakeAccount account(dir.filePath("box.json"));
        PortalAccount::Later later(&account);
        later.setSpread(60 * 1000, 60 * 1000);
        later.setNow([now] { return now; });
        PortalAccount::PlayStats stats(&account, &later);
        account.signIn(who, said(true));
        QCOMPARE(account.box().note(who, "stats:waiting").toArray().size(), 1);
        QCOMPARE(later.plannedAt(), now + PortalAccount::Later::kAfterGame);

        account.signIn(who, said(false));
        QVERIFY(account.box().note(who, "later:game").isUndefined() || account.box().note(who, "later:game").isNull());
        QVERIFY(account.box().note(who, "later:games").isUndefined() || account.box().note(who, "later:games").isNull());
    }

    // ---- who gets through to the world

    void letsOnlyTheFriendsOwnGameIn()
    {
        const QString steve = QStringLiteral("Steve");
        const QByteArray login = mcHandshake(2) + mcLoginStart("Steve");
        QCOMPARE(loginNamed(login, steve), LoginCheck::Yes);
        // what the game sends after that is not looked at
        QCOMPARE(loginNamed(login + QByteArray(5000, 'x'), steve), LoginCheck::Yes);
        QCOMPARE(loginNamed(mcHandshake(2) + mcLoginStart("Alex"), steve), LoginCheck::No);
        QCOMPARE(loginNamed(mcHandshake(2) + mcLoginStart("Steve_"), steve), LoginCheck::No);
        QCOMPARE(loginNamed(mcHandshake(2) + mcLoginStart("Stev"), steve), LoginCheck::No);
        // large and small letters are the same name
        QCOMPARE(loginNamed(mcHandshake(2) + mcLoginStart("sTEVE"), steve), LoginCheck::Yes);
        QCOMPARE(loginNamed(login, QStringLiteral("STEVE")), LoginCheck::Yes);
        // but only those of Minecraft's names: the Kelvin sign is a K to most of the world and not here
        const QString kelvin = QString(QChar(0x212A)) + QStringLiteral("ate");
        QCOMPARE(loginNamed(mcHandshake(2) + mcLoginStart(kelvin.toUtf8()), QStringLiteral("Kate")), LoginCheck::No);
        QCOMPARE(loginNamed(mcHandshake(2) + mcLoginStart(kelvin.toUtf8()), kelvin), LoginCheck::Yes);
        // Forge adds to the address, and an address may be long
        QCOMPARE(loginNamed(mcHandshake(2, QByteArray("127.0.0.1\0FML2\0", 15)) + mcLoginStart("Steve"), steve), LoginCheck::Yes);
        QCOMPARE(loginNamed(mcHandshake(2, QByteArray(255, 'a')) + mcLoginStart("Steve"), steve), LoginCheck::Yes);
        // sent on from another server (1.20.5)
        QCOMPARE(loginNamed(mcHandshake(3) + mcLoginStart("Steve"), steve), LoginCheck::Yes);
        QCOMPARE(loginNamed(mcHandshake(3) + mcLoginStart("Alex"), steve), LoginCheck::No);
        // a look at the server list, whoever looks
        QCOMPARE(loginNamed(mcHandshake(1), steve), LoginCheck::Look);
        QCOMPARE(loginNamed(mcHandshake(1) + mcPacket(QByteArray()), steve), LoginCheck::Look);
        // nobody was let in: nothing gets through, not even that
        QCOMPARE(loginNamed(login, QString()), LoginCheck::No);
        QCOMPARE(loginNamed(mcHandshake(2) + mcLoginStart(QByteArray()), QString()), LoginCheck::No);
        QCOMPARE(loginNamed(mcHandshake(2) + mcLoginStart(QByteArray()), steve), LoginCheck::No);
        QCOMPARE(loginNamed(mcHandshake(1), QString()), LoginCheck::No);
        QCOMPARE(loginNamed(QByteArray(), QString()), LoginCheck::No);
    }

    void waitsForTheWholeLogin()
    {
        const QString steve = QStringLiteral("Steve");
        QCOMPARE(loginNamed(QByteArray(), steve), LoginCheck::More);
        // byte by byte, as a slow line brings it
        const QByteArray login = mcHandshake(2) + mcLoginStart("Steve");
        for (qsizetype i = 1; i < login.size(); i++)
            QCOMPARE(loginNamed(login.left(i), steve), LoginCheck::More);
        QCOMPARE(loginNamed(login, steve), LoginCheck::Yes);
        const QByteArray other = mcHandshake(2) + mcLoginStart("Alex");
        for (qsizetype i = 1; i < other.size(); i++)
            QCOMPARE(loginNamed(other.left(i), steve), LoginCheck::More);
        QCOMPARE(loginNamed(other, steve), LoginCheck::No);
        const QByteArray look = mcHandshake(1);
        for (qsizetype i = 1; i < look.size(); i++)
            QCOMPARE(loginNamed(look.left(i), steve), LoginCheck::More);
        QCOMPARE(loginNamed(look, steve), LoginCheck::Look);
    }

    void turnsAwayWhatIsNotMinecraft()
    {
        const QString steve = QStringLiteral("Steve");
        // a browser
        QCOMPARE(loginNamed(QByteArray("GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n") + QByteArray(100, 'x'), steve), LoginCheck::No);
        // a number that never ends, and a packet of nothing
        QCOMPARE(loginNamed(QByteArray(5, '\xFF'), steve), LoginCheck::No);
        QCOMPARE(loginNamed(QByteArray(1, '\0'), steve), LoginCheck::No);
        // more than a first packet ever is: known from its length alone
        QCOMPARE(loginNamed(mcVarInt(1025), steve), LoginCheck::No);
        QCOMPARE(loginNamed(mcVarInt(1025) + QByteArray(1025, '\0'), steve), LoginCheck::No);
        QCOMPARE(loginNamed(mcHandshake(2) + mcVarInt(70000), steve), LoginCheck::No);
        // another packet than the first one
        QCOMPARE(loginNamed(mcVarInt(3) + QByteArray("\x01\x00\x00", 3), steve), LoginCheck::No);
        QCOMPARE(loginNamed(mcHandshake(2) + mcVarInt(7) + QByteArray("\x01\x05Steve", 7), steve), LoginCheck::No);
        // something else to come next
        QCOMPARE(loginNamed(mcHandshake(0) + mcLoginStart("Steve"), steve), LoginCheck::No);
        QCOMPARE(loginNamed(mcHandshake(4) + mcLoginStart("Steve"), steve), LoginCheck::No);
        // a handshake with something left over, and one whose address is longer than itself
        const QByteArray whole = mcVarInt(767) + mcText("127.0.0.1") + QByteArray("\x63\xDD", 2) + mcVarInt(2);
        QCOMPARE(loginNamed(mcPacket(whole) + mcLoginStart("Steve"), steve), LoginCheck::Yes);
        QCOMPARE(loginNamed(mcPacket(whole + 'x') + mcLoginStart("Steve"), steve), LoginCheck::No);
        QCOMPARE(loginNamed(mcPacket(mcVarInt(767) + mcVarInt(200) + QByteArray("127.0.0.1")) + mcLoginStart("Steve"), steve), LoginCheck::No);
        // a name longer than its packet
        QCOMPARE(loginNamed(mcHandshake(2) + mcPacket(mcVarInt(40) + QByteArray("Steve")), steve), LoginCheck::No);
    }

    void knowsTheGamesBefore17()
    {
        const QString steve = QStringLiteral("Steve");
        // 1.3 to 1.6: 0x02, the version, the name, the host, the port
        const QByteArray tail = mcString16(QStringLiteral("127.0.0.1")) + QByteArray("\0\0\x63\xDD", 4);
        const QByteArray old = QByteArray("\x02\x4E", 2) + mcString16(QStringLiteral("Steve")) + tail;
        QCOMPARE(loginNamed(old, steve), LoginCheck::Yes);
        QCOMPARE(loginNamed(old, QStringLiteral("steve")), LoginCheck::Yes);
        QCOMPARE(loginNamed(QByteArray("\x02\x4E", 2) + mcString16(QStringLiteral("Alex")) + tail, steve), LoginCheck::No);
        QCOMPARE(loginNamed(old, QString()), LoginCheck::No);
        // all of the name has to be there
        for (qsizetype i = 1; i < 14; i++)
            QCOMPARE(loginNamed(old.left(i), steve), LoginCheck::More);
        QCOMPARE(loginNamed(old.left(14), steve), LoginCheck::Yes);
        // before 1.3: 0x02 and "name;host:port", or the name alone
        const QByteArray one = QByteArray("\x02", 1);
        QCOMPARE(loginNamed(one + mcString16(QStringLiteral("Steve;127.0.0.1:25565")), steve), LoginCheck::Yes);
        QCOMPARE(loginNamed(one + mcString16(QStringLiteral("Steve")), steve), LoginCheck::Yes);
        QCOMPARE(loginNamed(one + mcString16(QStringLiteral("Alex;127.0.0.1:25565")), steve), LoginCheck::No);
        QCOMPARE(loginNamed(one + mcString16(QStringLiteral("Alex;Steve")), steve), LoginCheck::No);
        QCOMPARE(loginNamed(one + mcString16(QStringLiteral("Steve;127.0.0.1:25565")).left(9), steve), LoginCheck::More);
        // no name, and a name of a length there is none of
        QCOMPARE(loginNamed(QByteArray("\x02\x4E\x00\x00", 4), steve), LoginCheck::No);
        QCOMPARE(loginNamed(QByteArray("\x02\x4E\xFF\xFF", 4), steve), LoginCheck::No);

        // The server list as 1.6 asks for it.
        const QByteArray ping = QByteArray("\xFE\x01\xFA", 3) + mcString16(QStringLiteral("MC|PingHost"));
        QCOMPARE(loginNamed(ping, steve), LoginCheck::Look);
        QCOMPARE(loginNamed(ping.left(3), steve), LoginCheck::Look);
        // Its first two bytes are also how a handshake of 254 bytes starts, and a world reads it as that when
        // no question follows. So two bytes are not enough to say, and such a handshake is a login like any other.
        QCOMPARE(loginNamed(ping.left(1), steve), LoginCheck::More);
        QCOMPARE(loginNamed(ping.left(2), steve), LoginCheck::More);
        const QByteArray tall = mcHandshake(2, QByteArray(246, 'a'));
        QCOMPARE(tall.left(3), QByteArray("\xFE\x01\x00", 3));
        QCOMPARE(loginNamed(tall + mcLoginStart("Steve"), steve), LoginCheck::Yes);
        QCOMPARE(loginNamed(tall + mcLoginStart("Alex"), steve), LoginCheck::No);
        QCOMPARE(loginNamed(tall, steve), LoginCheck::More);
    }

    // The service closes the line for a message of more than 8192 characters, so a PC with many addresses
    // says them in several.
    void saysManyAddressesInSeveralNotes()
    {
        QJsonArray candidates;
        for (int i = 0; i < 60; i++) {
            const QString at = QStringLiteral("candidate:%1 1 UDP 2122317823 2001:db8:85a3:8d3:1319:8a2e:370:%1 51234 typ host").arg(i);
            candidates.append(QJsonObject{ { QStringLiteral("at"), at }, { QStringLiteral("mid"), QStringLiteral("0") } });
        }
        const QStringList notes = candidateNotes(candidates);
        QVERIFY(notes.size() > 1);
        int told = 0;
        for (const QString& note : notes) {
            QVERIFY2(note.size() <= 3000, "a note is too long");
            // as it travels: text inside another message, where its quotes take two characters each
            const QJsonObject carried{ { QStringLiteral("t"), QStringLiteral("signal") },
                                       { QStringLiteral("ref"), QStringLiteral("123456") },
                                       { QStringLiteral("pass"), QString(64, QLatin1Char('p')) },
                                       { QStringLiteral("data"), note } };
            QVERIFY2(QJsonDocument(carried).toJson(QJsonDocument::Compact).size() < 6000, "a note is too long for the line");
            const QJsonArray part = QJsonDocument::fromJson(note.toUtf8()).object().value(QStringLiteral("candidates")).toArray();
            QVERIFY(!part.isEmpty());
            for (const auto& one : part) {
                QCOMPARE(one.toObject(), candidates.at(told).toObject());
                told++;
            }
        }
        // every one of them, once, in the order they came
        QCOMPARE(told, 60);
        QVERIFY(candidateNotes(QJsonArray()).isEmpty());
        QCOMPARE(candidateNotes(QJsonArray{ candidates.at(0) }).size(), 1);
    }

    void readsMeetingPoints()
    {
        const auto points = readMeetingPoints(read("{\"iceServers\":[{\"urls\":[\"stun:stun.cloudflare.com:3478\",\"stun:stun.cloudflare.com:53\"]},{\"urls\":[\"turn:turn.cloudflare.c"
                          "om:3478?transport=udp\",\"turn:turn.cloudflare.com:3478?transport=tcp\",\"turns:turn.cloudflare.com:5349?transport=tcp\"],\"us"
                          "ername\":\"u\",\"credential\":\"c\"},{\"urls\":\"stun:plain.example\"},{\"urls\":[\"http://x\",\"stun:bad host:1\",\"stun:a:99999\"]}]}")
                                                  .value("iceServers")
                                                  .toArray());
        QCOMPARE(points.size(), 3);
        QCOMPARE(points.at(0), (MeetingPoint{ "stun.cloudflare.com", 3478, false, {}, {} }));
        QCOMPARE(points.at(1), (MeetingPoint{ "turn.cloudflare.com", 3478, true, "u", "c" }));
        QCOMPARE(points.at(2), (MeetingPoint{ "plain.example", 3478, false, {}, {} }));
    }

    void carriesAGame()
    {
        if (!PeerLink::supported())
            QSKIP("built without the connection library");
        // stands in for the world: sends everything back, then says goodbye
        QTcpServer world;
        QVERIFY(world.listen(QHostAddress::LocalHost, 0));
        int met = 0;
        QList<quint16> cameFrom;
        connect(&world, &QTcpServer::newConnection, this, [&world, &met, &cameFrom] {
            QTcpSocket* socket = world.nextPendingConnection();
            met++;
            cameFrom.append(socket->peerPort());
            connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                const QByteArray data = socket->readAll();
                socket->write(data);
                if (data.endsWith("bye"))
                    socket->disconnectFromHost();
            });
        });

        PeerLink* host = PeerLink::make(PeerLink::Side::Host, {});
        PeerLink* guest = PeerLink::make(PeerLink::Side::Friend, {});
        connect(host, &PeerLink::say, guest, &PeerLink::hear);
        connect(guest, &PeerLink::say, host, &PeerLink::hear);
        QSignalSpy ready(guest, &PeerLink::ready);
        QSignalSpy hostEnded(host, &PeerLink::ended);
        QSignalSpy notes(guest, &PeerLink::say);
        QSignalSpy turnedAway(host, &PeerLink::turnedAway);
        // the world's door opens for each connection the link announces, by the port it will come from
        QList<quint16> doors;
        connect(host, &PeerLink::wantsDoor, this, [host, &doors](quint16 from) {
            doors.append(from);
            QMetaObject::invokeMethod(host, [host, from] { host->doorOpen(from); }, Qt::QueuedConnection);
        });
        // the friend who was let in plays as Steve
        QMetaObject::invokeMethod(host, [host] { host->admit(QStringLiteral("Steve")); }, Qt::QueuedConnection);
        QMetaObject::invokeMethod(host, &PeerLink::start, Qt::QueuedConnection);
        QMetaObject::invokeMethod(guest, &PeerLink::start, Qt::QueuedConnection);
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        for (const auto& note : std::as_const(notes))
            QVERIFY2(note.at(0).toString().size() <= 8192, "the service does not pass longer notes on");

        // the game connects before the world is open
        QTcpSocket game;
        game.connectToHost(QHostAddress::LocalHost, static_cast<quint16>(ready.at(0).at(0).toUInt()));
        QVERIFY(game.waitForConnected());
        QByteArray sent = mcHandshake(2) + mcLoginStart("Steve");
        for (int i = 0; sent.size() < 3 * 1024 * 1024; i++)
            sent += QByteArray::number(i) + ' ';
        sent += "bye";
        game.write(sent);
        const quint16 port = world.serverPort();
        QMetaObject::invokeMethod(host, [host, port] { host->worldAt(port); }, Qt::QueuedConnection);

        QByteArray back;
        connect(&game, &QTcpSocket::readyRead, this, [&] { back += game.readAll(); });
        QTRY_COMPARE_WITH_TIMEOUT(back.size(), sent.size(), 30000);
        QVERIFY(back == sent);
        QTRY_COMPARE_WITH_TIMEOUT(game.state(), QAbstractSocket::UnconnectedState, 10000);
        QCOMPARE(met, 1);
        QCOMPARE(turnedAway.size(), 0);
        // it came from the port it was announced with, and from nowhere else
        QCOMPARE(doors.size(), 1);
        QCOMPARE(cameFrom, doors);

        // The port on the friend's PC takes anybody on that PC. Somebody who is not Steve is closed at the
        // host's end, and the world never hears of them, however often they try.
        for (int i = 0; i < 2; i++) {
            QTcpSocket stranger;
            stranger.connectToHost(QHostAddress::LocalHost, static_cast<quint16>(ready.at(0).at(0).toUInt()));
            QVERIFY(stranger.waitForConnected());
            stranger.write(mcHandshake(2) + mcLoginStart("Alex"));
            QTRY_COMPARE_WITH_TIMEOUT(stranger.state(), QAbstractSocket::UnconnectedState, 10000);
        }
        QTRY_COMPARE_WITH_TIMEOUT(turnedAway.size(), 1, 10000);
        QCOMPARE(met, 1);

        // one side hangs up, the other one notices
        QMetaObject::invokeMethod(guest, &PeerLink::hangUp, Qt::QueuedConnection);
        QTRY_COMPARE_WITH_TIMEOUT(hostEnded.size(), 1, 20000);
        host->deleteLater();
        guest->deleteLater();
    }

    void picksThePortsOfVoiceChat()
    {
        using namespace PortalAccount;
        // not the one Minecraft looks for worlds at, and the world's own number first
        QCOMPARE(voicePorts({ 50000, 4445, 53, 24454, 40000, 50000 }, 50000), (QList<quint16>{ 50000, 24454, 40000 }));
        QCOMPARE(voicePorts({ 2001, 2002, 2003, 2004, 2005 }, 0).size(), VoiceWay::kMostPorts);
        QList<quint16> ports;
        QVERIFY(readVoice(tellVoice({ 24454, 50000 }), ports));
        QCOMPARE(ports, (QList<quint16>{ 24454, 50000 }));
        QVERIFY(readVoice("{\"t\":\"voice\",\"ports\":[80,70000,-1,\"x\",2000]}", ports));
        QCOMPARE(ports, (QList<quint16>{ 2000 }));
        QVERIFY(!readVoice("{\"t\":\"mods\"}", ports));

        // both ways a program can listen, the second one is Java's
        for (const QHostAddress::SpecialAddress where : { QHostAddress::AnyIPv4, QHostAddress::Any, QHostAddress::LocalHost }) {
            QUdpSocket mod;
            QVERIFY(mod.bind(QHostAddress(where), 0));
            QVERIFY(udpPortsOf(QCoreApplication::applicationPid()).contains(mod.localPort()));
        }
    }

    // Each end by itself: on one PC both would want the same port. PeerStranger has the host's end on a real link.
    void carriesVoiceChat()
    {
        // Says back what it hears, and from whom.
        auto mod = std::make_unique<QUdpSocket>();
        QVERIFY(mod->bind(QHostAddress::Any, 0));
        const quint16 voice = mod->localPort();
        QSet<quint16> speakers;
        connect(mod.get(), &QUdpSocket::readyRead, this, [&] {
            while (mod && mod->hasPendingDatagrams()) {
                QByteArray said(4096, 0);
                QHostAddress from;
                quint16 port = 0;
                said.resize(mod->readDatagram(said.data(), said.size(), &from, &port));
                speakers.insert(port);
                mod->writeDatagram("heard " + said, from, port);
            }
        });
        QList<QByteArray> toHost;
        QList<QByteArray> toFriend;
        VoiceWay hostEnd(VoiceWay::End::Host, [&](const QByteArray& packet) { toFriend.append(packet); }, nullptr);
        hostEnd.setPorts({ voice });
        const auto packet = [voice](quint16 who, const QByteArray& words) {
            QByteArray out(4, 0);
            qToBigEndian(voice, out.data());
            qToBigEndian(who, out.data() + 2);
            return out + words;
        };
        hostEnd.take(packet(5001, "one"));
        hostEnd.take(packet(5002, "two"));
        QTRY_COMPARE(toFriend.size(), 2);
        QCOMPARE(speakers.size(), 2);
        QCOMPARE(QSet<QByteArray>(toFriend.begin(), toFriend.end()), (QSet<QByteArray>{ packet(5001, "heard one"), packet(5002, "heard two") }));
        // a port nobody named
        QByteArray elsewhere = packet(5001, "no");
        qToBigEndian(quint16(voice == 65535 ? voice - 1 : voice + 1), elsewhere.data());
        hostEnd.take(elsewhere);
        QTest::qWait(50);
        QCOMPARE(toFriend.size(), 2);
        mod.reset();

        // The friend's end takes the port, and only answers who spoke.
        VoiceWay friendEnd(VoiceWay::End::Friend, [&](const QByteArray& one) { toHost.append(one); }, nullptr);
        QCOMPARE(friendEnd.setPorts({ voice }), QList<quint16>());
        QUdpSocket game;
        QVERIFY(game.bind(QHostAddress::LocalHost, 0));
        game.writeDatagram("hello", QHostAddress::LocalHost, voice);
        QTRY_COMPARE(toHost.size(), 1);
        QCOMPARE(toHost.at(0), packet(game.localPort(), "hello"));
        friendEnd.take(packet(game.localPort(), "welcome"));
        QTRY_VERIFY(game.hasPendingDatagrams());
        QByteArray back(64, 0);
        back.resize(game.readDatagram(back.data(), back.size()));
        QCOMPARE(back, QByteArray("welcome"));
        friendEnd.setPorts({});
    }

    // Two launchers that talk beside the game.
    void saysAFewWordsBesideTheGame()
    {
        if (!PeerLink::supported())
            QSKIP("built without the connection library");
        const auto pair = [this](PeerLink*& host, PeerLink*& guest) {
            host = PeerLink::make(PeerLink::Side::Host, {});
            guest = PeerLink::make(PeerLink::Side::Friend, {});
            connect(host, &PeerLink::say, guest, &PeerLink::hear);
            connect(guest, &PeerLink::say, host, &PeerLink::hear);
            QMetaObject::invokeMethod(host, &PeerLink::start, Qt::QueuedConnection);
            QMetaObject::invokeMethod(guest, &PeerLink::start, Qt::QueuedConnection);
        };
        const auto tell = [](PeerLink* link, const QList<QByteArray>& words) { QMetaObject::invokeMethod(link, [link, words] { link->tell(words); }, Qt::QueuedConnection); };
        PeerLink* host = nullptr;
        PeerLink* guest = nullptr;
        pair(host, guest);
        QSignalSpy hostHears(host, &PeerLink::told);
        QSignalSpy guestHears(guest, &PeerLink::told);
        QSignalSpy hostEnded(host, &PeerLink::ended);
        QSignalSpy line(guest, &PeerLink::lineIs);
        QSignalSpy hostUp(host, &PeerLink::connected);
        QSignalSpy ready(guest, &PeerLink::ready);
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 20000);
        QTRY_COMPARE_WITH_TIMEOUT(hostUp.size(), 1, 20000);
        // Two links on one PC meet without anybody's help.
        QTRY_VERIFY(!line.isEmpty());
        QCOMPARE(line.first().at(0).value<Line>().way, Line::Way::SameNetwork);

        const QByteArray longest(PeerLink::kLongestWord, 'x');
        tell(guest, { "hello" });
        QTRY_COMPARE(hostHears.size(), 1);
        QCOMPARE(hostHears.at(0).at(0).toByteArray(), "hello");
        tell(host, { "one", longest });
        QTRY_COMPARE(guestHears.size(), 2);
        QCOMPARE(guestHears.at(0).at(0).toByteArray(), "one");
        QCOMPARE(guestHears.at(1).at(0).toByteArray(), longest);
        // What is too long is not sent at all.
        tell(guest, { longest + 'x' });
        tell(guest, { "still here" });
        QTRY_COMPARE(hostHears.size(), 2);
        QCOMPARE(hostHears.at(1).at(0).toByteArray(), "still here");
        // Nor more than a link carries: this side stops by itself.
        tell(guest, QList<QByteArray>(PeerLink::kMostWords, "again"));
        QTest::qWait(300);
        QCOMPARE(hostHears.size(), 2);
        QCOMPARE(hostEnded.size(), 0);
        host->deleteLater();
        guest->deleteLater();
    }

    // What a world runs is told to the friend who is in it, and to nobody who was sent away meanwhile.
    void onlySomebodyWhoIsInHearsTheMods()
    {
        if (!PeerLink::supported())
            QSKIP("built without the connection library");
        const Pair pair = linked();
        QVERIFY(pair.host && pair.guest);
        QSignalSpy words(pair.guest, &PeerLink::told);
        bool in = false;
        HostTalk host(pair.host, [&in] { return in; }, this);
        host.setWorld(oneModWorld(), "AbCdEfGh");
        GuestTalk guest(pair.guest, this);
        QList<std::optional<WorldMods>> heard;
        connect(&guest, &GuestTalk::heard, this, [&heard](const std::optional<WorldMods>& world) { heard.append(world); });
        // Not even a word that there is something to tell; the friend's side stops waiting by itself.
        QTRY_COMPARE_WITH_TIMEOUT(heard.size(), 1, 8000);
        QVERIFY(!heard.first());
        QCOMPARE(words.size(), 0);
        // Let in, and sent away again before the next question.
        in = true;
        ask(pair.guest);
        QTRY_VERIFY(words.size() > 0);
        const qsizetype told = words.size();
        in = false;
        ask(pair.guest);
        QTest::qWait(400);
        QCOMPARE(words.size(), told);
    }

    void aListIsToldTwiceAtMost()
    {
        if (!PeerLink::supported())
            QSKIP("built without the connection library");
        const Pair pair = linked();
        QVERIFY(pair.host && pair.guest);
        QSignalSpy words(pair.guest, &PeerLink::told);
        HostTalk host(pair.host, [] { return true; }, this);
        // Asked before the list is there: the friend hears once that it is coming, and gets it when it is.
        ask(pair.guest);
        ask(pair.guest);
        QTRY_COMPARE(words.size(), 1);
        QCOMPARE(words.at(0).at(0).toByteArray(), tellModsSoon());
        QTest::qWait(200);
        QCOMPARE(words.size(), 1);
        const qsizetype each = tellMods(oneModWorld()).size();
        host.setWorld(oneModWorld(), "AbCdEfGh");
        QTRY_COMPARE(words.size(), 1 + each);
        for (int i = 0; i < 4; i++)
            ask(pair.guest);
        QTRY_COMPARE(words.size(), 1 + 2 * each);
        QTest::qWait(300);
        QCOMPARE(words.size(), 1 + 2 * each);
        // The same shared pack, and another mark each time.
        QStringList marks;
        ModsHeard first;
        ModsHeard second;
        for (qsizetype i = 0; i < each; i++) {
            first.hear(words.at(1 + i).at(0).toByteArray());
            second.hear(words.at(1 + each + i).at(0).toByteArray());
        }
        QCOMPARE(first.state(), ModsHeard::State::Whole);
        QCOMPARE(second.state(), ModsHeard::State::Whole);
        QCOMPARE(first.world().mods, oneModWorld().mods);
        QVERIFY(!first.world().shared.isEmpty());
        QVERIFY(first.world().shared != second.world().shared);
        QCOMPARE(sharedMark("AbCdEfGh", first.world().salt), first.world().shared);
        QCOMPARE(sharedMark("AbCdEfGh", second.world().salt), second.world().shared);
    }

    // Hanging up and coming back starts neither the answers nor the wait over; the game getting here does.
    void aNewLinkIsTheSameStay()
    {
        if (!PeerLink::supported())
            QSKIP("built without the connection library");
        const auto stay = std::make_shared<HostTalk::Stay>();
        const Pair pair = linked();
        QVERIFY(pair.host && pair.guest);
        QSignalSpy words(pair.guest, &PeerLink::told);
        const auto each = static_cast<int>(tellMods(oneModWorld()).size());
        int told = 0;
        for (int link = 0; link < 5; link++) {
            HostTalk host(pair.host, [] { return true; }, this, stay);
            host.setWorld(oneModWorld(), {});
            ask(pair.guest);
            ask(pair.guest);
            told = std::min(told + HostTalk::kAnswers, HostTalk::kAnswersInAll);
            QTRY_COMPARE(words.size(), told * each);
            QTest::qWait(150);
            QCOMPARE(words.size(), told * each);
            host.over();
        }
        QCOMPARE(stay->answers, HostTalk::kAnswersInAll);
        QVERIFY(stay->used >= 5 * 150);
        // The time is up on a link that is new but for that, and nothing was even asked on it.
        stay->used = HostTalk::kPatience - 100;
        {
            HostTalk host(pair.host, [] { return true; }, this, stay);
            QSignalSpy late(&host, &HostTalk::tookTooLong);
            QTRY_COMPARE_WITH_TIMEOUT(late.size(), 1, 5000);
        }
        HostTalk host(pair.host, [] { return true; }, this, stay);
        host.arrived();
        QCOMPARE(stay->used, 0);
        QCOMPARE(stay->answers, 0);
    }

    void aHostWhoKeepsTheModsToThemselvesSaysSo()
    {
        if (!PeerLink::supported())
            QSKIP("built without the connection library");
        const Pair pair = linked();
        QVERIFY(pair.host && pair.guest);
        QSignalSpy words(pair.guest, &PeerLink::told);
        HostTalk host(pair.host, [] { return true; }, this);
        QSignalSpy nonsense(&host, &HostTalk::nonsense);
        host.setWorld({}, "AbCdEfGh");
        GuestTalk guest(pair.guest, this);
        QList<std::optional<WorldMods>> heard;
        connect(&guest, &GuestTalk::heard, this, [&heard](const std::optional<WorldMods>& world) { heard.append(world); });
        // At once, not after the wait for a launcher that never answers.
        QTRY_COMPARE_WITH_TIMEOUT(heard.size(), 1, 2000);
        QVERIFY(!heard.first());
        QCOMPARE(words.size(), 1);
        QCOMPARE(words.at(0).at(0).toByteArray(), tellNoMods());
        QCOMPARE(nonsense.size(), 0);
    }

    void aHostSeesThatTheyAreStillDeciding()
    {
        if (!PeerLink::supported())
            QSKIP("built without the connection library");
        const Pair pair = linked();
        QVERIFY(pair.host && pair.guest);
        HostTalk host(pair.host, [] { return true; }, this);
        host.setWorld(oneModWorld(), {});
        QVERIFY(!host.looking());
        GuestTalk guest(pair.guest, this);
        QTRY_VERIFY(host.looking());
        // They go in without fetching anything.
        guest.getting(100);
        QTRY_VERIFY(!host.looking());
        QCOMPARE(host.getting(), -1);
    }

    void aHostSeesHowFarTheModsAre()
    {
        if (!PeerLink::supported())
            QSKIP("built without the connection library");
        const Pair pair = linked();
        QVERIFY(pair.host && pair.guest);
        HostTalk host(pair.host, [] { return true; }, this);
        host.setWorld(oneModWorld(), {});
        QSignalSpy getting(&host, &HostTalk::gettingChanged);
        QSignalSpy nonsense(&host, &HostTalk::nonsense);
        GuestTalk guest(pair.guest, this);
        QSignalSpy heard(&guest, &GuestTalk::heard);
        QTRY_COMPARE(heard.size(), 1);
        // Steps of five, only forwards.
        for (int percent = 0; percent <= 42; percent++)
            guest.getting(percent);
        guest.getting(12);
        QTRY_COMPARE(host.getting(), 40);
        // and before the first of them, that they are looking at the list
        QCOMPARE(getting.size(), 10);
        QVERIFY(!host.looking());
        guest.getting(100);
        QTRY_COMPARE(host.getting(), -1);
        // Their game is there: what comes after that is not shown any more.
        host.arrived();
        QMetaObject::invokeMethod(pair.guest, [link = pair.guest] { link->tell({ tellGetting(50) }); }, Qt::QueuedConnection);
        QTest::qWait(200);
        QCOMPARE(host.getting(), -1);
        QCOMPARE(nonsense.size(), 0);
        QMetaObject::invokeMethod(pair.guest, [link = pair.guest] { link->tell({ "{\"t\":\"getting\",\"percent\":4000}" }); }, Qt::QueuedConnection);
        QMetaObject::invokeMethod(pair.guest, [link = pair.guest] { link->tell({ QByteArray("\0\x01rm -rf", 9) }); }, Qt::QueuedConnection);
        QTRY_VERIFY(nonsense.size() >= 1);
        QCOMPARE(host.getting(), -1);
    }

    void measuresTheLineCalmly()
    {
        int best = -1;
        int slow = 0;
        Line line = measured({}, -1, best, slow);
        QCOMPARE(line.delay, -1);
        line = measured(line, 40, best, slow);
        QCOMPARE(line.delay, 40);
        // A flicker is not news.
        QCOMPARE(measured(line, 44, best, slow).delay, 40);
        QCOMPARE(measured(line, 60, best, slow).delay, 60);
        // Far above its best three times in a row: something fills it up.
        for (int i = 0; i < 2; i++) {
            line = measured(line, 300, best, slow);
            QVERIFY(!line.busy);
        }
        line = measured(line, 300, best, slow);
        QVERIFY(line.busy);
        line = measured(line, 45, best, slow);
        QVERIFY(!line.busy);
        // A line that was long from the start is only long.
        best = -1;
        slow = 0;
        Line distant;
        for (int i = 0; i < 6; i++)
            distant = measured(distant, 250, best, slow);
        QVERIFY(!distant.busy);
    }

    void saysWhyTwoPcsDoNotMeet()
    {
        QCOMPARE(whyStuck(false, true, true), Stuck::Silent);
        QCOMPARE(whyStuck(true, false, true), Stuck::OwnNetwork);
        QCOMPARE(whyStuck(true, false, false), Stuck::OwnNetwork);
        QCOMPARE(whyStuck(true, true, false), Stuck::TheirNetwork);
        QCOMPARE(whyStuck(true, true, true), Stuck::BothWays);
        QVERIFY(stuckWords(Stuck::TheirNetwork, "Juniper").contains("Juniper"));
    }
};

QTEST_GUILESS_MAIN(PortalAccountTest)

#include "PortalAccount_test.moc"
