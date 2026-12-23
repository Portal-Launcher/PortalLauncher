// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal's own small files. A file somebody else has open is not an empty file: nothing is written
 *  over it, what the player changes meanwhile is kept, and both are there in the end.
 */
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
#include <memory>

#include "FileSystem.h"
#include "Json.h"
#include "KeptFile.h"
#include "SealedStore.h"
#include "SetAside.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "minecraft/mod/ModGroups.h"
#include "minecraft/mod/ModLoadouts.h"
#include "minecraft/skins/SkinList.h"
#include "minecraft/sync/SyncStore.h"
#include "portalaccount/AccountStore.h"
#include "settings/INISettingsObject.h"
#include "settings/Setting.h"
#include "ui/shell/InstancePins.h"
#include "ui/shell/ShellStore.h"
#include "wardrobe/OutfitStore.h"
#include "wardrobe/SkinNotes.h"

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace {

void put(const QString& path, const QByteArray& data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(data), data.size());
}

QByteArray bytesOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(not there)");
}

// Another program that has the file and lets nobody else near it.
class Held {
   public:
    explicit Held(const QString& path) : m_path(path)
    {
#ifdef Q_OS_WIN
        m_handle = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
#else
        QFile::setPermissions(path, {});
#endif
    }
    ~Held() { release(); }
    bool works() const
    {
#ifdef Q_OS_WIN
        return m_handle != INVALID_HANDLE_VALUE;
#else
        return geteuid() != 0;
#endif
    }
    void release()
    {
#ifdef Q_OS_WIN
        if (m_handle != INVALID_HANDLE_VALUE)
            CloseHandle(m_handle);
        m_handle = INVALID_HANDLE_VALUE;
#else
        QFile::setPermissions(m_path, QFile::ReadOwner | QFile::WriteOwner);
#endif
    }

   private:
    QString m_path;
#ifdef Q_OS_WIN
    HANDLE m_handle = INVALID_HANDLE_VALUE;
#endif
};

#define HOLD(name, path)  \
    Held name(path);      \
    if (!name.works())    \
    QSKIP("Files cannot be locked here")

int filesNextTo(const QString& path, const QString& pattern)
{
    return QFileInfo(path).dir().entryList({ pattern }, QDir::Files).size();
}

}  // namespace

class KeptFileTest : public QObject {
    Q_OBJECT

