// SPDX-License-Identifier: GPL-3.0-only
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "minecraft/skins/SkinList.h"
#include "wardrobe/LaunchOutfit.h"
#include "wardrobe/OutfitStore.h"
#include "wardrobe/SkinFiles.h"
#include "wardrobe/WearPlan.h"
#include "wardrobe/WearTransport.h"

using Wardrobe::Outfit;
using Wardrobe::OutfitStore;

namespace {

QByteArray readAll(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void write(const QString& path, const QByteArray& data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QImage skinPicture(int width, int height, QRgb color)
{
    QImage image(width, height, QImage::Format_ARGB32);
    image.fill(color);
    return image;
}

QByteArray pngOf(const QImage& image)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return buffer.data();
}

QByteArray indexOf(const QJsonArray& skins)
{
    return QJsonDocument(QJsonObject{ { "skins", skins } }).toJson();
}

QJsonObject indexEntry(const QString& name, const QString& model, const QString& capeId, const QString& url)
{
    return { { "name", name }, { "model", model }, { "capeId", capeId }, { "url", url } };
}

const SkinModel* named(const SkinList::Listing& listing, const QString& name)
{
    for (const SkinModel& skin : listing.skins) {
        if (skin.name() == name)
            return &skin;
    }
    return nullptr;
}

const QString redAddress = QStringLiteral("https://textures.example/texture/red");

// An account that wears a red skin with wide arms and no cape.
SkinList::AccountSkin wearsRed()
{
    return { "Player", redAddress, pngOf(skinPicture(64, 64, qRgb(200, 0, 0))), "CLASSIC", QString() };
}

}  // namespace

class WardrobeTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- outfits

