// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include "portalsocial/PlayerLog.h"

using namespace PortalSocial;

namespace {

const QString Kelp = QStringLiteral("2b7e1a9c4f3d4e8aa1c0b5d6e7f80912");
const qint64 Day = 24LL * 3600 * 1000;
const qint64 T0 = 1765000000000LL;

QString key(char c)
{
    return QString(40, QLatin1Char(c));
}

PlayerLog::Look look(char c, bool slim = false)
{
    PlayerLog::Look l;
    l.key = key(c);
    l.slim = slim;
    return l;
}

PlayerLog::Back noCape()
{
    return {};
}

PlayerLog::Back cape(char c)
{
    PlayerLog::Back b;
    b.key = key(c);
    return b;
}

QByteArray profile(const QString& id, const QString& name, const QJsonObject& textures)
{
    const QByteArray inner = QJsonDocument(QJsonObject{ { "profileId", id }, { "profileName", name }, { "textures", textures } }).toJson(QJsonDocument::Compact);
    const QJsonObject property{ { "name", "textures" }, { "value", QString::fromLatin1(inner.toBase64()) } };
    return QJsonDocument(QJsonObject{ { "id", id }, { "name", name }, { "properties", QJsonArray{ property } } }).toJson(QJsonDocument::Compact);
}

QStringList names(const PlayerRecord* r)
{
    QStringList out;
    for (const NameSpell& n : r->names)
        out.append(n.name);
    return out;
}

void writeFile(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

}  // namespace

class PlayerLogTest : public QObject {
    Q_OBJECT

   private slots:
    void readsAProfileWithSlimArmsAndACape()
    {
        const auto p = parseMojangProfile(profile(Kelp, "KelpForest",
                                                  QJsonObject{ { "SKIN", QJsonObject{ { "url", "http://textures.minecraft.net/texture/abc123" },
                                                                                      { "metadata", QJsonObject{ { "model", "slim" } } } } },
                                                               { "CAPE", QJsonObject{ { "url", "http://textures.minecraft.net/texture/cafe01" } } } }));
        QVERIFY(p.ok);
        QCOMPARE(p.id, Kelp);
        QCOMPARE(p.name, QStringLiteral("KelpForest"));
        QCOMPARE(p.skinUrl, QStringLiteral("https://textures.minecraft.net/texture/abc123"));
        QVERIFY(p.slim);
        QCOMPARE(p.capeUrl, QStringLiteral("https://textures.minecraft.net/texture/cafe01"));
    }

    void aProfileWithNoSkinWearsTheDefault()
    {
        // Java's hash of the all-zero UUID is 0, so Steve; ...01 hashes to 1, so Alex.
        const QString steve = QStringLiteral("00000000000000000000000000000000");
        const QString alex = QStringLiteral("00000000000000000000000000000001");
        QVERIFY(!defaultSkinIsSlim(steve));
        QVERIFY(defaultSkinIsSlim(alex));
        QVERIFY(defaultSkinIsSlim(QStringLiteral("00000000-0000-0001-0000-000000000000")));
        QVERIFY(!defaultSkinIsSlim(QStringLiteral("00000001-0000-0000-0000-000000000001")));
        const auto none = parseMojangProfile(profile(alex, "Pim", QJsonObject{}));
        QVERIFY(none.ok);
        QVERIFY(none.skinUrl.isEmpty());
        QVERIFY(none.slim);
        QVERIFY(none.capeUrl.isEmpty());
        QVERIFY(defaultSkinUrl(true).startsWith(QLatin1String("https://textures.minecraft.net/texture/")));
        QVERIFY(defaultSkinUrl(true) != defaultSkinUrl(false));
    }