   private slots:
    void missingReadAndUnreadableAreThreeThings()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("a.json");
        KeptFile file(path);
        QVERIFY(!file.read());
        QCOMPARE(file.state(), KeptFile::State::Missing);
        QVERIFY(file.write("{}").isEmpty());
        QCOMPARE(file.read().value_or("?"), QByteArray("{}"));
        QCOMPARE(file.state(), KeptFile::State::Read);
        HOLD(held, path);
        QVERIFY(!file.read());
        QCOMPARE(file.state(), KeptFile::State::Unreadable);
    }

    void aStoreThatDidNotReadCannotWriteOrRemove()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("a.json");
        put(path, "precious");
        KeptFile never(path);
        QVERIFY(!never.write("{}").isEmpty());
        QVERIFY(!never.remove().isEmpty());
        QCOMPARE(bytesOf(path), QByteArray("precious"));

        HOLD(held, path);
        KeptFile file(path);
        (void)file.read();
        QByteArray seen;
        const auto merge = [&seen](const QByteArray& data) {
            seen = data;
            return true;
        };
        QVERIFY(!file.ready(merge));
        QVERIFY(!file.write("{}").isEmpty());
        held.release();
        QCOMPARE(bytesOf(path), QByteArray("precious"));
        // Now it can be read, and the store sees it before it writes.
        QVERIFY(file.ready(merge));
        QCOMPARE(seen, QByteArray("precious"));
        QVERIFY(file.write("{}").isEmpty());
        QCOMPARE(bytesOf(path), QByteArray("{}"));
    }

    // A drive that was not plugged in when the store looked.
    void aFileThatTurnsUpLaterIsReadFirst()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("a.json");
        KeptFile file(path);
        (void)file.read();
        put(path, "came later");
        QByteArray seen;
        QVERIFY(file.ready([&seen](const QByteArray& data) {
            seen = data;
            return true;
        }));
        QCOMPARE(seen, QByteArray("came later"));
    }

    void everyDamagedFileKeepsItsOwnCopy()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("a.json");
        for (const char* damage : { "first", "second one", "the third one" }) {
            put(path, damage);
            KeptFile file(path);
            QCOMPARE(file.read().value_or("?"), QByteArray(damage));
            file.damaged();
            QCOMPARE(bytesOf(file.keptAs()), QByteArray(damage));
            QVERIFY(file.write("{}").isEmpty());
        }
        QCOMPARE(filesNextTo(path, "a.json*.bad"), 3);
    }

    // ---- settings

    void settingsThatCannotBeReadAreNotReplacedByWhatIsLeft()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("instance.cfg");
        put(path, "[General]\nConfigVersion=1.3\nname=Skyblock\nuuid=0123\nnotes=mine\ntotalTimePlayed=7200\nsomethingElse=5\n");
        HOLD(held, path);
        INISettingsObject settings(path);
        settings.registerSetting("name", "Unnamed Instance");
        settings.registerSetting("uuid", "");
        settings.registerSetting("notes", "");
        settings.registerSetting("totalTimePlayed", 0);
        QVERIFY(!settings.isRead());
        QCOMPARE(settings.get("name").toString(), QStringLiteral("Unnamed Instance"));

        QSignalSpy changed(&settings, &SettingsObject::SettingChanged);
        QSignalSpy readAgain(&settings, &SettingsObject::readAgain);
        settings.set("notes", "changed while it was locked");
        settings.update("totalTimePlayed", [](const QVariant& was) { return was.toLongLong() + 60; });
        settings.update("totalTimePlayed", [](const QVariant& was) { return was.toLongLong() + 40; });
        held.release();
        QVERIFY(bytesOf(path).contains("name=Skyblock"));
        QVERIFY(bytesOf(path).contains("notes=mine"));

        // By itself, a moment later.
        QTRY_COMPARE_WITH_TIMEOUT(readAgain.size(), 1, 15000);
        QVERIFY(settings.isRead());
        QCOMPARE(settings.get("name").toString(), QStringLiteral("Skyblock"));
        QCOMPARE(settings.get("uuid").toString(), QStringLiteral("0123"));
        QCOMPARE(settings.get("notes").toString(), QStringLiteral("changed while it was locked"));
        QCOMPARE(settings.get("totalTimePlayed").toLongLong(), 7300);
        QVERIFY(changed.size() >= 3);
        QTRY_VERIFY(bytesOf(path).contains("totalTimePlayed=7300"));
        INISettingsObject again(path);
        again.registerSetting("name", "");
        again.registerSetting("somethingElse", 0);
        QCOMPARE(again.get("name").toString(), QStringLiteral("Skyblock"));
        QCOMPARE(again.get("somethingElse").toInt(), 5);
    }

    // Entered while the file could not be read. It is sealed before the first save, and not after it.
    void aPasswordIsNeverInTheFileOnItsWayToBeingSealed()
    {
        for (const bool toTheEnd : { false, true }) {
            QTemporaryDir dir;
            const QString path = dir.filePath("portallauncher.cfg");
            put(path, "[General]\nConfigVersion=1.3\nname=Skyblock\nProxyPass=oldone\n");
            SealedStore store(dir.filePath("sealed.json"), { .seal = [](const QByteArray& plain) { return std::optional(plain.toBase64().toBase64()); },
                                                             .open = [](const QByteArray& sealed) {
                                                                 return std::optional(QByteArray::fromBase64(QByteArray::fromBase64(sealed)));
                                                             } });
            const auto make = [&path, &store] {
                auto settings = std::make_unique<INISettingsObject>(path);
                settings->registerSetting("name", "");
                settings->registerSetting("ProxyPass", "");
                return settings;
            };
            HOLD(held, path);
            auto settings = make();
            QByteArray first;
            // Ahead of the store's own, so it sees the file as the first save left it.
            connect(settings.get(), &SettingsObject::readAgain, this, [&first, &path] { first = bytesOf(path); }, Qt::QueuedConnection);
            settings->setSealed(&store, { "ProxyPass" });
            settings->settleSealed();
            settings->set("ProxyPass", "newsecret");
            settings->set("name", "Other");
            held.release();
            if (toTheEnd) {
                settings.reset();
                first = bytesOf(path);
            } else {
                QTRY_VERIFY_WITH_TIMEOUT(!first.isEmpty(), 15000);
            }
            QVERIFY(first.contains("name=Other"));
            QVERIFY2(!first.contains("ProxyPass"), first.constData());
            settings.reset();
            settings = make();
            settings->setSealed(&store, { "ProxyPass" });
            settings->settleSealed();
            QCOMPARE(settings->get("ProxyPass").toString(), QStringLiteral("newsecret"));
        }
    }

    // An instance that was deleted while something was still at work on it. Saving makes the folder, so it used to come
    // back with nothing in it.
    void whatIsGoneWritesNothing()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("gone/instance.cfg");
        QVERIFY(QDir(dir.path()).mkdir("gone"));
        put(path, "[General]\nConfigVersion=1.3\nname=Skyblock\n");
        INISettingsObject settings(path);
        settings.registerSetting("name", "");
        QVERIFY(QDir(dir.filePath("gone")).removeRecursively());
        settings.stopSaving();
        settings.set("name", "Something else");
        QCOMPARE(settings.get("name").toString(), QStringLiteral("Something else"));
        QVERIFY(!QFileInfo::exists(dir.filePath("gone")));
    }

    void aSaveThatDidNotWorkIsNotForgotten()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("instance.cfg");
        put(path, "[General]\nConfigVersion=1.3\nMaxMemAlloc=2048\n");
        INISettingsObject settings(path);
        settings.registerSetting("MaxMemAlloc", 1024);
        settings.registerSetting("never set", "default");
