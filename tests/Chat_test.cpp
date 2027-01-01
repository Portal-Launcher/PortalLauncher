// SPDX-License-Identifier: GPL-3.0-only
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <functional>

#include "portalaccount/Chat.h"

using namespace PortalAccount;
using State = ChatNote::State;

namespace {

const QString kDee = QStringLiteral("dee00000000000000000000000000001");
const QString kSam = QStringLiteral("5a500000000000000000000000000002");

// The service's side of the line, played by the test: what the launcher says is written down, and answered by hand.
struct Line {
    struct Asked {
        QJsonObject message;
        Account::Callback then;
    };
    QList<Asked> asked;
    qint64 clock = 1'800'000'000'000;

    Chat::Wire wire()
    {
        return { [this](const QJsonObject& message, const Account::Callback& then) { asked.append({ message, then }); },
                 [this] { return clock; } };
    }
    QList<QJsonObject> said(const char* kind) const
    {
        QList<QJsonObject> out;
        for (const Asked& one : asked)
            if (one.message.value("t").toString() == QLatin1String(kind))
                out.append(one.message);
        return out;
    }
    // Answers the first of that kind that waits.
    bool answer(const char* kind, const QJsonObject& body)
    {
        for (qsizetype i = 0; i < asked.size(); ++i)
            if (asked.at(i).message.value("t").toString() == QLatin1String(kind)) {
                const Asked one = asked.takeAt(i);
                if (one.then)
                    one.then({ true, 200, {}, {}, body, 0 });
                return true;
            }
        return false;
    }
    bool refuse(const char* kind, const char* code, int after = 0)
    {
        for (qsizetype i = 0; i < asked.size(); ++i)
            if (asked.at(i).message.value("t").toString() == QLatin1String(kind)) {
                const Asked one = asked.takeAt(i);
                if (one.then)
                    one.then({ false, 400, QString::fromLatin1(code), {}, {}, after });
                return true;
            }
        return false;
    }
};

QJsonObject hello(const QJsonArray& waiting = {}, int pcs = 0, int pages = 0)
{
    return { { "keep", 30 }, { "longest", 500 }, { "me", "friends" },   { "quiet", QJsonArray() },
             { "pcs", pcs }, { "pages", pages }, { "waiting", waiting } };
}
QJsonObject came(const QString& from, const QString& id, qint64 at, const QString& text)
{
    return { { "t", "chat" }, { "from", from }, { "id", id }, { "at", at }, { "text", text }, { "seal", "seal-" + id } };
}
QJsonObject waits(const QString& with, const QString& id, qint64 at, const QString& text, bool mine = false, bool seen = false)
{
    QJsonObject out{ { "with", with }, { "id", id }, { "at", at }, { "text", text }, { "seal", "seal-" + id } };
    if (mine)
        out.insert("mine", true);
    if (seen)
        out.insert("seen", true);
    return out;
}

}  // namespace

class ChatTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_files = 0;
    QString file() { return m_dir.filePath(QStringLiteral("a%1/messages.sqlite").arg(++m_files)); }

   private slots:
    void initTestCase()
    {
        if (!ChatBook::possible())
            QSKIP("This Qt has no SQLite, so there are no messages");
    }

    void aReportNamesItsMessage()
    {
        const QJsonObject body = PortalAccount::chatReport(kDee, "rude", { { kDee, "old", 100, false, State::Delivered, "a", "s1" },
                                                                           { kDee, "new", 300, false, State::Delivered, "b", "s2" },
                                                                           { kDee, "own", 400, true, State::Kept, "c", "s3" } });
        QCOMPARE(body["about"].toString(), QString(kDee));
        QCOMPARE(body["why"].toString(), QString("rude"));
        // The newest of theirs, not the player's own.
        QCOMPARE(body["item"].toString(), QString("new"));
        const QJsonArray said = body["messages"].toArray();
        QCOMPARE(said.size(), 3);
        QCOMPARE(said.at(0).toObject(), (QJsonObject{ { "id", "old" }, { "at", 100 }, { "text", "a" }, { "seal", "s1" } }));
        QCOMPARE(said.at(2).toObject()["mine"].toBool(), true);
    }

    void theBookKeepsWhatWasSaid()
    {
        const QString path = file();
        {
            ChatBook book;
            QVERIFY(book.open(path));
            QVERIFY(book.put({ kDee, "one-one-one", 100, false, State::Delivered, "Hi", "s1" }));
            QVERIFY(book.put({ kDee, "two-two-two", 200, true, State::Kept, "Hello \U0001F44B", "s2" }));
            QVERIFY(book.put({ kSam, "three-three", 150, false, State::Delivered, "Sam here", "s3" }));
            // the same one twice is one, and what is said about it never steps back
            QVERIFY(!book.put({ kDee, "two-two-two", 200, true, State::Delivered, "Hello \U0001F44B", "s2" }));
            QVERIFY(!book.put({ kDee, "two-two-two", 999, true, State::Kept, "something else", "s9" }));
            // nobody can put words into the player's mouth
            QVERIFY(!book.put({ kDee, "two-two-two", 200, false, State::Delivered, "forged", "s2" }));
            book.setDraft(kDee, "half a sent");
            book.setName(kDee, "Dee");
        }
        ChatBook book;
        QVERIFY(book.open(path));
        QCOMPARE(book.count(), 3);
        const auto own = book.find(kDee, "two-two-two");
        QVERIFY(own);
        QCOMPARE(own->state, State::Delivered);
        QCOMPARE(own->text, QStringLiteral("Hello \U0001F44B"));
        QCOMPARE(own->at, 200);
        QCOMPARE(book.draft(kDee), QStringLiteral("half a sent"));
        QCOMPARE(book.nameOf(kDee), QStringLiteral("Dee"));
        const auto talks = book.talks();
        QCOMPARE(talks.size(), 2);
        QCOMPARE(talks.at(0).peer, kDee);
        QCOMPARE(talks.at(0).unread, 1);
        QVERIFY(book.setRead(kDee, 100));
        QCOMPARE(book.unread(kDee), 0);
        // what is written now stands last, whatever the clock of this PC says
        QVERIFY(book.put({ kDee, "four-four-four", 1, true, State::Sending, "from a PC that is late", {} }));
        QCOMPARE(book.page(kDee, 10).constFirst().id, QStringLiteral("four-four-four"));
        QCOMPARE(book.page(kDee, 10, 200).size(), 1);
    }

    void aDamagedBookIsPutAside()
    {
        const QString path = file();
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile broken(path);
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write(QByteArray(5000, 'x'));
        broken.close();
        ChatBook book;
        QVERIFY(book.open(path));
        QVERIFY(book.put({ kDee, "one-one-one", 100, false, State::Delivered, "Hi", "s1" }));
        QVERIFY(QFile::exists(path + ".bad"));
    }

    void whatWasDeletedStaysAway()
    {
        const QString path = file();
        ChatBook book;
        QVERIFY(book.open(path));
        book.put({ kDee, "one-one-one", 100, false, State::Delivered, "a very private word", "s1" });
        book.put({ kSam, "sam-sam-sam", 90, false, State::Delivered, "Hi", "s1" });
        book.clear(kDee);
        QCOMPARE(book.count(), 1);
        // another PC still has it and hands it over
        QVERIFY(!book.put({ kDee, "one-one-one", 100, false, State::Delivered, "a very private word", "s1" }));
        QVERIFY(book.put({ kDee, "new-new-new", 101, false, State::Delivered, "new", "s2" }));
        QCOMPARE(book.unread(kDee), 1);
        book.clearAll();
        QCOMPARE(book.count(), 0);
        QVERIFY(!book.put({ kSam, "sam-sam-sam", 90, false, State::Delivered, "Hi", "s1" }));
        book.close();
        // nothing of it is left in the file
        for (const QString& name : { path, path + "-wal" }) {
            QFile file(name);
            if (file.open(QIODevice::ReadOnly))
                QVERIFY(!file.readAll().contains("a very private word"));
        }
    }

    void sendsInOrderAndHearsThatItArrived()
    {
        Line line;
        Chat chat(line.wire());
        chat.open(file());
        QVERIFY(!chat.on());
        // before Portal has said that there are messages, there are none
        QVERIFY(chat.write(kDee, "too early").isEmpty());
        chat.begin(hello());
        QVERIFY(chat.on());
        const QString first = chat.write(kDee, "  one\r\ntwo   \n\n\n\nthree ");
        const QString second = chat.write(kDee, "after it");
        QVERIFY(!first.isEmpty() && first != second);
        QCOMPARE(line.said("chat.say").size(), 1);
        QCOMPARE(line.said("chat.say").constFirst().value("text").toString(), QStringLiteral("one\ntwo\n\nthree"));
        QVERIFY(!line.said("chat.say").constFirst().contains("seal"));
        QVERIFY(line.answer("chat.say", { { "at", 5000 }, { "seal", "abc" } }));
        QCOMPARE(chat.book().find(kDee, first)->state, State::Passed);
        QCOMPARE(chat.book().find(kDee, first)->at, 5000);
        // the friend's launcher is quicker than Portal's answer
        chat.heard({ { "t", "chat.got" }, { "by", kDee }, { "ids", QJsonArray{ first, second } } });
        QVERIFY(line.answer("chat.say", { { "at", 5001 }, { "seal", "abd" } }));
        QCOMPARE(chat.book().find(kDee, first)->state, State::Delivered);
        QCOMPARE(chat.book().find(kDee, second)->state, State::Delivered);
        QCOMPARE(chat.book().page(kDee, 10).constFirst().id, second);
        QVERIFY(chat.write(kDee, " \n\u200d ").isEmpty());
    }

    void whatPortalMadeOfTheWordsIsKept()
    {
        Line line;
        Chat chat(line.wire());
        chat.open(file());
        chat.begin(hello());
        const QString id = chat.write(kDee, QStringLiteral("turned \u202Earound"));
        QVERIFY(line.answer("chat.say", { { "at", 5000 }, { "seal", "abc" }, { "text", "turned around" }, { "kept", true } }));
        QCOMPARE(chat.book().find(kDee, id)->text, QStringLiteral("turned around"));
        QCOMPARE(chat.book().find(kDee, id)->state, State::Kept);
    }

    void waitsForTheLineAndKeepsItsName()
    {
        const QString path = file();
        QString id;
        {
            Line line;
            Chat chat(line.wire());
            chat.open(path);
            chat.begin(hello());
            chat.lost();
            QVERIFY(chat.on());
            QVERIFY(!chat.up());
            id = chat.write(kDee, "written on a train");
            QVERIFY(!id.isEmpty());
            QVERIFY(line.asked.isEmpty());
        }
        // the launcher was closed in between
        Line line;
        Chat chat(line.wire());
        chat.open(path);
        QCOMPARE(chat.book().find(kDee, id)->state, State::Sending);
        chat.begin(hello());
        QCOMPARE(line.said("chat.say").size(), 1);
        QCOMPARE(line.said("chat.say").constFirst().value("id").toString(), id);
        // the line goes before the answer comes: it goes out once more, and is still the same message
        const auto then = line.asked.takeFirst().then;
        chat.lost();
        then({ false, 0, QStringLiteral("offline"), {}, {}, 0 });
        QCOMPARE(chat.book().find(kDee, id)->state, State::Sending);
        chat.begin(hello());
        QCOMPARE(line.said("chat.say").constFirst().value("id").toString(), id);
    }

    void saysWhyItWasNotSent()
    {
        Line line;
        Chat chat(line.wire());
        chat.open(file());
        chat.begin(hello());
        const QString id = chat.write(kDee, "hello?");
        const QString next = chat.write(kSam, "hi Sam");
        QVERIFY(line.refuse("chat.say", "they_off"));
        QCOMPARE(chat.book().find(kDee, id)->state, State::Failed);
        QCOMPARE(chat.why(id), QStringLiteral("they_off"));
        // the others go on
        QCOMPARE(line.said("chat.say").constFirst().value("id").toString(), next);
        QVERIFY(line.answer("chat.say", { { "at", 5000 }, { "seal", "abc" } }));
        chat.again(kDee, id);
        QCOMPARE(chat.book().find(kDee, id)->state, State::Sending);
        QCOMPARE(line.said("chat.say").size(), 1);
        // "slower" is waited out quietly
        QVERIFY(line.refuse("chat.say", "slow_down", 1));
        QCOMPARE(chat.book().find(kDee, id)->state, State::Sending);
        QTRY_COMPARE_WITH_TIMEOUT(line.said("chat.say").size(), 1, 3000);
        QVERIFY(line.refuse("chat.say", "not_friends"));
        chat.drop(kDee, id);
        QVERIFY(!chat.book().find(kDee, id));
        // a message that went cannot be made to vanish that way
        const QString sent = chat.book().page(kSam, 1).constFirst().id;
        chat.drop(kSam, sent);
        QVERIFY(chat.book().find(kSam, sent));
    }

    void whatArrivesIsWrittenDownFirst()
    {
        Line line;
        Chat chat(line.wire());
        chat.open(file());
        chat.begin(hello());
        QSignalSpy news(&chat, &Chat::arrived);
        chat.heard(came(kDee, "aaaaaaaaaaaa", 7000, "one"));
        chat.heard(came(kDee, "bbbbbbbbbbbb", 7001, "two"));
        chat.heard(came(kDee, "bbbbbbbbbbbb", 7001, "two"));
        QCOMPARE(news.size(), 2);
        QCOMPARE(chat.unread(), 2);
        QVERIFY(line.said("chat.got").isEmpty());
        // one word for both
        QTRY_COMPARE_WITH_TIMEOUT(line.said("chat.got").size(), 1, 4000);
        QCOMPARE(line.said("chat.got").constFirst().value("ids").toArray().size(), 2);
        chat.look(kDee);
        QCOMPARE(chat.unread(), 0);
        // nobody else of this player is there to be told
        QTest::qWait(2700);
        QVERIFY(line.said("chat.seen").isEmpty());
        chat.heard({ { "t", "chat.quiet" }, { "with", kDee }, { "on", true } });
        chat.heard(came(kDee, "cccccccccccc", 7002, "three"));
        QCOMPARE(chat.unread(), 0);
        QCOMPARE(chat.book().unread(kDee), 1);
        // not a person: nothing
        chat.heard(came("../../etc", "dddddddddddd", 7003, "x"));
        QCOMPARE(chat.book().count(), 3);
    }

    void takesWhatWaited()
    {
        Line line;
        Chat chat(line.wire());
        chat.open(file());
        QSignalSpy news(&chat, &Chat::arrived);
        QJsonObject first =
            hello({ waits(kDee, "aaaaaaaaaaaa", 7000, "read on the website", false, true), waits(kDee, "bbbbbbbbbbbb", 7001, "new"),
                    waits(kSam, "cccccccccccc", 7002, "written on the website", true) });
        first.insert("more", true);
        chat.begin(first);
        QCOMPARE(chat.book().count(), 3);
        QCOMPARE(chat.unread(), 1);
        QCOMPARE(news.size(), 1);
        QCOMPARE(news.at(0).at(1).value<QList<ChatNote>>().size(), 1);
        const auto got = line.said("chat.got");
        QCOMPARE(got.size(), 2);
        QCOMPARE(got.at(0).value("with").toString(), kDee);
        QVERIFY(!got.at(0).contains("more"));
        QCOMPARE(got.at(1).value("mine").toBool(), true);
        QCOMPARE(got.at(1).value("more").toBool(), true);
        line.asked.clear();
        chat.heard({ { "t", "chat.wait" }, { "waiting", QJsonArray{ waits(kDee, "dddddddddddd", 7003, "the rest") } } });
        QCOMPARE(line.said("chat.got").size(), 1);
        QCOMPARE(chat.unread(), 2);
    }

    void aFriendWhoseLauncherSaysNothing()
    {
        Line line;
        const QString path = file();
        QString id;
        {
            Chat chat(line.wire());
            chat.open(path);
            chat.begin(hello());
            id = chat.write(kDee, "are you there?");
            QVERIFY(line.answer("chat.say", { { "at", line.clock }, { "seal", "abc" } }));
        }
        line.asked.clear();
        Chat chat(line.wire());
        chat.open(path);
        chat.begin(hello());
        QTRY_COMPARE_WITH_TIMEOUT(line.said("chat.say").size(), 1, 5000);
        const QJsonObject again = line.said("chat.say").constFirst();
        QCOMPARE(again.value("id").toString(), id);
        QCOMPARE(again.value("at").toInteger(), line.clock);
        QCOMPARE(again.value("seal").toString(), QStringLiteral("abc"));
        QVERIFY(line.answer("chat.say", { { "at", line.clock }, { "seal", "abc" }, { "kept", true } }));
        QCOMPARE(chat.book().find(kDee, id)->state, State::Kept);

        // back the next day: Portal does not hold it any more, so the friend has it
        line.asked.clear();
        chat.lost();
        chat.begin(hello());
        QCOMPARE(line.said("chat.check").constFirst().value("ids").toArray(), QJsonArray{ id });
        QVERIFY(line.answer("chat.check", { { "waiting", QJsonArray{ id } } }));
        QCOMPARE(chat.book().find(kDee, id)->state, State::Kept);
        // back after a holiday: Portal has let go of it, and nobody can say whether the friend was there first
        line.clock += 31LL * 24 * 3600 * 1000;
        chat.lost();
        chat.begin(hello());
        QVERIFY(line.answer("chat.check", { { "waiting", QJsonArray() } }));
        QCOMPARE(chat.book().find(kDee, id)->state, State::Unsure);
        const QString later = chat.write(kDee, "and now?");
        QVERIFY(line.answer("chat.say", { { "at", line.clock }, { "seal", "abc" }, { "kept", true } }));
        chat.lost();
        line.asked.clear();
        chat.begin(hello());
        QVERIFY(line.answer("chat.check", { { "waiting", QJsonArray() } }));
        QCOMPARE(chat.book().find(kDee, later)->state, State::Delivered);
    }

    void twoPcsTellEachOther()
    {
        Line here;
        Line there;
        Chat mine(here.wire());
        Chat other(there.wire());
        mine.open(file());
        other.open(file());
        mine.begin(hello());
        for (int i = 0; i < 250; ++i)
            mine.heard(came(i % 2 ? kDee : kSam, QStringLiteral("message-%1").arg(i, 4, 10, QLatin1Char('0')), 10'000 + i,
                            QStringLiteral("word %1").arg(i)));
        mine.look(kDee);
        QSignalSpy news(&other, &Chat::arrived);
        other.begin(hello({}, 1));
        // three pages of it, each asked for after the last
        for (int page = 0; page < 3; ++page) {
            const auto asked = there.said("chat.ask");
            QCOMPARE(asked.size(), 1);
            there.asked.clear();
            QJsonObject ask = asked.constFirst();
            ask.insert("for", "line-2");
            here.asked.clear();
            mine.heard(ask);
            const auto gave = here.said("chat.give");
            QCOMPARE(gave.size(), 1);
            QVERIFY(QJsonDocument(gave.constFirst()).toJson(QJsonDocument::Compact).size() < 48 * 1024);
            other.heard(gave.constFirst());
        }
        QVERIFY(there.said("chat.ask").isEmpty());
        QCOMPARE(other.book().count(), 250);
        QCOMPARE(other.book().unread(kDee), 0);
        QCOMPARE(other.book().unread(kSam), 125);
        // what this PC heard elsewhere is no news on this one
        QCOMPARE(news.size(), 0);

        // away for a while: only what was said meanwhile is asked for
        other.lost();
        mine.heard(came(kDee, "while-away-1", 20'000, "missed"));
        there.asked.clear();
        other.begin(hello());
        QVERIFY(there.said("chat.ask").isEmpty());
        other.heard(came(kDee, "both-here-01", 20'001, "seen by both"));
        other.heard({ { "t", "chat.lines" }, { "pcs", 1 }, { "pages", 0 } });
        QCOMPARE(there.said("chat.ask").constFirst().value("since").toInteger(), 10'249);
    }

    void aPageOfTheWebsiteAsks()
    {
        Line line;
        Chat chat(line.wire());
        chat.open(file());
        chat.begin(hello());
        for (int i = 0; i < 70; ++i)
            chat.heard(came(kDee, QStringLiteral("message-%1").arg(i, 4, 10, QLatin1Char('0')), 10'000 + i,
                            QString(i == 69 ? 5 : 400, QChar(0x4e00))));
        chat.write(kDee, "not sent yet");
        line.asked.clear();
        chat.heard({ { "t", "chat.ask" }, { "for", "page-1" }, { "page", true }, { "key", "k1" } });
        QJsonObject gave = line.said("chat.give").constFirst();
        QCOMPARE(gave.value("for").toString(), QStringLiteral("page-1"));
        QCOMPARE(gave.value("key").toString(), QStringLiteral("k1"));
        QCOMPARE(gave.value("chats").toArray().size(), 1);
        QCOMPARE(gave.value("chats").toArray().at(0).toObject().value("at").toInteger(), 10'069);
        line.asked.clear();
        chat.heard({ { "t", "chat.ask" }, { "for", "page-1" }, { "page", true }, { "with", kDee } });
        gave = line.said("chat.give").constFirst();
        const auto page = gave.value("messages").toArray();
        QVERIFY(page.size() > 10);
        QVERIFY(gave.value("more").toBool());
        QVERIFY(QJsonDocument(gave).toJson(QJsonDocument::Compact).size() < 48 * 1024);
        QCOMPARE(page.at(0).toObject().value("at").toInteger(), 10'069);
        line.asked.clear();
        chat.heard({ { "t", "chat.ask" }, { "for", "page-1" }, { "page", true }, { "with", kDee }, { "before", 10'010 } });
        QCOMPARE(line.said("chat.give").constFirst().value("messages").toArray().size(), 10);
        QVERIFY(!line.said("chat.give").constFirst().contains("more"));

        // the player does not want that: the page hears no more than so
        chat.setShowsPages(false);
        line.asked.clear();
        chat.heard({ { "t", "chat.ask" }, { "for", "page-1" }, { "page", true }, { "with", kDee } });
        gave = line.said("chat.give").constFirst();
        QVERIFY(gave.value("off").toBool());
        QVERIFY(!gave.contains("messages"));
        // another PC of theirs is something else
        line.asked.clear();
        chat.heard({ { "t", "chat.ask" }, { "for", "pc-2" }, { "page", false }, { "since", 0 } });
        QVERIFY(!line.said("chat.give").constFirst().value("messages").toArray().isEmpty());
        // whoever was blocked is not spoken of
        chat.setHidden({ kDee });
        chat.setShowsPages(true);
        QCOMPARE(chat.unread(), 0);
        line.asked.clear();
        chat.heard({ { "t", "chat.ask" }, { "for", "page-1" }, { "page", true } });
        QVERIFY(line.said("chat.give").constFirst().value("chats").toArray().isEmpty());
    }

    void switchedOffForEverybody()
    {
        Line line;
        Chat chat(line.wire());
        chat.open(file());
        QSignalSpy states(&chat, &Chat::stateChanged);
        chat.begin({});
        QVERIFY(!chat.on());
        chat.heard(came(kDee, "aaaaaaaaaaaa", 7000, "one"));
        QCOMPARE(chat.book().count(), 0);
        chat.heard({ { "t", "chat.on" }, { "chat", hello() } });
        QVERIFY(chat.on() && chat.up());
        chat.heard(came(kDee, "aaaaaaaaaaaa", 7000, "one"));
        chat.heard({ { "t", "chat.off" } });
        QVERIFY(!chat.on() && !chat.up());
        QCOMPARE(chat.book().count(), 1);
        // another account on this PC has a book of its own
        chat.open(file());
        QCOMPARE(chat.book().count(), 0);
    }
};

QTEST_GUILESS_MAIN(ChatTest)

#include "Chat_test.moc"