    void refusesWhatIsNotAProfile()
    {
        QVERIFY(!parseMojangProfile("not json").ok);
        QVERIFY(!parseMojangProfile("{}").ok);
        QVERIFY(!parseMojangProfile(profile("Notch", "Notch", QJsonObject{})).ok);
        QVERIFY(!parseMojangProfile(profile(Kelp, "has spaces", QJsonObject{})).ok);
        // Textures that are not on Mojang's host are dropped, not followed.
        const auto elsewhere = parseMojangProfile(profile(Kelp, "KelpForest", QJsonObject{ { "SKIN", QJsonObject{ { "url", "https://example.com/skin.png" } } },
                                                                                            { "CAPE", QJsonObject{ { "url", "https://textures.minecraft.net.evil/c" } } } }));
        QVERIFY(elsewhere.ok);
        QVERIFY(elsewhere.skinUrl.isEmpty());
        QVERIFY(elsewhere.capeUrl.isEmpty());
        // Broken base64 in the textures is no answer at all.
        const QByteArray broken = QJsonDocument(QJsonObject{ { "id", Kelp }, { "name", "KelpForest" },
                                                             { "properties", QJsonArray{ QJsonObject{ { "name", "textures" }, { "value", "%%%not base64%%%" } } } } })
                                      .toJson();
        QVERIFY(!parseMojangProfile(broken).ok);
    }

    void uuidsWithAndWithoutDashes()
    {
        QCOMPARE(plainUuid("2B7E1A9C-4F3D-4E8A-A1C0-B5D6E7F80912"), Kelp);
        QCOMPARE(dashedUuid(Kelp), QStringLiteral("2b7e1a9c-4f3d-4e8a-a1c0-b5d6e7f80912"));
        QVERIFY(plainUuid("../../evil").isEmpty());
        QVERIFY(dashedUuid("nope").isEmpty());
    }