#ifdef Q_OS_WIN
        // Reading along is enough to keep a save out.
        QFile reader(path);
        QVERIFY(reader.open(QIODevice::ReadOnly));
        settings.set("MaxMemAlloc", 6000);
        QVERIFY(bytesOf(path).contains("2048"));
        // Play reads the file again: that must not bring the old value back.
        QVERIFY(settings.reload());
        QCOMPARE(settings.get("MaxMemAlloc").toInt(), 6000);
        reader.close();
#else
        settings.set("MaxMemAlloc", 6000);
#endif
        QTRY_VERIFY_WITH_TIMEOUT(bytesOf(path).contains("MaxMemAlloc=6000"), 15000);
    }

    // An instance that goes away with a change still to save says nothing to whoever listens: they are half gone.
    void savingAtTheEndIsSilent()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("instance.cfg");
        put(path, "[General]\nConfigVersion=1.3\nname=Before\ntheirs=1\n");
        int told = 0;
        {
            INISettingsObject settings(path);
            settings.registerSetting("name", "");
            {
                const Held held(path);
                if (!held.works())
                    QSKIP("Nothing can be held here.");
                settings.set("name", "After");
            }
            // Meanwhile somebody else wrote a setting of their own.
            put(path, "[General]\nConfigVersion=1.3\nname=Before\ntheirs=2\n");
            connect(&settings, &SettingsObject::SettingChanged, this, [&told] { told++; });
            connect(&settings, &SettingsObject::readAgain, this, [&told] { told++; });
        }
        QCOMPARE(told, 0);
        QVERIFY(bytesOf(path).contains("name=After"));
        QVERIFY(bytesOf(path).contains("theirs=2"));
    }

    // A damaged settings file used to be found, copied and told about again by every start.
    void damageIsToldOnce()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("instance.cfg");
        put(path, QByteArray("[General]\nConfigVersion=1.3\nname=Mine\n") + QByteArray(300, '\0'));
        {
            INISettingsObject settings(path);
            settings.registerSetting("name", "");
            QTRY_VERIFY_WITH_TIMEOUT(!bytesOf(path).contains('\0'), 5000);
        }
        const int copies = static_cast<int>(QDir(dir.path()).entryList(QDir::Files).size());
        INISettingsObject again(path);
        again.registerSetting("name", "");
        QTest::qWait(50);
        QCOMPARE(static_cast<int>(QDir(dir.path()).entryList(QDir::Files).size()), copies);
    }

    // Reading again used to write every default into the file, so a better default never reached anybody.
    void readingAgainSaysWhatChangedAndStoresNothing()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("instance.cfg");
        put(path, "[General]\nConfigVersion=1.3\nname=Before\nnotes=gone soon\n");
        INISettingsObject settings(path);
        settings.registerSetting("name", "");
        settings.registerSetting("notes", "none");
        settings.registerSetting("untouched", 7);
        QSignalSpy changed(&settings, &SettingsObject::SettingChanged);
        put(path, "[General]\nConfigVersion=1.3\nname=\"After, by another program\"\n");
        QVERIFY(settings.reload());
        QCOMPARE(changed.size(), 2);
        QCOMPARE(settings.get("name").toString(), QStringLiteral("After, by another program"));
        QCOMPARE(settings.get("notes").toString(), QStringLiteral("none"));
        settings.set("name", "Mine");
        QVERIFY(!bytesOf(path).contains("untouched"));
        QVERIFY(!bytesOf(path).contains("notes"));
    }

    void aDeletedInstanceDoesNotComeBackAsAFolder()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("inst"));
        const QString path = dir.filePath("inst/instance.cfg");
        put(path, "[General]\nConfigVersion=1.3\nname=A\n");
        {
            HOLD(held, path);
            INISettingsObject settings(path);
            settings.registerSetting("name", "");
            settings.set("name", "B");
            held.release();
            QVERIFY(QDir(dir.filePath("inst")).removeRecursively());
        }
        QVERIFY(!QFileInfo::exists(dir.filePath("inst")));
    }

    void theLastChangeGoesOutWhenItIsClosed()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("a.cfg");
        put(path, "[General]\nConfigVersion=1.3\nname=Old\nkept=1\n");
        {
            HOLD(held, path);
            INISettingsObject settings(path);
            settings.registerSetting("name", "");
            settings.set("name", "New");
            held.release();
        }
        QVERIFY(bytesOf(path).contains("name=New"));
        QVERIFY(bytesOf(path).contains("kept=1"));
    }

    // ---- the stores

    void pinsGroupsAndSetsOfAnInstance()
    {
        QTemporaryDir dir;
        const QString pins = Portal::Pins::fileIn(dir.path());
        const QString groups = ModGroups::filePath(dir.path());
        const QString sets = ModLoadouts::filePath(dir.path());
        put(pins, R"({"formatVersion":1,"pins":{"modrinth:a":"1.0"}})");
        put(groups, R"({"formatVersion":1,"groups":{"Performance":["file:a.jar"]}})");
        put(sets, R"({"format":1,"loadouts":{"Building":{"enabled":["file:a.jar"],"known":["file:a.jar"]}}})");
        HOLD(heldPins, pins);
        HOLD(heldGroups, groups);
        HOLD(heldSets, sets);

        Portal::Pins p(dir.path());
        p.load();
        // Taking away the only one used to delete the file.
        p.unpin("modrinth:b");
        QVERIFY(!p.save());
        ModGroups g(dir.path());
        g.load();
        QVERIFY(!g.save());
        ModLoadouts l;
        l.setInstanceRoot(dir.path());
        l.load();
        l.capture("Playing", { { "file:b.jar" } }, { { "file:b.jar" } });
        QVERIFY(!l.save());

        heldPins.release();
        heldGroups.release();
        heldSets.release();
        p.pin("modrinth:b", "2.0");
        QVERIFY(p.save());
        QCOMPARE(p.keys().size(), 2);
        QVERIFY(g.save());
        QCOMPARE(g.groupNames(), QStringList{ "Performance" });
        QVERIFY(l.save());
        QCOMPARE(l.loadoutNames(), QStringList({ "Building", "Playing" }));
        Portal::Pins again(dir.path());
        again.load();
        QCOMPARE(again.versionOf("modrinth:a"), QStringLiteral("1.0"));
    }

    // One update was skipped, and another is while something else has the file: both are in it in the end.
    void skippedUpdatesOutliveALockedFile()
    {
        QTemporaryDir dir;
        const QString path = Portal::UpdateChoices::fileIn(dir.path());
        put(path, R"({"formatVersion":1,"reasons":{"modrinth:c":{"text":"Crashes","when":5}},"skips":{"modrinth:a":"v1"}})");
        HOLD(held, path);
        Portal::UpdateChoices choices(dir.path());
        choices.load();
        choices.skips.insert("modrinth:b", "v2");
        QVERIFY(!choices.save());
        QVERIFY(choices.unsaved());
        // Looked at again meanwhile, as every look for updates does: the change is not forgotten.
        choices.load();
        QCOMPARE(choices.skips.value("modrinth:b"), QStringLiteral("v2"));
        held.release();
        QVERIFY(choices.save());
        QVERIFY(!choices.unsaved());

        Portal::UpdateChoices again(dir.path());
        again.load();
        QCOMPARE(again.skips.value("modrinth:a"), QStringLiteral("v1"));
        QCOMPARE(again.skips.value("modrinth:b"), QStringLiteral("v2"));
        QCOMPARE(again.reasons.value("modrinth:c").text, QStringLiteral("Crashes"));
        // What is known already stays when the file is held at the moment it is read again.
        HOLD(heldAgain, path);
        again.load();
        QCOMPARE(again.skips.size(), 2);
    }

    void theLibraryStore()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        {
            Portal::Store store(path);
            store.setPinned("one", true);
            store.setCover("one", "covers/one.png");
            store.setValue("groupOrder", QJsonArray{ "A", "B" });
            QVERIFY(store.flush());
        }
        const QByteArray before = bytesOf(path);
        HOLD(held, path);
        Portal::Store store(path);
        QVERIFY(!store.isRead());
        QSignalSpy readAgain(&store, &Portal::Store::readAgain);
        store.setPinned("two", true);
        store.setCover("one", "covers/new.png");
        QVERIFY(!store.flush());
        held.release();
        QCOMPARE(bytesOf(path), before);
        QTRY_COMPARE_WITH_TIMEOUT(readAgain.size(), 1, 15000);
        QVERIFY(store.isPinned("one"));
        QVERIFY(store.isPinned("two"));
        QCOMPARE(store.cover("one"), QStringLiteral("covers/new.png"));
        QCOMPARE(store.value("groupOrder").toArray().size(), 2);
        QVERIFY(store.flush());
        QCOMPARE(filesNextTo(path, "*.bad"), 0);
        Portal::Store again(path);
        QVERIFY(again.isPinned("one") && again.isPinned("two"));
    }

    void theSkinsFolder()
    {
        QTemporaryDir dir;
        QImage picture(64, 64, QImage::Format_ARGB32);
        picture.fill(qRgb(0, 0, 200));
        QVERIFY(picture.save(dir.filePath("Fox.png")));
        QVERIFY(picture.save(dir.filePath("Owl.png")));
        const QString path = dir.filePath("index.json");
        const QByteArray index = R"({"skins":[{"name":"Fox","model":"SLIM","capeId":"vortex","url":""},{"name":"Owl","model":"SLIM","capeId":"","url":""}]})";
        put(path, index);
        {
            HOLD(held, path);
            const SkinList::Listing listing = SkinList::readFolder(dir.path(), {});
            QCOMPARE(listing.index, KeptFile::State::Unreadable);
            QCOMPARE(listing.skins.size(), 2);
            SkinList list(nullptr, MinecraftAccount::createBlankMSA(), SkinList::Deferred{});
            list.adopt(dir.path(), listing);
            SkinModel* owl = list.skin("Owl");
            QVERIFY(owl);
            owl->setCapeId("migrator");
            list.updateSkin(owl);
            held.release();
            QCOMPARE(bytesOf(path), index);
            QTRY_COMPARE_WITH_TIMEOUT(list.skin("Fox")->getModel(), SkinModel::SLIM, 15000);
        }
        // What the player changed is there, and so is the rest.
        const SkinList::Listing again = SkinList::readFolder(dir.path(), {});
        QCOMPARE(again.skins.size(), 2);
        QCOMPARE(again.skins.at(0).getCapeId(), QStringLiteral("vortex"));
        QCOMPARE(again.skins.at(0).getModel(), SkinModel::SLIM);
        QCOMPARE(again.skins.at(1).getCapeId(), QStringLiteral("migrator"));
    }

    void theWardrobe()
    {
        QTemporaryDir dir;
        const QString outfits = dir.filePath("outfits.json");
        const QString notes = dir.filePath("notes.json");
        put(outfits, R"({"version":1,"outfits":[{"id":"outfit-1","name":"Knight","skin":"knight.png"}],"origins":{}})");
        put(notes, R"({"version":1,"skins":{"knight.png":{"favourite":true}}})");
        HOLD(heldOutfits, outfits);
        HOLD(heldNotes, notes);
        Wardrobe::OutfitStore o(outfits);
        Wardrobe::SkinNotes n(notes);
        QSignalSpy outfitsBack(&o, &Wardrobe::OutfitStore::changed);
        n.markWorn("other.png", 5);
        QVERIFY(!n.flush());
        heldOutfits.release();
        heldNotes.release();
        QTRY_VERIFY_WITH_TIMEOUT(o.find("outfit-1") != nullptr, 15000);
        QVERIFY(!outfitsBack.isEmpty());
        QVERIFY(n.flush());
        QVERIFY(bytesOf(notes).contains("favourite"));
        QVERIFY(bytesOf(notes).contains("other.png"));
    }

    void theSharedSettings()
    {
        QTemporaryDir dir;
        Sync::SyncStore store(dir.path());
        Sync::StoredValue value;
        value.value = "0.5";
        value.updatedAt = QDateTime::currentDateTimeUtc();
        store.load();
        store.put("options.txt", "fov", value);
        QVERIFY(store.save());
        const QByteArray before = bytesOf(store.filePath());
        HOLD(held, store.filePath());
        Sync::SyncStore other(dir.path());
        QCOMPARE(other.load(), Sync::SyncStore::LoadState::Unreadable);
        QString error;
        QVERIFY(!other.save(&error));
        QVERIFY(!error.isEmpty());
        held.release();
        QCOMPARE(bytesOf(store.filePath()), before);
        QCOMPARE(other.load(), Sync::SyncStore::LoadState::Loaded);
        QVERIFY(other.save());
    }

    // Signed out by a virus scanner, and with the next sign-in every other account gone for good.
    void theAccounts()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("accounts.json");
        {
            AccountList list;
            list.setListFilePath(path, true);
            QVERIFY(!list.loadList());
            list.addAccount(MinecraftAccount::createOffline("TestOne"));
            list.addAccount(MinecraftAccount::createOffline("TestTwo"));
            list.setDefaultAccount(list.at(1));
        }
        HOLD(held, path);
        AccountList list;
        list.setListFilePath(path, true);
        QVERIFY(!list.loadList());
        QCOMPARE(list.count(), 0);
        list.addAccount(MinecraftAccount::createOffline("TestThree"));
        held.release();
        QTRY_COMPARE_WITH_TIMEOUT(list.count(), 3, 15000);
        QVERIFY(list.getAccountByProfileName("TestOne"));
        AccountList again;
        again.setListFilePath(path, true);
        QTRY_VERIFY(bytesOf(path).contains("TestThree"));
        QVERIFY(again.loadList());
        QCOMPARE(again.count(), 3);
        QCOMPARE(again.defaultAccount()->profileName(), QStringLiteral("TestTwo"));
    }

    // Another program has the file open while Portal starts, and lets go of it later.
    void aBusyPortalSignInIsNotAnEmptyOne()
    {
        const QString alice(32, QLatin1Char('a'));
        const QString bob(32, QLatin1Char('b'));
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-account.json");
        {
            PortalAccount::AccountStore box(path);
            box.setToken(alice, QStringLiteral("alice-token"));
            box.setNote(alice, "known", true);
            box.setNote(alice, "days", 3);
            box.setToken(bob, QStringLiteral("bob-token"));
        }
        const QByteArray before = bytesOf(path);
        {
            Held busy(path);
            if (!busy.works())
                QSKIP("this system lets everybody read everything");
            PortalAccount::AccountStore box(path);
            QVERIFY(box.token(alice).isEmpty());
            box.setNote(alice, "days", 4);
            // Signed out while the file still says otherwise.
            box.setToken(bob, {});
            box.flush();
            busy.release();
            QCOMPARE(bytesOf(path), before);
            QCOMPARE(box.token(alice), QStringLiteral("alice-token"));
            QVERIFY(box.note(alice, "known").toBool());
            QCOMPARE(box.note(alice, "days").toInt(), 4);
            QVERIFY(box.token(bob).isEmpty());
        }
        PortalAccount::AccountStore again(path);
        QCOMPARE(again.token(alice), QStringLiteral("alice-token"));
        QCOMPARE(again.note(alice, "days").toInt(), 4);
        QVERIFY(again.token(bob).isEmpty());
    }
};

QTEST_GUILESS_MAIN(KeptFileTest)

#include "KeptFile_test.moc"
