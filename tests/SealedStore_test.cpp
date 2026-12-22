// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

#include "SealedStore.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "settings/INISettingsObject.h"
#include "settings/Setting.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

using State = SealedStore::State;

namespace {

// Stands in for Windows, so this runs on every system: seals for one user, and refuses when told to.
struct Windows {
    QByteArray user = "steve";
    bool refusesToSeal = false;
    bool sealsBadly = false;
    bool refusesToOpen = false;
    int openCount = 0;
    int sealCount = 0;

    SealedStore::Sealer sealer()
    {
        return { .seal = [this](const QByteArray& plain) -> std::optional<QByteArray> {
                     sealCount++;
                     if (refusesToSeal)
                         return std::nullopt;
                     return sealsBadly ? QByteArray("nothing that opens") : user + '|' + turned(plain);
                 },
                 .open = opener() };
    }
    SealedStore::Sealer portable()
    {
        return { .seal = {}, .open = opener() };
    }

   private:
    static QByteArray turned(QByteArray bytes)
    {
        for (char& one : bytes)
            one = static_cast<char>(one ^ 0x5a);
        return bytes;
    }
    SealedStore::Turn opener()
    {
        return [this](const QByteArray& sealed) -> std::optional<QByteArray> {
            openCount++;
            if (refusesToOpen || !sealed.startsWith(user + '|'))
                return std::nullopt;
            return turned(sealed.mid(user.size() + 1));
        };
    }
};

QByteArray bytesOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void put(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(bytes);
}

QJsonObject token(const QString& text, qint64 issued)
{
    return { { "iat", issued }, { "exp", issued + 3600 }, { "token", text }, { "extra", QJsonObject{ { "uhs", "extra-" + text } } } };
}

// An account as every Portal so far has written it. `sign` names its sign-in, so tests can tell them apart.
QJsonObject account(const QString& id, const QString& name, const QString& sign, qint64 issued = 1000)
{
    QJsonObject msa = token("secret-msa-" + sign, issued);
    msa.insert("refresh_token", "secret-refresh-" + sign);
    QJsonObject out{ { "type", "MSA" },
                     { "msa-client-id", "test" },
                     { "msa", msa },
                     { "utoken", token("secret-user-" + sign, issued) },
                     { "xrp-mc", token("secret-xrp-" + sign, issued) },
                     { "ygg", token("secret-game-" + sign, issued) },
                     { "entitlement", QJsonObject{ { "ownsMinecraft", true }, { "canPlayMinecraft", true } } } };
    if (!id.isEmpty())
        out.insert("profile", QJsonObject{ { "id", id },
                                           { "name", name },
                                           { "skin", QJsonObject{ { "id", "s" }, { "url", "" }, { "variant", "CLASSIC" } } },
                                           { "capes", QJsonArray() } });
    return out;
}

QJsonObject withoutSignIn(QJsonObject one)
{
    for (const char* field : { "msa", "utoken", "xrp-mc", "ygg" })
        one.remove(QLatin1String(field));
    return one;
}

// What Portal 2.2.0 makes of an account: it writes the fields it knows and no others.
QJsonObject throughOldPortal(QJsonObject one)
{
    one.remove("sealed-as");
    return one;
}

// A folder with accounts.json and a sealed file in it, for as many starts of Portal as a test needs.
struct Folder {
    QTemporaryDir dir;
    QString list = dir.filePath("accounts.json");
    QString sealed = dir.filePath("sealed-pc1.json");

    void write(const QJsonArray& accounts) const { put(list, QJsonDocument(QJsonObject{ { "formatVersion", 3 }, { "accounts", accounts } }).toJson()); }
    QJsonArray accounts() const { return QJsonDocument::fromJson(bytesOf(list)).object().value("accounts").toArray(); }
    bool plain() const { return bytesOf(list).contains("secret-"); }
    QByteArray entry(const QString& id, const QString& file = {}) const
    {
        const QByteArray bytes = bytesOf(file.isEmpty() ? sealed : file);
        return QJsonDocument::fromJson(bytes).object().value("entries").toObject().value("account:" + id).toString().toLatin1();
    }
};

// One start of Portal on that folder.
struct Start {
    SealedStore store;
    AccountList list;

    Start(const Folder& folder, const SealedStore::Sealer& sealer, const QString& sealedFile = {})
        : store(sealedFile.isEmpty() ? folder.sealed : sealedFile, sealer)
    {
        list.setListFilePath(folder.list, true);
        list.setSealed(&store);
        list.loadList();
    }
    QString sign(int at) const { return list.at(at)->accountData()->msaToken.refresh_token; }
    AccountState state(int at) const { return list.at(at)->accountState(); }
};

const QString kAlex = QStringLiteral("0000000000000000000000000000000a");
const QString kBea = QStringLiteral("0000000000000000000000000000000b");
const QString kCleo = QStringLiteral("0000000000000000000000000000000c");

}  // namespace