    void readsAUsercache()
    {
        const QByteArray cache = R"([
            {"name":"KelpForest","uuid":"2b7e1a9c-4f3d-4e8a-a1c0-b5d6e7f80912","expiresOn":"2026-04-10 12:00:00 +0200"},
            {"name":"bad name","uuid":"2b7e1a9c-4f3d-4e8a-a1c0-b5d6e7f80912","expiresOn":"2026-04-10 12:00:00 +0000"},
            {"name":"Nobody","uuid":"not-a-uuid","expiresOn":"2026-04-10 12:00:00 +0000"},
            {"name":"NoDate","uuid":"00000000-0000-0000-0000-000000000001","expiresOn":"soon"}
        ])";
        const auto lines = parseUsercache(cache);
        QCOMPARE(lines.size(), 2);
        QCOMPARE(lines.at(0).uuid, Kelp);
        QCOMPARE(lines.at(0).name, QStringLiteral("KelpForest"));
        // A month before it runs out, in UTC: 10 March, 10:00.
        QCOMPARE(QDateTime::fromMSecsSinceEpoch(lines.at(0).seenAt, QTimeZone::UTC), QDateTime(QDate(2026, 3, 10), QTime(10, 0), QTimeZone::UTC));
        QCOMPARE(lines.at(1).seenAt, qint64(0));
        QVERIFY(parseUsercache("garbage").isEmpty());
    }

    void capeSheets()
    {
        QVERIFY(capeShape(QSize(64, 32)).ok);
        QCOMPARE(capeShape(QSize(64, 32)).frames, 1);
        QCOMPARE(capeShape(QSize(128, 64)).scale, 2);
        QCOMPARE(capeShape(QSize(64, 96)).frames, 3);
        QCOMPARE(capeShape(QSize(128, 256)).frames, 4);
        QVERIFY(!capeShape(QSize(64, 33)).ok);
        QVERIFY(!capeShape(QSize(22, 17)).ok);
        QVERIFY(!capeShape(QSize(96, 48)).ok);
    }

    void aNameChangeIsANewSpell()
    {
        PlayerLog log;
        QVERIFY(log.sawProfile(Kelp, "Kelp", look('a'), noCape(), T0));
        // The same an hour later moves the end of the spell only.
        log.sawProfile(Kelp, "Kelp", look('a'), noCape(), T0 + 3600000);
        // Changed while Portal was closed: next look, a new name.
        QVERIFY(log.sawProfile(Kelp, "KelpForest", look('a'), noCape(), T0 + 5 * Day));
        const PlayerRecord* r = log.find(Kelp);
        QVERIFY(r);
        QCOMPARE(names(r), (QStringList{ "Kelp", "KelpForest" }));
        QCOMPARE(r->names.at(0).first, T0);
        QCOMPARE(r->names.at(0).last, T0 + 3600000);
        QCOMPARE(r->names.at(1).first, T0 + 5 * Day);
        QCOMPARE(r->currentName(), QStringLiteral("KelpForest"));
        // And back again is a third spell, not the first one stretched over the second.
        log.sawProfile(Kelp, "Kelp", look('a'), noCape(), T0 + 9 * Day);
        QCOMPARE(names(log.find(Kelp)), (QStringList{ "Kelp", "KelpForest", "Kelp" }));
        QCOMPARE(log.find(Kelp)->currentName(), QStringLiteral("Kelp"));
        QCOMPARE(log.find(Kelp)->since(), T0);
    }

    void aSightingSoonAfterTheLastIsNotWorthAWrite()
    {
        PlayerLog log;
        log.sawProfile(Kelp, "Kelp", look('a'), noCape(), T0);
        log.markSaved();
        QVERIFY(!log.sawProfile(Kelp, "Kelp", look('a'), noCape(), T0 + 60000));
        QVERIFY(!log.isDirty());
        QCOMPARE(log.find(Kelp)->names.last().last, T0 + 60000);
        QVERIFY(log.sawProfile(Kelp, "Kelp", look('a'), noCape(), T0 + PlayerLog::QuietMs + 60000));
        QVERIFY(log.isDirty());
    }

    void linkedNamesAndOlderSightings()
    {
        PlayerLog log;
        // Known by a link, with no date.
        QVERIFY(log.sawName(Kelp, "OldKelp", 0, "linked"));
        QVERIFY(!log.sawName(Kelp, "OldKelp", 0, "linked"));
        QCOMPARE(log.find(Kelp)->currentName(), QStringLiteral("OldKelp"));
        log.sawProfile(Kelp, "KelpForest", look('a'), noCape(), T0 + 10 * Day);
        // A usercache from before puts the old name where it belongs, and takes its date.
        QVERIFY(log.sawName(Kelp, "OldKelp", T0, "usercache"));
        const PlayerRecord* r = log.find(Kelp);
        QCOMPARE(names(r), (QStringList{ "OldKelp", "KelpForest" }));
        QVERIFY(r->names.at(0).dated());
        // A guess that lands inside a spell already seen does not split it.
        QVERIFY(!log.sawName(Kelp, "Intruder", T0 + 10 * Day, "usercache"));
        QCOMPARE(names(log.find(Kelp)), (QStringList{ "OldKelp", "KelpForest" }));
        // The game saw the old name later still: the spell grows toward the new one.
        log.sawName(Kelp, "OldKelp", T0 + 2 * Day, "game");
        QCOMPARE(log.find(Kelp)->names.at(0).last, T0 + 2 * Day);
        QCOMPARE(log.find(Kelp)->currentName(), QStringLiteral("KelpForest"));
    }

    void aLinkOutranksAGuessFromAUsercache()
    {
        PlayerLog log;
        log.sawName(Kelp, "juniper_berry", 0, "linked");
        log.sawName(Kelp, "JuniperBerry", T0, "usercache");
        // The cache only guessed when; the link was made on purpose, so it is the name until Mojang says.
        QCOMPARE(log.find(Kelp)->currentName(), QStringLiteral("juniper_berry"));
        log.sawProfile(Kelp, "juniper_berry", look('a'), noCape(), T0 + 30 * Day);
        QCOMPARE(log.find(Kelp)->currentName(), QStringLiteral("juniper_berry"));
        QCOMPARE(names(log.find(Kelp)), (QStringList{ "JuniperBerry", "juniper_berry" }));
        log.sawName(Kelp, "Juniper", T0 + 40 * Day, "game");
        QCOMPARE(log.find(Kelp)->currentName(), QStringLiteral("Juniper"));
    }

    void skinsAndCapes()
    {
        PlayerLog log;
        log.sawProfile(Kelp, "Kelp", look('a', true), cape('c'), T0);
        log.sawProfile(Kelp, "Kelp", look('b'), noCape(), T0 + Day);
        log.sawProfile(Kelp, "Kelp", look('a', true), noCape(), T0 + 2 * Day);
        const PlayerRecord* r = log.find(Kelp);
        QCOMPARE(r->skins.size(), 2);
        QCOMPARE(r->wearing, key('a'));
        QCOMPARE(r->skins.first().key, key('a'));
        QCOMPARE(r->skins.first().spells, 2);
        QVERIFY(r->skins.first().slim);
        QCOMPARE(r->skins.first().first, T0);
        QCOMPARE(r->skins.first().last, T0 + 2 * Day);
        QVERIFY(r->capeKnown);
        QVERIFY(r->cape.isEmpty());
        QCOMPARE(r->capes.size(), 1);
        QCOMPARE(r->capes.first().key, key('c'));
        // An older skin from a cache does not take over from what Mojang said since.
        log.sawSkin(Kelp, look('d'), T0 - Day, "cache");
        QCOMPARE(log.find(Kelp)->wearing, key('a'));
        QCOMPARE(log.find(Kelp)->skins.last().key, key('d'));
        QCOMPARE(log.find(Kelp)->since(), T0 - Day);
    }

    void aPlayerMojangNoLongerKnows()
    {
        PlayerLog log;
        log.sawProfile(Kelp, "Kelp", look('a'), noCape(), T0);
        log.markSaved();
        log.sawChecked(Kelp, T0 + 60000, true);
        QVERIFY(log.isDirty());
        QCOMPARE(log.find(Kelp)->missing, T0 + 60000);
        PlayerLog again;
        QVERIFY(again.parse(log.serialize()));
        QCOMPARE(again.find(Kelp)->missing, T0 + 60000);
        // Seen again: known again.
        again.sawProfile(Kelp, "Kelp", look('a'), noCape(), T0 + Day);
        QCOMPARE(again.find(Kelp)->missing, qint64(0));
        // A stranger Mojang never knew is not written down at all.
        log.sawChecked(QStringLiteral("00000000000000000000000000000009"), T0, true);
        QVERIFY(!log.find(QStringLiteral("00000000000000000000000000000009")));
    }

    void playedTogether()
    {
        PlayerLog log;
        QVERIFY(log.sawTogether(Kelp, "Team BlissSMP", T0));
        log.sawTogether(Kelp, "Team BlissSMP", T0 + 20 * 60000);
        QCOMPARE(log.find(Kelp)->met.size(), 1);
        QCOMPARE(log.find(Kelp)->met.first().last, T0 + 20 * 60000);
        QVERIFY(log.sawTogether(Kelp, "Team BlissSMP", T0 + Day));
        QVERIFY(log.sawTogether(Kelp, "Skyblock but cursed", T0 + Day + 60000));
        QCOMPARE(log.find(Kelp)->met.size(), 3);
        QCOMPARE(log.find(Kelp)->met.first().instance, QStringLiteral("Skyblock but cursed"));
    }

    void keepsItsSize()
    {
        PlayerLog log;
        for (int i = 0; i < PlayerLog::MaxNames + 20; i++)
            log.sawName(Kelp, QStringLiteral("Name%1").arg(i), T0 + i * Day, "mojang");
        QCOMPARE(log.find(Kelp)->names.size(), PlayerLog::MaxNames);
        QCOMPARE(log.find(Kelp)->currentName(), QStringLiteral("Name%1").arg(PlayerLog::MaxNames + 19));
    }

    void writesAndReadsItBack()
    {
        PlayerLog log;
        log.sawName(Kelp, "OldKelp", 0, "linked");
        log.sawProfile(Kelp, "KelpForest", look('a', true), cape('c'), T0);
        log.sawTogether(Kelp, "Team BlissSMP", T0);
        log.markSeeded();
        PlayerLog again;
        int format = 0;
        QVERIFY(again.parse(log.serialize(), &format));
        QCOMPARE(format, PlayerLog::FormatVersion);
        QVERIFY(again.seeded());
        const PlayerRecord* r = again.find(Kelp);
        QVERIFY(r);
        QCOMPARE(names(r), (QStringList{ "OldKelp", "KelpForest" }));
        QCOMPARE(r->wearing, key('a'));
        QCOMPARE(r->cape, key('c'));
        QVERIFY(r->capeKnown);
        QVERIFY(r->skins.first().slim);
        QCOMPARE(r->skins.first().cape, key('c'));
        QCOMPARE(r->met.size(), 1);
        QCOMPARE(again.serialize(), log.serialize());
    }

    void readsWhatItCanOfALineThatIsWrong()
    {
        // One player with a bad uuid, a name that is not a name and a skin with no key; the rest stays.
        const QByteArray data = QJsonDocument(QJsonObject{
                                                  { "format", 1 },
                                                  { "players", QJsonObject{ { "nope", QJsonObject{} },
                                                                            { Kelp, QJsonObject{ { "names", QJsonArray{ QJsonObject{ { "name", "a b" } },
                                                                                                                        QJsonObject{ { "name", "Kelp" }, { "first", double(T0) }, { "last", double(T0) } } } },
                                                                                                 { "skins", QJsonArray{ QJsonObject{ { "key", "../x" } } } },
                                                                                                 { "wearing", "../x" } } } } } })
                                    .toJson();
        PlayerLog log;
        QVERIFY(log.parse(data));
        QCOMPARE(log.count(), 1);
        QCOMPARE(names(log.find(Kelp)), QStringList{ "Kelp" });
        QVERIFY(log.find(Kelp)->skins.isEmpty());
        QVERIFY(log.find(Kelp)->wearing.isEmpty());
    }

    void aMissingFileIsAFreshStart()
    {
        QTemporaryDir dir;
        PlayerLog log(dir.path());
        QCOMPARE(log.load(), PlayerLog::Loaded::Fresh);
        QCOMPARE(log.count(), 0);
        QVERIFY(log.save());
        log.sawName(Kelp, "Kelp", T0, "game");
        QVERIFY(log.save());
        QVERIFY(QFile::exists(log.filePath()));
        PlayerLog again(dir.path());
        QCOMPARE(again.load(), PlayerLog::Loaded::Read);
        QCOMPARE(again.find(Kelp)->currentName(), QStringLiteral("Kelp"));
    }

    void aDamagedFileIsSetAside()
    {
        QTemporaryDir dir;
        writeFile(QDir(dir.path()).filePath("players.json"), "{\"format\":1,\"players\":{\"2b7e");
        PlayerLog log(dir.path());
        QCOMPARE(log.load(), PlayerLog::Loaded::SetAside);
        QCOMPARE(log.count(), 0);
        QVERIFY(log.setAsidePath().endsWith(QLatin1String("players.json.bad")));
        QVERIFY(QFile::exists(log.setAsidePath()));
        QVERIFY(!QFile::exists(log.filePath()));
        QVERIFY(!log.readOnly());
        // A second damaged file does not overwrite the first one set aside.
        writeFile(log.filePath(), "\xff\xfe garbage");
        PlayerLog again(dir.path());
        QCOMPARE(again.load(), PlayerLog::Loaded::SetAside);
        QVERIFY(again.setAsidePath().endsWith(QLatin1String("players.json.1.bad")));
        // An empty file is damaged too.
        writeFile(log.filePath(), "");
        PlayerLog third(dir.path());
        QCOMPARE(third.load(), PlayerLog::Loaded::SetAside);
    }

    void somebodyIsFoundByANameTheyHad()
    {
        QTemporaryDir dir;
        PlayerLog log(dir.path());
        const QString moss = QStringLiteral("5c0e1a9c4f3d4e8aa1c0b5d6e7f80934");
        const QString only = QStringLiteral("7d0e1a9c4f3d4e8aa1c0b5d6e7f80956");
        log.sawName(Kelp, "Juniper", T0, "game");
        log.sawName(Kelp, "Alba", T0 + 40 * Day, "game");
        log.sawTogether(Kelp, "atm", T0 + 40 * Day);
        log.sawName(moss, "Balthasar", T0, "game");
        log.sawTogether(moss, "atm", T0 + 50 * Day);
        log.sawName(only, "Alone", T0, "mojang");  // a profile that was looked at, never played with
        const auto names = [&log](const QString& text) {
            QStringList out;
            for (const PlayerLog::Known& one : log.search(text, 6))
                out.append(one.was.isEmpty() ? one.name : one.name + QStringLiteral(" was ") + one.was);
            return out;
        };
        QCOMPARE(names("al"), (QStringList{ "Alba", "Balthasar" }));
        QCOMPARE(names("JUNI"), QStringList{ "Alba was Juniper" });
        QCOMPARE(names(""), (QStringList{ "Balthasar", "Alba" }));
        QVERIFY(names("zz").isEmpty());
        QCOMPARE(log.search("al", 1).size(), 1);
    }

    void aNewerPortalsFileIsOnlyRead()
    {
        QTemporaryDir dir;
        const QByteArray newer = QJsonDocument(QJsonObject{ { "format", PlayerLog::FormatVersion + 1 },
                                                            { "players", QJsonObject{ { Kelp, QJsonObject{ { "names", QJsonArray{ QJsonObject{
                                                                                                                       { "name", "Kelp" }, { "first", double(T0) }, { "last", double(T0) } } } },
                                                                                                           { "somethingNew", true } } } } } })
                                   .toJson();
        writeFile(QDir(dir.path()).filePath("players.json"), newer);
        PlayerLog log(dir.path());
        QCOMPARE(log.load(), PlayerLog::Loaded::Newer);
        QVERIFY(log.readOnly());
        QCOMPARE(log.find(Kelp)->currentName(), QStringLiteral("Kelp"));
        log.sawName(Kelp, "KelpForest", T0 + Day, "mojang");
        QVERIFY(!log.save());
        QFile file(log.filePath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), newer);
        // One that cannot be read at all is left as it is too, not set aside.
        writeFile(log.filePath(), "{\"format\":99,\"players\":[]}");
        PlayerLog strange(dir.path());
        QCOMPARE(strange.load(), PlayerLog::Loaded::Newer);
        QCOMPARE(strange.count(), 0);
        QVERIFY(strange.setAsidePath().isEmpty());
    }

    void entriesWithoutTheirPictureAreDropped()
    {
        QTemporaryDir dir;
        PlayerLog log(dir.path());
        log.load();
        log.sawProfile(Kelp, "Kelp", look('a'), cape('c'), T0);
        writeFile(log.texturePath(key('a')), "png");
        QVERIFY(log.save());
        PlayerLog again(dir.path());
        QCOMPARE(again.load(), PlayerLog::Loaded::Read);
        QCOMPARE(again.find(Kelp)->skins.size(), 1);
        // The cape's picture was never written: its entry goes, and nothing points at it.
        QVERIFY(again.find(Kelp)->capes.isEmpty());
        QVERIFY(again.find(Kelp)->cape.isEmpty());
        QCOMPARE(again.textureKeys(), QSet<QString>{ key('a') });
    }
};

QTEST_GUILESS_MAIN(PlayerLogTest)

#include "PlayerLog_test.moc"