    void outfitsRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-wardrobe.json");
        QString first;
        {
            OutfitStore store(path);
            first = store.add("Everyday", "Fox onesie", true, "vortex").id;
            const QString second = store.add("Server night", "Ember knight", false, QString()).id;
            QVERIFY(store.assign(second, { "inst-1", "inst-0" }));
            store.setOrigin("Fox onesie", "player");
            QVERIFY(store.flush());
            QVERIFY(!store.isDirty());
        }
        OutfitStore again(path);
        QCOMPARE(again.outfits().size(), 2);
        // Newest first
        QCOMPARE(again.outfits().at(0).name, QString("Server night"));
        QCOMPARE(again.outfits().at(0).instances, QStringList({ "inst-1", "inst-0" }));
        const Outfit* everyday = again.find(first);
        QVERIFY(everyday);
        QCOMPARE(everyday->skin, QString("Fox onesie"));
        QVERIFY(everyday->slim);
        QCOMPARE(everyday->capeId, QString("vortex"));
        QCOMPARE(again.origin("Fox onesie"), QString("player"));
        QCOMPARE(again.origin("nothing"), QString());
    }

    void idsAreDistinct()
    {
        QTemporaryDir dir;
        OutfitStore store(dir.filePath("w.json"));
        QSet<QString> seen;
        for (int i = 0; i < 50; i++)
            seen.insert(store.add("Outfit", "Skin", false, QString()).id);
        QCOMPARE(seen.size(), 50);
        // Short and readable, counting up
        QCOMPARE(store.outfits().last().id, QString("outfit-1"));
        QCOMPARE(store.outfits().first().id, QString("outfit-50"));
        // Deleting the newest and adding again never reuses a number that is still in use
        const QString newest = store.outfits().first().id;
        store.remove(store.outfits().at(10).id);
        QVERIFY(store.add("Again", "Skin", false, QString()).id != newest);
    }

    void aSkinIsTiedToOneOutfitPerInstance()
    {
        QTemporaryDir dir;
        OutfitStore store(dir.filePath("w.json"));
        const QString a = store.add("A", "Skin", false, QString()).id;
        const QString b = store.add("B", "Skin", false, QString()).id;
        QVERIFY(store.assign(a, { "one", "two", "two" }));
        QCOMPARE(store.find(a)->instances, QStringList({ "one", "two" }));
        // Giving "two" to the other outfit takes it away from the first
        QVERIFY(store.assign(b, { "two", "three" }));
        QCOMPARE(store.find(a)->instances, QStringList({ "one" }));
        QCOMPARE(store.find(b)->instances, QStringList({ "two", "three" }));
        QCOMPARE(store.forInstance("two")->id, b);
        QCOMPARE(store.forInstance("one")->id, a);
        QVERIFY(!store.forInstance("four"));
        QVERIFY(!store.forInstance(QString()));
        QVERIFY(!store.assign("outfit-nope", { "x" }));
    }

    void renameAndRemove()
    {
        QTemporaryDir dir;
        OutfitStore store(dir.filePath("w.json"));
        QSignalSpy changed(&store, &OutfitStore::changed);
        const QString id = store.add("  Cozy  ", "Skin", false, QString()).id;
        QCOMPARE(store.find(id)->name, QString("Cozy"));
        QVERIFY(!store.rename(id, "   "));
        QVERIFY(store.rename(id, "Cosy"));
        QCOMPARE(store.find(id)->name, QString("Cosy"));
        QVERIFY(!store.rename("outfit-nope", "x"));
        QVERIFY(store.remove(id));
        QVERIFY(!store.remove(id));
        QVERIFY(store.outfits().isEmpty());
        QVERIFY(changed.size() >= 3);
    }

    void outfitsFollowTheirSkin()
    {
        QTemporaryDir dir;
        OutfitStore store(dir.filePath("w.json"));
        const QString keep = store.add("Keep", "Other", false, QString()).id;
        const QString moved = store.add("Moved", "Old name", true, "tide").id;
        const QString gone = store.add("Gone", "Old name", false, QString()).id;
        store.setOrigin("Old name", "file");

        store.skinRenamed("Old name", "New name");
        QCOMPARE(store.find(moved)->skin, QString("New name"));
        QCOMPARE(store.find(gone)->skin, QString("New name"));
        QCOMPARE(store.find(keep)->skin, QString("Other"));
        QCOMPARE(store.origin("New name"), QString("file"));
        QCOMPARE(store.origin("Old name"), QString());

        // Deleting the skin deletes its outfits and says which
        const QStringList dropped = store.skinRemoved("New name");
        QCOMPARE(dropped.size(), 2);
        QVERIFY(dropped.contains(moved));
        QVERIFY(dropped.contains(gone));
        QCOMPARE(store.outfits().size(), 1);
        QCOMPARE(store.origin("New name"), QString());
        QVERIFY(store.skinRemoved("nothing").isEmpty());
    }

    void changingANoteIsNotAnOutfitChange()
    {
        QTemporaryDir dir;
        OutfitStore store(dir.filePath("w.json"));
        QSignalSpy changed(&store, &OutfitStore::changed);
        store.setOrigin("Skin", "url");
        QCOMPARE(changed.size(), 0);
        QVERIFY(store.isDirty());
    }

    void damagedFileIsSetAside()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("w.json");
        write(path, "{ this is not json");
        {
            OutfitStore store(path);
            QVERIFY(store.outfits().isEmpty());
            QVERIFY(!store.setAsidePath().isEmpty());
            QCOMPARE(readAll(store.setAsidePath()), QByteArray("{ this is not json"));
            store.add("Fresh", "Skin", false, QString());
            QVERIFY(store.flush());
        }
        // The new file is good and the old one is still there
        OutfitStore again(path);
        QCOMPARE(again.outfits().size(), 1);
        QVERIFY(again.setAsidePath().isEmpty());
        QVERIFY(QFileInfo::exists(path + ".bad"));
    }

    void oddEntriesAreSkippedNotFatal()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("w.json");
        const QByteArray json = R"({
            "version": 1,
            "outfits": [
                { "id": "a", "name": "Good", "skin": "S1", "instances": ["x", "x", "y"] },
                { "id": "a", "name": "Same id", "skin": "S1" },
                { "id": "b", "name": "", "skin": "S1" },
                { "id": "c", "name": "No skin" },
                { "name": "No id", "skin": "S1" },
                { "id": "d", "name": "Takes x too", "skin": "S2", "instances": ["x", "z"] },
                7,
                "text"
            ],
            "origins": { "S1": "file", "S2": "", "S3": 5 }
        })";
        write(path, json);
        OutfitStore store(path);
        QCOMPARE(store.outfits().size(), 2);
        QCOMPARE(store.find("a")->instances, QStringList({ "x", "y" }));
        // An instance has one outfit; the first one in the file keeps it
        QCOMPARE(store.find("d")->instances, QStringList({ "z" }));
        QCOMPARE(store.origin("S1"), QString("file"));
        QCOMPARE(store.origin("S2"), QString());
        QVERIFY(store.setAsidePath().isEmpty());
    }

    void aNewerFileIsKeptAsACopy()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("w.json");
        write(path, R"({ "version": 99, "outfits": [ { "id": "a", "name": "Future", "skin": "S" } ], "extra": true })");
        OutfitStore store(path);
        // What is understood is used, and the original is not lost to the next save
        QCOMPARE(store.outfits().size(), 1);
        QVERIFY(!store.setAsidePath().isEmpty());
        QVERIFY(readAll(store.setAsidePath()).contains("\"extra\""));
    }

    void savingNeverLeavesAHalfFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sub/folder/w.json");
        OutfitStore store(path);
        store.add("One", "Skin", false, QString());
        QVERIFY(store.flush());
        const QJsonObject root = QJsonDocument::fromJson(readAll(path)).object();
        QCOMPARE(root["version"].toInt(), OutfitStore::FormatVersion);
        QCOMPARE(root["outfits"].toArray().size(), 1);
        // Nothing but the file itself is left beside it
        QCOMPARE(QDir(QFileInfo(path).absolutePath()).entryList(QDir::Files).size(), 1);
    }

    // ---- names

    void nameProblems_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("fine");
        QTest::newRow("plain") << "Fox onesie" << true;
        QTest::newRow("digits and dots inside") << "v1.2 final" << true;
        QTest::newRow("accents") << QString::fromUtf8("Caf\xc3\xa9 skin") << true;
        QTest::newRow("empty") << "" << false;
        QTest::newRow("only spaces") << "    " << false;
        QTest::newRow("slash") << "a/b" << false;
        QTest::newRow("backslash") << "a\\b" << false;
        QTest::newRow("colon") << "a:b" << false;
        QTest::newRow("star") << "a*" << false;
        QTest::newRow("question") << "why?" << false;
        QTest::newRow("quote") << "say \"hi\"" << false;
        QTest::newRow("angle") << "<tag>" << false;
        QTest::newRow("pipe") << "a|b" << false;
        QTest::newRow("trailing dot") << "name." << false;
        QTest::newRow("device name") << "CON" << false;
        QTest::newRow("device name lower") << "aux" << false;
        QTest::newRow("device name with number") << "COM3" << false;
        QTest::newRow("device name with extension") << "nul.txt" << false;
        QTest::newRow("looks like a device but is not") << "CONSOLE" << true;
        QTest::newRow("too long") << QString(80, QLatin1Char('a')) << false;
        QTest::newRow("longest") << QString(64, QLatin1Char('a')) << true;
    }

    void nameProblems()
    {
        QFETCH(QString, name);
        QFETCH(bool, fine);
        const QString problem = Wardrobe::nameProblem(name);
        QCOMPARE(problem.isEmpty(), fine);
        // A refusal always says why, in a sentence
        if (!fine)
            QVERIFY(problem.endsWith('.') || problem.endsWith('|'));
    }

    void uniqueNames()
    {
        QSet<QString> have{ "fox", "fox 2", "fox 3", "Owl" };
        const auto taken = [&have](const QString& name) {
            for (const QString& other : have) {
                if (other.compare(name, Qt::CaseInsensitive) == 0)
                    return true;
            }
            return false;
        };
        QCOMPARE(Wardrobe::uniqueName("Moss", taken), QString("Moss"));
        QCOMPARE(Wardrobe::uniqueName("Fox", taken), QString("Fox 4"));
        QCOMPARE(Wardrobe::uniqueName("owl", taken), QString("owl 2"));
        // Never loops for ever
        const auto everything = [](const QString&) { return true; };
        QVERIFY(Wardrobe::uniqueName("x", everything).startsWith("x "));
    }

    void prettyNames_data()
    {
        QTest::addColumn<QString>("base");
        QTest::addColumn<QString>("shown");
        QTest::newRow("dashes") << "copper-diver" << "Copper diver";
        QTest::newRow("underscores") << "night_baker" << "Night baker";
        QTest::newRow("mixed runs") << "old--timer__skin" << "Old timer skin";
        QTest::newRow("extension") << "pixel-fox.png" << "Pixel fox";
        QTest::newRow("capital kept") << "ZambieD" << "ZambieD";
        QTest::newRow("spaces tidied") << "  moss   ranger " << "Moss ranger";
        QTest::newRow("forbidden removed") << "what?" << "What";
        QTest::newRow("only forbidden") << "***" << "Skin";
        QTest::newRow("empty") << "" << "Skin";
        QTest::newRow("device name") << "nul" << "Skin";
        QTest::newRow("trailing dot") << "name..." << "Name";
    }

    void prettyNames()
    {
        QFETCH(QString, base);
        QFETCH(QString, shown);
        const QString name = Wardrobe::prettyName(base);
        QCOMPARE(name, shown);
        // Whatever comes out can always be a skin name
        QVERIFY(Wardrobe::nameProblem(name).isEmpty());
    }

    void longNamesAreCut()
    {
        const QString name = Wardrobe::prettyName(QString(300, QLatin1Char('q')));
        QCOMPARE(name.size(), 64);
        QVERIFY(Wardrobe::nameProblem(name).isEmpty());
    }

    void namesFromLinks()
    {
        const QString fallback = "Skin from link";
        QCOMPARE(Wardrobe::nameFromUrl(QUrl("https://example.com/skins/copper-diver.png"), fallback), QString("Copper diver"));
        QCOMPARE(Wardrobe::nameFromUrl(QUrl("https://example.com/a/My%20Skin.png?size=64"), fallback), QString("My Skin"));
        // A texture address ends in a hash, which says nothing
        QCOMPARE(Wardrobe::nameFromUrl(QUrl("https://textures.minecraft.net/texture/a5c3f2e1b4d6a7981c0e2f3a4b5c6d7e8f9a0b1c2d3e4f5a6b7c8d9e0f1a2b3c"), fallback),
                 fallback);
        QCOMPARE(Wardrobe::nameFromUrl(QUrl("https://example.com/"), fallback), fallback);
        QCOMPARE(Wardrobe::nameFromUrl(QUrl("https://example.com/skin.png"), fallback), fallback);
    }

    void playerNames()
    {
        QVERIFY(Wardrobe::isPlayerName("ZambieD"));
        QVERIFY(Wardrobe::isPlayerName("a_b"));
        QVERIFY(Wardrobe::isPlayerName("Sixteen_chars_ok"));
        QVERIFY(!Wardrobe::isPlayerName("Seventeen_chars_ok"));
        QVERIFY(!Wardrobe::isPlayerName("ab"));
        QVERIFY(!Wardrobe::isPlayerName("two words"));
        QVERIFY(!Wardrobe::isPlayerName("../etc"));
        QVERIFY(!Wardrobe::isPlayerName(""));
    }

    // ---- what counts as a skin

    void skinFilesAreChecked()
    {
        QTemporaryDir dir;
        const auto save = [&dir](const QString& name, const QImage& image) {
            const QString path = dir.filePath(name);
            image.save(path, "PNG");
            return path;
        };

        const QString modern = save("modern.png", skinPicture(64, 64, qRgba(10, 20, 30, 255)));
        Wardrobe::Check check = Wardrobe::checkFile(modern);
        QVERIFY2(check.ok, qPrintable(check.message));
        QVERIFY(!check.legacy);

        check = Wardrobe::checkFile(save("legacy.png", skinPicture(64, 32, qRgba(10, 20, 30, 255))));
        QVERIFY(check.ok);
        QVERIFY(check.legacy);

        check = Wardrobe::checkFile(save("square.png", skinPicture(32, 32, qRgba(1, 2, 3, 255))));
        QVERIFY(!check.ok);
        QVERIFY2(check.message.contains("64 by 64") && check.message.contains("32 by 32"), qPrintable(check.message));

        check = Wardrobe::checkFile(save("huge.png", skinPicture(512, 512, qRgba(1, 2, 3, 255))));
        QVERIFY(!check.ok);
        QVERIFY(check.message.contains("512 by 512"));

        // A name that says png does not make it one
        const QString liar = dir.filePath("liar.png");
        write(liar, "GIF89a not really");
        check = Wardrobe::checkFile(liar);
        QVERIFY(!check.ok);
        QVERIFY2(check.message.contains("PNG"), qPrintable(check.message));

        check = Wardrobe::checkFile(dir.filePath("missing.png"));
        QVERIFY(!check.ok);
        QVERIFY(check.message.contains("could not be opened"));

        // A folder is not a file
        check = Wardrobe::checkFile(dir.path());
        QVERIFY(!check.ok);

        // Bigger than any skin ever is
        const QString big = dir.filePath("big.png");
        {
            QFile file(big);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QByteArray(Wardrobe::MaxSkinBytes + 1, 'x'));
        }
        check = Wardrobe::checkFile(big);
        QVERIFY(!check.ok);
        QVERIFY(check.message.contains("1 MB"));
    }

    void downloadedSkinsAreChecked()
    {
        QByteArray png;
        {
            QBuffer buffer(&png);
            buffer.open(QIODevice::WriteOnly);
            QVERIFY(skinPicture(64, 64, qRgba(9, 9, 9, 255)).save(&buffer, "PNG"));
        }
        QVERIFY(Wardrobe::checkData(png, "link").ok);

        const Wardrobe::Check html = Wardrobe::checkData("<html><body>Not found</body></html>", "link");
        QVERIFY(!html.ok);
        QVERIFY2(html.message.contains("That link does not lead to a PNG image"), qPrintable(html.message));

        QVERIFY(!Wardrobe::checkData(QByteArray(), "link").ok);
        QVERIFY(!Wardrobe::checkData(QByteArray(Wardrobe::MaxSkinBytes + 1, 'x'), "link").ok);
    }

    // ---- wearing

    void nothingChangesNothingIsSent()
    {
        const QImage skin = skinPicture(64, 64, qRgba(5, 6, 7, 255));
        Wardrobe::OnAccount now{ skin, false, "vortex" };
        const Wardrobe::WearPlan plan = Wardrobe::planWear(now, { skin, false, "vortex" });
        QVERIFY(plan.isEmpty());
        QCOMPARE(plan.variant, QString("CLASSIC"));
    }

    void onlyTheCapeChanges()
    {
        const QImage skin = skinPicture(64, 64, qRgba(5, 6, 7, 255));
        Wardrobe::OnAccount now{ skin, false, "vortex" };
        Wardrobe::WearPlan plan = Wardrobe::planWear(now, { skin, false, "ember" });
        QVERIFY(!plan.uploadSkin);
        QVERIFY(plan.changeCape);
        QCOMPARE(plan.capeId, QString("ember"));
        // Taking the cape off is a change too, and an empty id says so
        plan = Wardrobe::planWear(now, { skin, false, QString() });
        QVERIFY(plan.changeCape);
        QVERIFY(plan.capeId.isEmpty());
        // And putting one on when there was none
        plan = Wardrobe::planWear({ skin, false, QString() }, { skin, false, "tide" });
        QVERIFY(plan.changeCape);
    }

    void aCapeTheAccountDoesNotHaveLeavesTheOneThatIsOn()
    {
        const QImage skin = skinPicture(64, 64, qRgba(5, 6, 7, 255));
        const QImage other = skinPicture(64, 64, qRgba(200, 6, 7, 255));
        const Wardrobe::OnAccount now{ skin, false, "vortex" };
        Wardrobe::Wanted wanted{ other, false, "ember" };
        wanted.capeOwned = false;
        const Wardrobe::WearPlan plan = Wardrobe::planWear(now, wanted);
        QVERIFY(plan.uploadSkin);
        QVERIFY(!plan.changeCape);
        QCOMPARE(plan.capeId, QString("vortex"));
        // And with nothing else to change, nothing is sent.
        wanted.skin = skin;
        QVERIFY(Wardrobe::planWear(now, wanted).isEmpty());
    }

    void aNewPictureOrArmStyleIsUploaded()
    {
        const QImage skin = skinPicture(64, 64, qRgba(5, 6, 7, 255));
        const QImage other = skinPicture(64, 64, qRgba(200, 6, 7, 255));
        Wardrobe::OnAccount now{ skin, false, QString() };

        Wardrobe::WearPlan plan = Wardrobe::planWear(now, { other, false, QString() });
        QVERIFY(plan.uploadSkin);
        QVERIFY(!plan.changeCape);

        // The same picture with the other arms is still a new request: the arm style rides with the picture
        plan = Wardrobe::planWear(now, { skin, true, QString() });
        QVERIFY(plan.uploadSkin);
        QCOMPARE(plan.variant, QString("SLIM"));

        // Without the account's picture there is nothing to compare, so it is sent
        plan = Wardrobe::planWear({ QImage(), false, QString() }, { skin, false, QString() });
        QVERIFY(plan.uploadSkin);
    }

    void invisiblePixelsDoNotCountAsADifference()
    {
        QImage a = skinPicture(64, 64, qRgba(5, 6, 7, 255));
        QImage b = a;
        // A pixel that cannot be seen may come back from a save with other colours in it
        a.setPixel(63, 63, qRgba(255, 0, 0, 0));
        b.setPixel(63, 63, qRgba(0, 0, 255, 0));
        QVERIFY(Wardrobe::sameLook(a, b));
        // A visible one does count
        b.setPixel(1, 1, qRgba(5, 6, 8, 255));
        QVERIFY(!Wardrobe::sameLook(a, b));
        // And sizes, and nothing at all
        QVERIFY(!Wardrobe::sameLook(a, skinPicture(64, 32, qRgba(5, 6, 7, 255))));
        QVERIFY(!Wardrobe::sameLook(QImage(), QImage()));
    }

    // The recording transport stands in for Minecraft whenever a run must not change an account.
    void theRecordingTransportWritesTheRequestDown()
    {
        Wardrobe::RecordingWear transport;
        transport.setStepInterval(1);
        QSignalSpy stages(&transport, &Wardrobe::WearTransport::stage);
        QSignalSpy finished(&transport, &Wardrobe::WearTransport::finished);

        Wardrobe::WearRequest request;
        request.skinPath = "C:/skins/Fox.png";
        request.plan.uploadSkin = true;
        request.plan.changeCape = true;
        request.plan.variant = "SLIM";
        request.plan.capeId = "vortex";
        transport.start(request);
        QVERIFY(finished.wait(3000));

        QCOMPARE(transport.sent().size(), 1);
        QCOMPARE(transport.sent().first().skinPath, request.skinPath);
        QCOMPARE(transport.sent().first().plan.variant, QString("SLIM"));
        QCOMPARE(finished.size(), 1);
        QVERIFY(finished.first().at(0).toBool());
        // Skin first, then the cape, and the bar only ever moves forward
        QStringList texts;
        double last = -1;
        for (const QList<QVariant>& call : stages) {
            if (texts.isEmpty() || texts.last() != call.at(0).toString())
                texts << call.at(0).toString();
            QVERIFY(call.at(1).toDouble() >= last);
            last = call.at(1).toDouble();
        }
        QCOMPARE(texts, QStringList({ "Uploading skin", "Setting cape" }));
        QCOMPARE(last, 1.0);
        QVERIFY(transport.outcome().skinOn);
        QVERIFY(transport.outcome().capeOn);
    }

    void aCapeOnlyRequestSaysSo()
    {
        Wardrobe::RecordingWear transport;
        transport.setStepInterval(1);
        QSignalSpy stages(&transport, &Wardrobe::WearTransport::stage);
        QSignalSpy finished(&transport, &Wardrobe::WearTransport::finished);
        Wardrobe::WearRequest request;
        request.plan.changeCape = true;
        transport.start(request);
        QVERIFY(finished.wait(3000));
        QCOMPARE(stages.first().at(0).toString(), QString("Removing cape"));
    }

    void aFailureIsReportedOnceAndOnlyOnce()
    {
        Wardrobe::RecordingWear transport;
        transport.setStepInterval(1);
        QSignalSpy finished(&transport, &Wardrobe::WearTransport::finished);
        Wardrobe::WearRequest request;
        request.plan.uploadSkin = true;

        transport.failNext("The service is down.");
        transport.start(request);
        QVERIFY(finished.wait(3000));
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(0).toBool());
        QCOMPARE(finished.first().at(1).toString(), QString("The service is down."));

        // The failure was for one request; the next goes through
        transport.start(request);
        QVERIFY(finished.wait(3000));
        QCOMPARE(finished.size(), 2);
        QVERIFY(finished.last().at(0).toBool());
        QCOMPARE(transport.sent().size(), 2);
    }

    void whatWentOnIsKnownEvenWhenTheAccountDoesNotAnswer()
    {
        const QByteArray red = pngOf(skinPicture(64, 64, qRgb(200, 0, 0)));
        const QByteArray blue = pngOf(skinPicture(64, 64, qRgb(0, 0, 200)));
        MinecraftProfile before;
        before.skin.url = "old";
        before.skin.data = red;
        before.skin.variant = "CLASSIC";
        before.currentCape = "vortex";
        Wardrobe::WearRequest request;
        request.picture = blue;
        request.plan.uploadSkin = true;
        request.plan.changeCape = true;
        request.plan.variant = "SLIM";

        // The skin went on and the cape did not; nobody could say where the skin is now. The old address is not it.
        MinecraftProfile profile = before;
        Wardrobe::WearOutcome outcome;
        outcome.skinOn = true;
        QCOMPARE(Wardrobe::settle(profile, request, outcome, "old"), QString());
        QCOMPARE(profile.skin.url, QString());
        QCOMPARE(profile.skin.data, blue);
        QCOMPARE(profile.skin.variant, QString("SLIM"));
        QCOMPARE(profile.currentCape, QString("vortex"));

        // The account was asked and still said what it wore before.
        profile = before;
        outcome.confirmed = true;
        outcome.capeOn = true;
        QCOMPARE(Wardrobe::settle(profile, request, outcome, "old"), QString());
        QCOMPARE(profile.skin.url, QString());
        QCOMPARE(profile.skin.data, blue);
        QCOMPARE(profile.currentCape, QString());

        // It named the new address, but the picture there could not be fetched.
        profile = before;
        profile.skin.url = "new";
        profile.skin.data.clear();
        QCOMPARE(Wardrobe::settle(profile, request, outcome, "old"), QString("new"));
        QCOMPARE(profile.skin.url, QString("new"));
        QCOMPARE(profile.skin.data, blue);

        // The same picture with other arms stays where it was.
        profile = before;
        request.picture = red;
        QCOMPARE(Wardrobe::settle(profile, request, outcome, "old"), QString("old"));

        // Nothing went on, so nothing is different.
        profile = before;
        QCOMPARE(Wardrobe::settle(profile, request, {}, "old"), QString());
        QCOMPARE(profile.skin.url, QString("old"));
        QCOMPARE(profile.currentCape, QString("vortex"));
    }

    // ---- the skins folder

    void aWornSkinThatWasPaintedOnIsLeftAlone()
    {
        QTemporaryDir dir;
        write(dir.filePath("Fox.png"), pngOf(skinPicture(64, 64, qRgb(0, 0, 200))));
        write(dir.filePath("index.json"), indexOf({ indexEntry("Fox", "SLIM", "vortex", redAddress) }));
        const SkinList::Listing listing = SkinList::readFolder(dir.path(), wearsRed());
        QCOMPARE(listing.skins.size(), 1);
        QVERIFY(!listing.needsSave);
        const SkinModel& fox = listing.skins.first();
        QCOMPARE(fox.getModel(), SkinModel::SLIM);
        QCOMPARE(fox.getCapeId(), QString("vortex"));
        // The page asks this before it says that a skin is the one being worn.
        QVERIFY(!fox.looksLike(skinPicture(64, 64, qRgb(200, 0, 0))));
        QVERIFY(fox.looksLike(skinPicture(64, 64, qRgb(0, 0, 200))));
    }

    void theSkinTheAccountWearsIsKnownByItsPicture()
    {
        QTemporaryDir dir;
        write(dir.filePath("Fox.png"), wearsRed().data);
        write(dir.filePath("index.json"), indexOf({ indexEntry("Fox", "CLASSIC", QString(), QString()) }));
        const SkinList::Listing listing = SkinList::readFolder(dir.path(), wearsRed());
        QCOMPARE(listing.skins.size(), 1);
        QCOMPARE(listing.skins.first().getURL(), redAddress);
        QVERIFY(listing.needsSave);
    }

    void aDamagedIndexIsSetAside()
    {
        QTemporaryDir dir;
        write(dir.filePath("Fox.png"), pngOf(skinPicture(64, 64, qRgb(0, 0, 200))));
        const QByteArray damaged = "{\"skins\":[{\"name\":\"Fox\",\"mod";
        write(dir.filePath("index.json"), damaged);
        const SkinList::Listing listing = SkinList::readFolder(dir.path(), {});
        QVERIFY(listing.damaged);
        QCOMPARE(listing.skins.size(), 1);
        {
            SkinList list(nullptr, MinecraftAccount::createBlankMSA(), SkinList::Deferred{});
            list.adopt(dir.path(), listing);
        }
        QCOMPARE(readAll(dir.filePath("index.json.bad")), damaged);
        QVERIFY(readAll(dir.filePath("index.json")).contains("Fox"));
    }

    void aPictureThatWillNotOpenKeepsItsEntry()
    {
        QTemporaryDir dir;
        write(dir.filePath("Fox.png"), pngOf(skinPicture(64, 64, qRgb(0, 0, 200))));
        write(dir.filePath("Busy.png"), "not to be read just now");
        write(dir.filePath("index.json"), indexOf({ indexEntry("Busy", "SLIM", "vortex", QString()), indexEntry("Gone", "SLIM", QString(), QString()) }));
        {
            SkinList list(nullptr, MinecraftAccount::createBlankMSA(), SkinList::Deferred{});
            list.adopt(dir.path(), SkinList::readFolder(dir.path(), {}));
            QCOMPARE(list.rowCount(), 1);
        }
        write(dir.filePath("Busy.png"), pngOf(skinPicture(64, 64, qRgb(0, 200, 0))));
        const SkinList::Listing again = SkinList::readFolder(dir.path(), {});
        QCOMPARE(again.skins.size(), 2);
        const SkinModel* busy = named(again, "Busy");
        QVERIFY(busy);
        QCOMPARE(busy->getModel(), SkinModel::SLIM);
        QCOMPARE(busy->getCapeId(), QString("vortex"));
        QVERIFY(!readAll(dir.filePath("index.json")).contains("Gone"));
    }

    void manySkinsAtOnceWriteTheIndexOnce()
    {
        QTemporaryDir dir;
        SkinList list(nullptr, MinecraftAccount::createBlankMSA(), SkinList::Deferred{});
        list.adopt(dir.path(), SkinList::readFolder(dir.path(), {}));
        list.holdIndex(true);
        for (const char* name : { "Fox", "Owl" }) {
            const QString path = dir.filePath(QString::fromLatin1(name) + ".png");
            write(path, pngOf(skinPicture(64, 64, qRgb(0, 0, 200))));
            SkinModel model(path);
            model.setModel(SkinModel::SLIM);
            list.updateSkin(&model);
        }
        QCOMPARE(list.rowCount(), 2);
        QVERIFY(!readAll(dir.filePath("index.json")).contains("Fox"));
        list.holdIndex(false);
        const QByteArray index = readAll(dir.filePath("index.json"));
        QVERIFY(index.contains("Fox"));
        QVERIFY(index.contains("Owl"));
        QVERIFY(index.contains("SLIM"));
    }

    void whatChangedInTheFolderIsSeenWithTheListFromBefore()
    {
        QTemporaryDir dir;
        write(dir.filePath("Fox.png"), pngOf(skinPicture(64, 64, qRgb(0, 0, 200))));
        write(dir.filePath("Owl.png"), pngOf(skinPicture(64, 64, qRgb(0, 200, 0))));
        write(dir.filePath("Cat.png"), pngOf(skinPicture(64, 64, qRgb(9, 9, 9))));
        const QList<SkinModel> before = SkinList::readFolder(dir.path(), {}).skins;
        QCOMPARE(before.size(), 3);

        // Another picture, other arms, and one that is gone.
        QImage painted = skinPicture(64, 64, qRgb(0, 200, 0));
        for (int x = 8; x < 16; x++)
            painted.setPixel(x, 8, qRgb(x * 7, 1, 2));
        write(dir.filePath("Owl.png"), pngOf(painted));
        QVERIFY(QFile::remove(dir.filePath("Cat.png")));
        write(dir.filePath("index.json"), indexOf({ indexEntry("Fox", "SLIM", "vortex", QString()), indexEntry("Owl", "CLASSIC", QString(), QString()) }));

        const SkinList::Listing after = SkinList::readFolder(dir.path(), {}, before);
        QCOMPARE(after.skins.size(), 2);
        const SkinModel* fox = named(after, "Fox");
        const SkinModel* owl = named(after, "Owl");
        QVERIFY(fox && owl);
        QCOMPARE(fox->getModel(), SkinModel::SLIM);
        QCOMPARE(fox->getCapeId(), QString("vortex"));
        QCOMPARE(fox->getTexture().pixel(8, 8), qRgb(0, 0, 200));
        QCOMPARE(owl->getTexture().pixel(9, 8), qRgb(63, 1, 2));
    }

    void aRenameThatFailsKeepsTheOldName()
    {
        QTemporaryDir dir;
        write(dir.filePath("Fox.png"), pngOf(skinPicture(64, 64, qRgb(0, 0, 200))));
        // A file where the new name needs a folder.
        write(dir.filePath("Taken"), "x");
        SkinModel fox(dir.filePath("Fox.png"));
        QVERIFY(!fox.rename("Taken/Fox"));
        QCOMPARE(fox.getPath(), dir.filePath("Fox.png"));
        QVERIFY(QFile::exists(fox.getPath()));
        QVERIFY(fox.rename("Red fox"));
        QCOMPARE(fox.name(), QString("Red fox"));
        QVERIFY(QFile::exists(dir.filePath("Red fox.png")));
    }

    void failuresAreExplainedInPlainWords()
    {
        const QString fallback = "fallback";
        QVERIFY(Wardrobe::LiveWear::explain(401, fallback).contains("sign"));
        QVERIFY(Wardrobe::LiveWear::explain(400, fallback).contains("skin file"));
        QVERIFY(Wardrobe::LiveWear::explain(429, fallback).contains("pause"));
        QVERIFY(Wardrobe::LiveWear::explain(503, fallback).contains("not working"));
        QCOMPARE(Wardrobe::LiveWear::explain(0, fallback), fallback);
        QCOMPARE(Wardrobe::LiveWear::explain(418, fallback), fallback);
        // When only the cape was sent, nothing is said about the skin.
        for (const int status : { 400, 500, 503 }) {
            QVERIFY(Wardrobe::LiveWear::explain(status, fallback, true).contains("Your cape was not changed"));
            QVERIFY(Wardrobe::LiveWear::explain(status, fallback).contains("Your skin was not changed"));
        }
    }

    // A cape file is the size of an old skin, so the size alone let one in as a floating hood.
    void aCapeIsNotTakenForASkin()
    {
        QTemporaryDir dir;
        QImage cape(64, 32, QImage::Format_ARGB32);
        cape.fill(Qt::transparent);
        for (int y = 0; y < 17; y++)
            for (int x = 0; x < 22; x++)
                cape.setPixel(x, y, qRgb(140, 30, 30));
        // Its wings reach a little lower than the cape.
        for (int y = 0; y < 22; y++)
            for (int x = 22; x < 46; x++)
                cape.setPixel(x, y, qRgb(90, 90, 90));
        QVERIFY(!Wardrobe::hasBody(cape));
        QVERIFY(Wardrobe::bodyProblem(cape).contains("cape"));
        const QString capePath = dir.filePath("ember.png");
        QVERIFY(cape.save(capePath, "PNG"));
        const Wardrobe::Check fromFile = Wardrobe::checkFile(capePath);
        QVERIFY(!fromFile.ok);
        QVERIFY(fromFile.message.contains("cape"));
        QVERIFY(!Wardrobe::checkData(readAll(capePath)).ok);

        // One pixel of leg is enough to be a skin, in either layout.
        QImage legacy = cape.copy();
        legacy.setPixel(5, 28, qRgb(20, 20, 120));
        QVERIFY(Wardrobe::hasBody(legacy));
        QVERIFY(Wardrobe::bodyProblem(legacy).isEmpty());
        QVERIFY(Wardrobe::hasBody(skinPicture(64, 64, qRgb(10, 120, 40))));
        const QString skinPath = dir.filePath("skin.png");
        QVERIFY(skinPicture(64, 64, qRgb(10, 120, 40)).save(skinPath, "PNG"));
        QVERIFY(Wardrobe::checkFile(skinPath).ok);

        // A see-through sheet is no skin either, and is not called a cape.
        QImage empty(64, 64, QImage::Format_ARGB32);
        empty.fill(Qt::transparent);
        QVERIFY(!Wardrobe::hasBody(empty));
        QVERIFY(!Wardrobe::bodyProblem(empty).contains("cape"));
    }

    void anOutfitGoesOnOnlyForALaunchThatPlaysAsTheDressedAccount()
    {
        using Wardrobe::LaunchWear;
        Wardrobe::LaunchFacts ready;
        ready.hasOutfit = true;
        ready.skinSaved = true;
        ready.signedIn = true;
        ready.launchProfile = "abc";
        ready.wardrobeProfile = "abc";
        QCOMPARE(Wardrobe::decideLaunchWear(ready), LaunchWear::Wear);

        auto with = [&ready](auto change) {
            Wardrobe::LaunchFacts facts = ready;
            change(facts);
            return Wardrobe::decideLaunchWear(facts);
        };
        QCOMPARE(with([](auto& f) { f.hasOutfit = false; }), LaunchWear::NoOutfit);
        QCOMPARE(with([](auto& f) { f.offline = true; }), LaunchWear::Offline);
        QCOMPARE(with([](auto& f) { f.signedIn = false; }), LaunchWear::SignedOut);
        QCOMPARE(with([](auto& f) { f.wardrobeProfile.clear(); }), LaunchWear::SignedOut);
        QCOMPARE(with([](auto& f) { f.launchProfile = "other"; }), LaunchWear::OtherAccount);
        // A launch that will ask which account is not assumed to be this one.
        QCOMPARE(with([](auto& f) { f.launchProfile.clear(); }), LaunchWear::OtherAccount);
        QCOMPARE(with([](auto& f) { f.reading = true; f.skinSaved = false; }), LaunchWear::Wait);
        QCOMPARE(with([](auto& f) { f.skinSaved = false; }), LaunchWear::SkinGone);
        QCOMPARE(with([](auto& f) { f.busy = true; }), LaunchWear::Busy);
        // Offline wins over everything else: nothing is said for a launch whose skin nobody sees.
        QCOMPARE(with([](auto& f) { f.offline = true; f.launchProfile = "other"; f.busy = true; }), LaunchWear::Offline);
    }

    void theWayBackLastsUntilAnotherSkinOfTheirOwn()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("outfits.json");
        {
            OutfitStore store(file);
            store.wore("From Juniper", "own");
            store.wore("From Juniper 2", "own");
            // Another cape on the same skin: nothing came from a profile, and the skin stayed.
            store.wore("From Juniper 2", QString());
            QCOMPARE(store.wayBack().skin, QString("From Juniper 2"));
            QCOMPARE(store.wayBack().before, QString("own"));
            QVERIFY(store.flush());
        }
        {
            OutfitStore store(file);
            QCOMPARE(store.wayBack().before, QString("own"));
            store.wore("Mine", QString());
            QVERIFY(store.wayBack().before.isEmpty());
            QVERIFY(store.flush());
        }
        OutfitStore store(file);
        QVERIFY(store.wayBack().skin.isEmpty());
    }

    void aLaunchPlaysAsTheAccountTheLauncherWouldPick()
    {
        QCOMPARE(Wardrobe::launchProfile("named", "own", true, "default"), QString("named"));
        QCOMPARE(Wardrobe::launchProfile("", "own", true, "default"), QString("own"));
        // The instance's own account was signed out, so the default plays.
        QCOMPARE(Wardrobe::launchProfile("", "own", false, "default"), QString("default"));
        QCOMPARE(Wardrobe::launchProfile("", "", false, "default"), QString("default"));
        QCOMPARE(Wardrobe::launchProfile("", "", false, ""), QString());
    }
};

QTEST_GUILESS_MAIN(WardrobeTest)

#include "Wardrobe_test.moc"