class SealedStoreTest : public QObject {
    Q_OBJECT

    static std::unique_ptr<INISettingsObject> settings(const QString& path, SealedStore* store)
    {
        auto out = std::make_unique<INISettingsObject>(path);
        if (store)
            out->setSealed(store, { "ModrinthToken", "FlameKeyOverride", "ProxyPass" });
        out->registerSetting("ModrinthToken", "");
        out->registerSetting({ "FlameKeyOverride", "CFKeyOverride" }, "");
        out->registerSetting({ "ProxyPass", "ProxyPassword" }, "");
        out->registerSetting("ProxyUser", "");
        return out;
    }

   private slots:

    // ---- the file itself

    void keepsAndOpensOnce()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sealed.json");
        Windows windows;
        {
            SealedStore store(path, windows.sealer());
            QCOMPARE(store.find("a").state, State::None);
            QCOMPARE(store.keep({ { .name = "a", .value = "secret one" }, { .name = "b", .value = "secret two" } }), (QSet<QString>{ "a", "b" }));
        }
        QVERIFY(!bytesOf(path).contains("secret"));
        windows.openCount = 0;
        SealedStore store(path, windows.sealer());
        for (int i = 0; i < 5; i++) {
            QCOMPARE(store.find("a").value, QByteArray("secret one"));
            QCOMPARE(store.find("b").value, QByteArray("secret two"));
        }
        // Keeping what is there already seals and opens nothing.
        const int sealed = windows.sealCount;
        QCOMPARE(store.keep({ { .name = "a", .value = "secret one" } }).size(), 1);
        QCOMPARE(windows.sealCount, sealed);
        QCOMPARE(windows.openCount, 2);
    }

    void saysWhenItCouldNotSeal()
    {
        QTemporaryDir dir;
        Windows windows;
        SealedStore store(dir.filePath("sealed.json"), windows.sealer());
        windows.refusesToSeal = true;
        QVERIFY(store.keep({ { .name = "a", .value = "one" } }).isEmpty());
        windows.refusesToSeal = false;
        windows.sealsBadly = true;
        QVERIFY(store.keep({ { .name = "a", .value = "one" } }).isEmpty());
        QVERIFY(!QFileInfo::exists(dir.filePath("sealed.json")));
    }

    // Like a disk without room: nothing can be written.
    void saysWhenItCouldNotWrite()
    {
        QTemporaryDir dir;
        Windows windows;
        SealedStore store(dir.filePath("no such folder/sealed.json"), windows.sealer());
        QVERIFY(store.keep({ { .name = "a", .value = "one" } }).isEmpty());
    }

    void whatDoesNotOpenStays()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sealed.json");
        Windows windows;
        SealedStore(path, windows.sealer()).keep({ { .name = "a", .value = "one" } });
        windows.user = "alex";
        {
            SealedStore store(path, windows.sealer());
            QCOMPARE(store.find("a").state, State::Closed);
            QCOMPARE(store.keep({ { .name = "b", .value = "two" } }).size(), 1);
        }
        windows.user = "steve";
        SealedStore store(path, windows.sealer());
        QCOMPARE(store.find("a").value, QByteArray("one"));
        QCOMPARE(store.find("b").state, State::Closed);
    }

    void looksOnceMore()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sealed.json");
        Windows windows;
        SealedStore(path, windows.sealer()).keep({ { .name = "a", .value = "one" } });
        windows.refusesToOpen = true;
        SealedStore store(path, windows.sealer());
        QCOMPARE(store.find("a").state, State::Closed);
        windows.refusesToOpen = false;
        QCOMPARE(store.find("a").state, State::Closed);
        store.tryAgain();
        QCOMPARE(store.find("a").value, QByteArray("one"));
    }

    void aDamagedFileIsSetAside()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sealed.json");
        put(path, "{\"formatVersion\":1,\"entries\":{\"a\":\"ab");
        Windows windows;
        {
            SealedStore store(path, windows.sealer());
            QCOMPARE(store.find("a").state, State::None);
            // A sound one takes its place, or every start would tell of the damage again.
            store.tryAgain();
            QVERIFY(QJsonDocument::fromJson(bytesOf(path)).object().value("entries").isObject());
            QCOMPARE(store.keep({ { .name = "b", .value = "two" } }).size(), 1);
        }
        QCOMPARE(bytesOf(path + ".bad"), QByteArray("{\"formatVersion\":1,\"entries\":{\"a\":\"ab"));
        QCOMPARE(SealedStore(path, windows.sealer()).find("b").value, QByteArray("two"));
    }

    void aFileThatWentAwayComesBack()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sealed.json");
        Windows windows;
        SealedStore store(path, windows.sealer());
        store.keep({ { .name = "a", .value = "one" }, { .name = "b", .value = "two" } });
        QVERIFY(QFile::remove(path));
        QCOMPARE(store.keep({ { .name = "a", .value = "one" } }).size(), 1);
        SealedStore again(path, windows.sealer());
        QCOMPARE(again.find("a").value, QByteArray("one"));
        QCOMPARE(again.find("b").value, QByteArray("two"));
    }

    void twoCopiesAtOnce()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sealed.json");
        Windows windows;
        SealedStore first(path, windows.sealer());
        first.keep({ { .name = "a", .value = "old" } });
        SealedStore second(path, windows.sealer());
        QCOMPARE(second.find("a").value, QByteArray("old"));
        second.keep({ { .name = "a", .value = "new" }, { .name = "b", .value = "two" } });
        // The first has nothing new to say about it, and does not put its old one back.
        QCOMPARE(first.keep({ { .name = "a", .value = "old" }, { .name = "c", .value = "three" } }), (QSet<QString>{ "a", "c" }));
        SealedStore after(path, windows.sealer());
        QCOMPARE(after.find("a").value, QByteArray("new"));
        QCOMPARE(after.find("b").value, QByteArray("two"));
        QCOMPARE(after.find("c").value, QByteArray("three"));
    }

    void forgets()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sealed.json");
        Windows windows;
        SealedStore(path, windows.sealer()).keep({ { .name = "a", .value = "one" }, { .name = "b", .value = "two" } });
        // A portable copy seals nothing new, but opens and forgets what is there.
        SealedStore portable(path, windows.portable());
        QCOMPARE(portable.find("a").value, QByteArray("one"));
        QVERIFY(portable.keep({ { .name = "a", .value = "one" } }).isEmpty());
        QVERIFY(portable.forget({ "a" }));
        QCOMPARE(portable.find("a").state, State::None);
        SealedStore after(path, windows.sealer());
        QCOMPARE(after.find("a").state, State::None);
        QCOMPARE(after.find("b").value, QByteArray("two"));
    }

    void aPortableCopyMakesNoFile()
    {
        QTemporaryDir dir;
        Windows windows;
        SealedStore portable(dir.filePath("sealed.json"), windows.portable());
        QVERIFY(portable.keep({ { .name = "a", .value = "one" } }).isEmpty());
        QVERIFY(portable.forget({ "a" }));
        QVERIFY(QDir(dir.path()).isEmpty());
    }

    // The real thing, on Windows. Elsewhere it gives back what it got.
    void theSystemsOwnSealing()
    {
        const auto sealed = Sealing::seal("a sign-in");
        QVERIFY(sealed.has_value());
        QCOMPARE(sealed->contains("a sign-in"), !Sealing::works());
        QCOMPARE(Sealing::open(*sealed).value_or(QByteArray()), QByteArray("a sign-in"));
        QCOMPARE(SealedStore::fileName().isEmpty(), !Sealing::works());
        if (Sealing::works())
            QVERIFY(!Sealing::open("not sealed by anybody").has_value());
    }

    // ---- accounts

    void movesOnceItOpened()
    {
        Folder folder;
        folder.write({ account(kAlex, "Alex", "a"), account(kBea, "Bea", "b") });
        Windows windows;
        QJsonObject before;
        {
            Start portal(folder, windows.sealer());
            before = portal.list.at(0)->saveToJson();
            QCOMPARE(portal.sign(0), QString("secret-refresh-a"));
            // A change before that is saved the way it always was.
            portal.list.setDefaultAccount(portal.list.at(0));
            QVERIFY(folder.plain());
            QVERIFY(!QFileInfo::exists(folder.sealed));
            QVERIFY(!portal.list.signInsSealed());

            portal.list.settleSealed();
            QVERIFY(!folder.plain());
            QVERIFY(portal.list.signInsSealed());
            QCOMPARE(portal.sign(0), QString("secret-refresh-a"));
        }
        QVERIFY(!bytesOf(folder.sealed).contains("secret-"));
        windows.openCount = 0;
        Start portal(folder, windows.sealer());
        QCOMPARE(portal.list.count(), 2);
        QCOMPARE(portal.list.at(0)->saveToJson(), before);
        QCOMPARE(portal.list.defaultAccount(), portal.list.at(0));
        QCOMPARE(portal.state(0), AccountState::Unchecked);
        portal.list.settleSealed();
        portal.list.moveAccount(portal.list.index(0), 1);
        QCOMPARE(windows.openCount, 2);
        QVERIFY(!folder.plain());
    }

    // Portal stopped after the sealed file was written and before the list was.
    void stoppedHalfway()
    {
        Folder folder;
        folder.write({ account(kAlex, "Alex", "a") });
        const QByteArray list = bytesOf(folder.list);
        Windows windows;
        Start(folder, windows.sealer()).list.settleSealed();
        put(folder.list, list);
        Start portal(folder, windows.sealer());
        QCOMPARE(portal.sign(0), QString("secret-refresh-a"));
        portal.list.settleSealed();
        QVERIFY(!folder.plain());
        QCOMPARE(Start(folder, windows.sealer()).sign(0), QString("secret-refresh-a"));
    }

    // The same, with a sign-in that was renewed since the one in the list.
    void theNewerOneCounts()
    {
        Folder folder;
        Windows windows;
        folder.write({ account(kAlex, "Alex", "new", 2000) });
        Start(folder, windows.sealer()).list.settleSealed();
        folder.write({ account(kAlex, "Alex", "old", 1000) });
        QCOMPARE(Start(folder, windows.sealer()).sign(0), QString("secret-refresh-new"));
        folder.write({ account(kAlex, "Alex", "newest", 3000) });
        QCOMPARE(Start(folder, windows.sealer()).sign(0), QString("secret-refresh-newest"));
    }

    void sealingFails()
    {
        Folder folder;
        folder.write({ account(kAlex, "Alex", "a") });
        Windows windows;
        windows.refusesToSeal = true;
        Start portal(folder, windows.sealer());
        portal.list.settleSealed();
        QVERIFY(folder.plain());
        QVERIFY(!portal.list.signInsSealed());
        // It is tried again with the next change.
        windows.refusesToSeal = false;
        QSignalSpy said(&portal.list, &AccountList::signInsSealedChanged);
        portal.list.setDefaultAccount(portal.list.at(0));
        QVERIFY(!folder.plain());
        QCOMPARE(said.count(), 1);
    }

    // A renewed sign-in that cannot be sealed goes in the list, and counts from there.
    void sealingFailsLater()
    {
        Folder folder;
        folder.write({ account(kAlex, "Alex", "a") });
        Windows windows;
        {
            Start portal(folder, windows.sealer());
            portal.list.settleSealed();
            windows.refusesToSeal = true;
            portal.list.addAccount(MinecraftAccount::loadFromJsonV3(account(kAlex, "Alex", "b", 2000)));
            QVERIFY(folder.plain());
        }
        windows.refusesToSeal = false;
        Start portal(folder, windows.sealer());
        QCOMPARE(portal.sign(0), QString("secret-refresh-b"));
        portal.list.settleSealed();
        QVERIFY(!folder.plain());
    }

    void theSealedFileCannotBeWritten()
    {
        Folder folder;
        folder.write({ account(kAlex, "Alex", "a") });
        Windows windows;
        Start portal(folder, windows.sealer(), folder.dir.filePath("no such folder/sealed.json"));
        portal.list.settleSealed();
        QVERIFY(folder.plain());
        QCOMPARE(portal.sign(0), QString("secret-refresh-a"));
    }

    void theSealedFileIsGone()
    {
        Folder folder;
        folder.write({ account(kAlex, "Alex", "a") });
        Windows windows;
        Start(folder, windows.sealer()).list.settleSealed();
        QVERIFY(QFile::remove(folder.sealed));
        Start portal(folder, windows.sealer());
        QCOMPARE(portal.list.count(), 1);
        QCOMPARE(portal.list.at(0)->profileName(), QString("Alex"));
        QCOMPARE(portal.state(0), AccountState::Expired);
        QVERIFY(portal.list.at(0)->ownsMinecraft());
        // It is not asked of Microsoft: there is nothing to ask with.
        QVERIFY(!portal.list.at(0)->shouldRefresh());
    }

    void theSealedFileIsDamaged()
    {
        Folder folder;
        folder.write({ account(kAlex, "Alex", "a") });
        Windows windows;
        Start(folder, windows.sealer()).list.settleSealed();
        const QByteArray whole = bytesOf(folder.sealed);
        put(folder.sealed, whole.left(whole.size() / 2));
        Start portal(folder, windows.sealer());
        QCOMPARE(portal.state(0), AccountState::Expired);
        QCOMPARE(bytesOf(folder.sealed + ".bad"), whole.left(whole.size() / 2));
        portal.list.settleSealed();
        portal.list.addAccount(MinecraftAccount::loadFromJsonV3(account(kAlex, "Alex", "b", 2000)));
        QCOMPARE(portal.list.count(), 1);
        QVERIFY(!folder.plain());
        QCOMPARE(Start(folder, windows.sealer()).sign(0), QString("secret-refresh-b"));
    }

    // Alex cannot be opened while everything else about the list changes.
    void oneThatDoesNotOpen()
    {
        Folder folder;
        Windows windows;
        folder.write({ account(kAlex, "Alex", "a") });
        Start(folder, windows.sealer()).list.settleSealed();
        const QByteArray alex = folder.entry(kAlex);
        QVERIFY(!alex.isEmpty());

        windows.user = "somebody else";
        QJsonArray both = folder.accounts();
        both.append(account(kBea, "Bea", "b"));
        folder.write(both);
        {
            Start portal(folder, windows.sealer());
            portal.list.settleSealed();
            QCOMPARE(portal.state(0), AccountState::Expired);
            QCOMPARE(portal.state(1), AccountState::Unchecked);
            portal.list.addAccount(MinecraftAccount::loadFromJsonV3(account(kCleo, "Cleo", "c")));
            portal.list.moveAccount(portal.list.index(0), 1);
            portal.list.setDefaultAccount(portal.list.at(1));
            portal.list.addAccount(MinecraftAccount::loadFromJsonV3(account(kBea, "Bea", "b2", 2000)));
            portal.list.removeAccount(portal.list.index(2));
            QCOMPARE(folder.entry(kAlex), alex);
            QVERIFY(folder.entry(kCleo).isEmpty());

            // Signed out, and put back with Undo.
            const int at = portal.list.findAccountByProfileId(kAlex);
            const MinecraftAccountPtr kept = portal.list.at(at);
            portal.list.removeAccount(portal.list.index(at));
            QVERIFY(folder.entry(kAlex).isEmpty());
            portal.list.addAccount(kept);
            QCOMPARE(folder.entry(kAlex), alex);
            QVERIFY(!folder.plain());
        }
        // The right user is back, and so is the sign-in.
        windows.user = "steve";
        Start portal(folder, windows.sealer());
        QCOMPARE(portal.sign(portal.list.findAccountByProfileId(kAlex)), QString("secret-refresh-a"));
    }

    void signingInAgainReplacesIt()
    {
        Folder folder;
        Windows windows;
        folder.write({ account(kAlex, "Alex", "a") });
        Start(folder, windows.sealer()).list.settleSealed();
        windows.user = "somebody else";
        {
            Start portal(folder, windows.sealer());
            portal.list.settleSealed();
            portal.list.addAccount(MinecraftAccount::loadFromJsonV3(account(kAlex, "Alex", "b", 2000)));
        }
        QVERIFY(!folder.plain());
        QCOMPARE(Start(folder, windows.sealer()).sign(0), QString("secret-refresh-b"));
    }

    void oneFolderOnTwoPcs()
    {
        Folder folder;
        const QString other = folder.dir.filePath("sealed-pc2.json");
        folder.write({ account(kAlex, "Alex", "a") });
        Windows first, second;
        second.user = "pc2";
        Start(folder, first.sealer()).list.settleSealed();
        {
            Start portal(folder, second.sealer(), other);
            portal.list.settleSealed();
            QCOMPARE(portal.state(0), AccountState::Expired);
            portal.list.addAccount(MinecraftAccount::loadFromJsonV3(account(kAlex, "Alex", "b", 2000)));
        }
        // From here on both open their own, in turn.
        for (int turn = 0; turn < 2; turn++) {
            Start here(folder, first.sealer());
            QCOMPARE(here.sign(0), QString("secret-refresh-a"));
            here.list.settleSealed();
            here.list.saveList();
            Start there(folder, second.sealer(), other);
            QCOMPARE(there.sign(0), QString("secret-refresh-b"));
            there.list.settleSealed();
            there.list.saveList();
        }
    }

    void backToAnOlderPortalAndForward()
    {
        Folder folder;
        Windows windows;
        folder.write({ account(kAlex, "Alex", "a"), account(kBea, "Bea", "b") });
        Start(folder, windows.sealer()).list.settleSealed();
        const QByteArray sealed = bytesOf(folder.sealed);

        // The older one finds none of the fields it knows, and writes the list without what it does not know.
        QJsonArray old;
        for (const QJsonValue& one : folder.accounts()) {
            QCOMPARE(one.toObject(), withoutSignIn(one.toObject()));
            old.append(throughOldPortal(one.toObject()));
        }
        folder.write(old);
        {
            Start portal(folder, windows.sealer());
            QCOMPARE(portal.sign(0), QString("secret-refresh-a"));
            QCOMPARE(portal.sign(1), QString("secret-refresh-b"));
        }
        QCOMPARE(bytesOf(folder.sealed), sealed);

        // Bea signed in again over there.
        old[1] = account(kBea, "Bea", "b2", 2000);
        folder.write(old);
        Start portal(folder, windows.sealer());
        QCOMPARE(portal.sign(0), QString("secret-refresh-a"));
        QCOMPARE(portal.sign(1), QString("secret-refresh-b2"));
        portal.list.settleSealed();
        QVERIFY(!folder.plain());
        QCOMPARE(Start(folder, windows.sealer()).sign(1), QString("secret-refresh-b2"));
    }

    void aPortableCopy()
    {
        Folder folder;
        Windows windows;
        folder.write({ account(kAlex, "Alex", "a"), account(kBea, "Bea", "b") });
        {
            Start portal(folder, windows.portable());
            portal.list.settleSealed();
            portal.list.saveList();
        }
        QVERIFY(folder.plain());
        QVERIFY(!QFileInfo::exists(folder.sealed));

        // One made from an installed Portal's folder takes the sign-ins along in the list.
        Start(folder, windows.sealer()).list.settleSealed();
        QVERIFY(!folder.plain());
        Start portal(folder, windows.portable());
        QCOMPARE(portal.sign(0), QString("secret-refresh-a"));
        portal.list.settleSealed();
        QVERIFY(bytesOf(folder.list).contains("secret-refresh-a"));
        QVERIFY(bytesOf(folder.list).contains("secret-refresh-b"));
        portal.list.removeAccount(portal.list.index(0));
        QVERIFY(folder.entry(kAlex).isEmpty());
    }

    void signingOutForgets()
    {
        Folder folder;
        Windows windows;
        folder.write({ account(kAlex, "Alex", "a"), account(kBea, "Bea", "b") });
        Start portal(folder, windows.sealer());
        portal.list.settleSealed();
        portal.list.removeAccount(portal.list.index(0));
        QVERIFY(folder.entry(kAlex).isEmpty());
        QVERIFY(!folder.entry(kBea).isEmpty());
        QCOMPARE(Start(folder, windows.sealer()).list.count(), 1);
    }

    // An account that has no Minecraft profile yet has no ID to be kept under.
    void withoutAProfile()
    {
        Folder folder;
        Windows windows;
        folder.write({ account({}, {}, "x"), account({}, {}, "y") });
        Start(folder, windows.sealer()).list.settleSealed();
        QVERIFY(!folder.plain());
        {
            Start portal(folder, windows.sealer());
            portal.list.settleSealed();
            QCOMPARE(portal.sign(0), QString("secret-refresh-x"));
            QCOMPARE(portal.sign(1), QString("secret-refresh-y"));
            // It gets one, and is kept under that from then on.
            portal.list.at(0)->accountData()->minecraftProfile.id = kAlex;
            portal.list.at(0)->accountData()->minecraftProfile.name = "Alex";
            portal.list.saveList();
        }
        QVERIFY(!folder.entry(kAlex).isEmpty());
        QCOMPARE(QJsonDocument::fromJson(bytesOf(folder.sealed)).object().value("entries").toObject().size(), 2);
        Start portal(folder, windows.sealer());
        QCOMPARE(portal.sign(0), QString("secret-refresh-x"));
        QCOMPARE(portal.sign(1), QString("secret-refresh-y"));
    }

    void offlineAccountsStayAsTheyAre()
    {
        Folder folder;
        Windows windows;
        folder.write({ MinecraftAccount::createOffline("Steve")->saveToJson() });
        const QJsonValue before = folder.accounts().first().toObject().value("ygg");
        Start portal(folder, windows.sealer());
        portal.list.settleSealed();
        portal.list.saveList();
        QCOMPARE(folder.accounts().first().toObject().value("ygg"), before);
        QVERIFY(!QFileInfo::exists(folder.sealed));
        QVERIFY(portal.state(0) != AccountState::Expired);
    }

    // On systems that do not seal, the list is what it always was.
    void withoutAStore()
    {
        Folder folder;
        folder.write({ account(kAlex, "Alex", "a"), withoutSignIn(account(kBea, "Bea", "b")) });
        AccountList list;
        list.setListFilePath(folder.list, true);
        QVERIFY(list.loadList());
        list.settleSealed();
        list.saveList();
        QVERIFY(folder.plain());
        QCOMPARE(list.at(0)->accountState(), AccountState::Unchecked);
        QCOMPARE(list.at(1)->accountState(), AccountState::Expired);
    }

    // Signed in again to an account the list has, and out of it again, both while the list was out of reach.
    void whoSignedOutDoesNotComeBackWithTheList()
    {
        Folder folder;
        folder.write({ account(kAlex, "Alex", "a"), account(kBea, "Bea", "b") });
#ifdef Q_OS_WIN
        const HANDLE held = CreateFileW(reinterpret_cast<const wchar_t*>(folder.list.utf16()), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(held != INVALID_HANDLE_VALUE);
#else
        const auto rights = QFile::permissions(folder.list);
        QVERIFY(QFile::setPermissions(folder.list, {}));
        if (QFile(folder.list).open(QIODevice::ReadOnly))
            QSKIP("nothing is out of reach for this user");
#endif
        AccountList list;
        QSignalSpy leaving(&list, &AccountList::accountLeaving);
        list.setListFilePath(folder.list, true);
        QVERIFY(!list.loadList());
        QVERIFY(!list.wasRead());
        QJsonObject alex = account(kAlex, "Alex", "new");
        list.addAccount(MinecraftAccount::loadFromJsonV3(alex));
        list.removeAccount(list.index(0));
        QCOMPARE(leaving.size(), 1);
        QCOMPARE(leaving.at(0).at(0).toString(), kAlex);
#ifdef Q_OS_WIN
        CloseHandle(held);
#else
        QVERIFY(QFile::setPermissions(folder.list, rights));
#endif
        QTRY_COMPARE_WITH_TIMEOUT(list.count(), 1, 15000);
        QCOMPARE(list.at(0)->profileId(), kBea);
        QVERIFY(list.wasRead());
        QTRY_VERIFY_WITH_TIMEOUT(!bytesOf(folder.list).contains("Alex"), 15000);
        QVERIFY(bytesOf(folder.list).contains("Bea"));
    }

    // Copies of a damaged list were made with everybody in them. Signing out goes through those too.
    void signingOutCleansTheCopies()
    {
        Folder folder;
        folder.write({ account(kAlex, "Alex", "a"), account(kBea, "Bea", "b") });
        const QString copy = folder.list + ".bad";
        const QString torn = folder.list + ".20260101-120000.bad";
        QVERIFY(QFile::copy(folder.list, copy));
        put(torn, bytesOf(folder.list).chopped(20));
        put(folder.dir.filePath("other.json.bad"), "secret-a");
        AccountList list;
        list.setListFilePath(folder.list, true);
        QVERIFY(list.loadList());
        list.removeAccount(list.index(0));
        QVERIFY(!bytesOf(copy).contains("Alex"));
        QVERIFY(!bytesOf(copy).contains("secret-a"));
        QVERIFY(bytesOf(copy).contains("Bea"));
        QVERIFY(!QFile::exists(torn));
        QCOMPARE(bytesOf(folder.dir.filePath("other.json.bad")), QByteArray("secret-a"));
        list.removeAccount(list.index(0));
        QVERIFY(!QFile::exists(copy));
    }

    // A virus scanner or a backup can have the list open for a moment. What is in it is not gone then.
    void aListThatCannotBeReadIsNotWrittenOver()
    {
        Folder folder;
        folder.write({ account(kAlex, "Alex", "a"), account(kBea, "Bea", "b") });
        const QByteArray before = bytesOf(folder.list);
#ifdef Q_OS_WIN
        const HANDLE held = CreateFileW(reinterpret_cast<const wchar_t*>(folder.list.utf16()), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(held != INVALID_HANDLE_VALUE);
#else
        const auto rights = QFile::permissions(folder.list);
        QVERIFY(QFile::setPermissions(folder.list, {}));
        if (QFile(folder.list).open(QIODevice::ReadOnly))
            QSKIP("nothing is out of reach for this user");
#endif
        AccountList list;
        list.setListFilePath(folder.list, true);
        QVERIFY(!list.loadList());
        // Somebody signs in meanwhile.
        QJsonObject cleo = account(kCleo, "Cleo", "c");
        const MinecraftAccountPtr added = MinecraftAccount::loadFromJsonV3(cleo);
        QVERIFY(added);
        list.addAccount(added);
        list.setDefaultAccount(added);
        QVERIFY(!list.saveList());
#ifdef Q_OS_WIN
        CloseHandle(held);
#else
        QVERIFY(QFile::setPermissions(folder.list, rights));
#endif
        QCOMPARE(bytesOf(folder.list), before);

        // It is read by itself before long, and then everybody is there.
        QTRY_COMPARE_WITH_TIMEOUT(list.count(), 3, 15000);
        QCOMPARE(list.defaultAccount(), added);
        QStringList names;
        for (const QJsonValue& one : folder.accounts())
            names.append(one["profile"]["name"].toString());
        names.sort();
        QCOMPARE(names, QStringList({ "Alex", "Bea", "Cleo" }));
    }

    // ---- settings

    void settingsMoveOnceItOpened()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal.cfg");
        settings(path, nullptr)->set("ModrinthToken", "secret-session");
        settings(path, nullptr)->set("ProxyPass", "secret-word");
        settings(path, nullptr)->set("ProxyUser", "steve");
        Windows windows;
        {
            SealedStore store(dir.filePath("sealed.json"), windows.sealer());
            const auto s = settings(path, &store);
            QCOMPARE(s->get("ModrinthToken").toString(), QString("secret-session"));
            s->set("ProxyPass", "secret-word-2");
            QVERIFY(bytesOf(path).contains("secret-word-2"));
            QVERIFY(!s->allSealed());
            s->settleSealed();
            QVERIFY(s->allSealed());
            QVERIFY(!bytesOf(path).contains("secret-"));
            QVERIFY(bytesOf(path).contains("steve"));
            QCOMPARE(s->get("ProxyPass").toString(), QString("secret-word-2"));
        }
        windows.openCount = 0;
        SealedStore store(dir.filePath("sealed.json"), windows.sealer());
        const auto s = settings(path, &store);
        for (int i = 0; i < 5; i++) {
            QCOMPARE(s->get("ModrinthToken").toString(), QString("secret-session"));
            QCOMPARE(s->get("ProxyPass").toString(), QString("secret-word-2"));
            QCOMPARE(s->get("FlameKeyOverride").toString(), QString());
        }
        QCOMPARE(windows.openCount, 2);
    }

    void aSettingBehavesAsBefore()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal.cfg");
        Windows windows;
        SealedStore store(dir.filePath("sealed.json"), windows.sealer());
        const auto s = settings(path, &store);
        s->settleSealed();
        QSignalSpy said(s.get(), &SettingsObject::SettingChanged);
        s->set("ModrinthToken", "secret-one");
        s->set("ModrinthToken", "secret-one");
        QCOMPARE(said.count(), 1);
        QCOMPARE(s->get("ModrinthToken").toString(), QString("secret-one"));
        QVERIFY(!bytesOf(path).contains("secret-"));
        // Signing out.
        s->set("ModrinthToken", QString());
        QCOMPARE(s->get("ModrinthToken").toString(), QString());
        QCOMPARE(store.find("setting:ModrinthToken").state, State::None);
        s->set("ProxyPass", "secret-two");
        s->reset("ProxyPass");
        QCOMPARE(s->get("ProxyPass").toString(), QString());
    }

    void aSettingThatDoesNotOpen()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal.cfg");
        const QString sealed = dir.filePath("sealed.json");
        Windows windows;
        {
            SealedStore store(sealed, windows.sealer());
            const auto s = settings(path, &store);
            s->settleSealed();
            s->set("FlameKeyOverride", "secret-key");
        }
        windows.user = "somebody else";
        {
            SealedStore store(sealed, windows.sealer());
            const auto s = settings(path, &store);
            s->settleSealed();
            QCOMPARE(s->get("FlameKeyOverride").toString(), QString());
            QVERIFY(s->anyClosed());
            // The classic settings page writes back what it shows.
            s->set("FlameKeyOverride", "");
            QVERIFY(s->anyClosed());
        }
        windows.user = "steve";
        {
            SealedStore store(sealed, windows.sealer());
            QCOMPARE(settings(path, &store)->get("FlameKeyOverride").toString(), QString("secret-key"));
        }
        windows.user = "somebody else";
        SealedStore store(sealed, windows.sealer());
        const auto s = settings(path, &store);
        s->settleSealed();
        s->set("FlameKeyOverride", "secret-new");
        QVERIFY(!s->anyClosed());
        QCOMPARE(s->get("FlameKeyOverride").toString(), QString("secret-new"));
        QVERIFY(!bytesOf(path).contains("secret-"));
    }

    // An older Portal wrote another one in the file since.
    void anOlderPortalsSettingCounts()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal.cfg");
        Windows windows;
        {
            SealedStore store(dir.filePath("sealed.json"), windows.sealer());
            const auto s = settings(path, &store);
            s->settleSealed();
            s->set("ModrinthToken", "secret-one");
        }
        QCOMPARE(settings(path, nullptr)->get("ModrinthToken").toString(), QString());
        settings(path, nullptr)->set("ModrinthToken", "secret-two-from-before");
        SealedStore store(dir.filePath("sealed.json"), windows.sealer());
        const auto s = settings(path, &store);
        QCOMPARE(s->get("ModrinthToken").toString(), QString("secret-two-from-before"));
        s->settleSealed();
        QCOMPARE(s->get("ModrinthToken").toString(), QString("secret-two-from-before"));
        QVERIFY(!bytesOf(path).contains("secret-"));
    }

    // Portal stopped after a new value was sealed and before the old one was out of the file.
    void aSettingStoppedHalfway()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal.cfg");
        Windows windows;
        QByteArray before;
        {
            SealedStore store(dir.filePath("sealed.json"), windows.sealer());
            const auto s = settings(path, &store);
            s->settleSealed();
            windows.refusesToSeal = true;
            s->set("ModrinthToken", "secret-old");
            before = bytesOf(path);
            QVERIFY(before.contains("secret-old"));
            windows.refusesToSeal = false;
            s->set("ModrinthToken", "secret-new");
            QVERIFY(!bytesOf(path).contains("secret-"));
        }
        put(path, before);
        SealedStore store(dir.filePath("sealed.json"), windows.sealer());
        QCOMPARE(settings(path, &store)->get("ModrinthToken").toString(), QString("secret-new"));
    }

    void aPortableCopyTakesSettingsAlong()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal.cfg");
        Windows windows;
        {
            SealedStore store(dir.filePath("sealed.json"), windows.sealer());
            const auto s = settings(path, &store);
            s->settleSealed();
            s->set("ModrinthToken", "secret-one");
        }
        SealedStore store(dir.filePath("sealed.json"), windows.portable());
        const auto s = settings(path, &store);
        QCOMPARE(s->get("ModrinthToken").toString(), QString("secret-one"));
        s->settleSealed();
        QVERIFY(bytesOf(path).contains("secret-one"));
        // Signing out there does not bring the sealed one back.
        s->set("ModrinthToken", QString());
        SealedStore after(dir.filePath("sealed.json"), windows.portable());
        QCOMPARE(settings(path, &after)->get("ModrinthToken").toString(), QString());
    }
};

QTEST_GUILESS_MAIN(SealedStoreTest)

#include "SealedStore_test.moc"
