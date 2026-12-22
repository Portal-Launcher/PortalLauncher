// SPDX-License-Identifier: GPL-3.0-only
// What the player keeps about their friends for themselves.
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "ui/shell/FriendNotes.h"
#include "ui/shell/ShellStore.h"

using Portal::FriendNotes;
using Portal::Store;

class FriendNotesTest : public QObject {
    Q_OBJECT

   private slots:
    void nothingIsNotedAtFirst()
    {
        QTemporaryDir dir;
        Store store(dir.filePath("portal-library.json"));
        FriendNotes* notes = FriendNotes::on(&store);
        QCOMPARE(FriendNotes::on(&store), notes);
        notes->setAccount("me");
        QCOMPARE(notes->of("ann"), (QVariantMap{ { "favorite", false }, { "nick", "" }, { "labels", QStringList() }, { "bell", false } }));
        QCOMPARE(notes->favorites(), 0);
        QVERIFY(notes->labels().isEmpty());
        // Taking off what was never there writes nothing.
        QSignalSpy changed(notes, &FriendNotes::changed);
        notes->setNick("ann", "   ");
        notes->setFavorite("ann", false);
        notes->setLabels("ann", { " " });
        QCOMPARE(changed.size(), 0);
        QVERIFY(store.value("friendNotes").isUndefined());
    }

    void namesAndLabelsFit()
    {
        QTemporaryDir dir;
        Store store(dir.filePath("portal-library.json"));
        FriendNotes* notes = FriendNotes::on(&store);
        notes->setAccount("me");
        notes->setNick("ann", "  My   big\nsister  ");
        QCOMPARE(notes->of("ann").value("nick").toString(), QString("My big sister"));
        notes->setNick("ann", QString(200, QLatin1Char('x')));
        QCOMPARE(notes->of("ann").value("nick").toString().size(), FriendNotes::kNameLength);

        notes->setLabels("ann", { "School", "school", " Family ", "" });
        QCOMPARE(notes->of("ann").value("labels").toStringList(), (QStringList{ "Family", "School" }));
        // The same word typed another way joins the label there is.
        notes->setLabels("bob", { "SCHOOL" });
        QCOMPARE(notes->of("bob").value("labels").toStringList(), QStringList{ "School" });
        QCOMPARE(notes->labels(), (QStringList{ "Family", "School" }));
        QStringList many;
        for (int i = 0; i < 20; i++)
            many.append(QStringLiteral("label %1").arg(i));
        notes->setLabels("cat", many);
        QCOMPARE(notes->of("cat").value("labels").toStringList().size(), FriendNotes::kLabelsEach);
        // One nobody has any more is gone.
        notes->setLabels("cat", {});
        notes->setLabels("ann", { "School" });
        QCOMPARE(notes->labels(), QStringList{ "School" });
    }

    // Two people share this PC, or one has two accounts.
    void eachAccountHasItsOwn()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("portal-library.json");
        {
            Store store(path);
            FriendNotes* notes = FriendNotes::on(&store);
            // With nobody signed in there is nobody to note it for.
            notes->setFavorite("ann", true);
            QVERIFY(store.value("friendNotes").isUndefined());
            notes->setAccount("me");
            notes->setFavorite("ann", true);
            notes->setBell("ann", true);
            notes->notThisPlayer("uuid", true);
            QCOMPARE(notes->favorites(), 1);
            QSignalSpy changed(notes, &FriendNotes::changed);
            notes->setAccount("brother");
            QCOMPARE(changed.size(), 1);
            QCOMPARE(notes->favorites(), 0);
            QVERIFY(!notes->of("ann").value("bell").toBool());
            QVERIFY(!notes->isNotOffered("uuid"));
            notes->setNick("ann", "Boss");
            QVERIFY(store.flush());
        }
        Store store(path);
        FriendNotes* notes = FriendNotes::on(&store);
        notes->setAccount("me");
        QCOMPARE(notes->of("ann"), (QVariantMap{ { "favorite", true }, { "nick", "" }, { "labels", QStringList() }, { "bell", true } }));
        QVERIFY(notes->isNotOffered("uuid"));
        notes->notThisPlayer("uuid", false);
        QVERIFY(!notes->isNotOffered("uuid"));
        notes->setAccount("brother");
        QCOMPARE(notes->of("ann").value("nick").toString(), QString("Boss"));
    }

    // Written by another PC's Portal, or by hand.
    void whatIsKeptWrongDoesNoHarm()
    {
        QTemporaryDir dir;
        Store store(dir.filePath("portal-library.json"));
        store.setValue("friendNotes", QJsonObject{ { "me", QJsonObject{ { "ann", QJsonObject{ { "n", QString(500, QLatin1Char('y')) }, { "l", "School" }, { "f", "yes" } } },
                                                                        { "bob", 7 },
                                                                        { "cat", QJsonObject{ { "l", QJsonArray{ 3, "", "Work" } }, { "f", true } } } } },
                                                   { "you", "nonsense" } });
        FriendNotes* notes = FriendNotes::on(&store);
        notes->setAccount("me");
        QCOMPARE(notes->of("ann").value("nick").toString().size(), FriendNotes::kNameLength);
        QVERIFY(!notes->of("ann").value("favorite").toBool());
        QCOMPARE(notes->labels(), QStringList{ "Work" });
        QCOMPARE(notes->favorites(), 1);
        notes->setFavorite("bob", true);
        QCOMPARE(notes->favorites(), 2);
        notes->setAccount("you");
        QCOMPARE(notes->favorites(), 0);
    }
};

QTEST_GUILESS_MAIN(FriendNotesTest)

#include "FriendNotes_test.moc"
