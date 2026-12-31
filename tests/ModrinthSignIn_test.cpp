// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "modplatform/modrinth/shared/ModrinthSignInAnswer.h"
#include "modplatform/modrinth/shared/ModrinthSignInSeal.h"

using ModrinthSignIn::Asked;
using ModrinthSignIn::Page;

class ModrinthSignInTest : public QObject {
    Q_OBJECT

   private slots:
    void onlyTheBrowserItselfHandsOverASession_data()
    {
        QTest::addColumn<QByteArray>("asked");
        QTest::addColumn<QString>("code");
        const QByteArray line = "GET /?code=mra_abc HTTP/1.1\r\nHost: localhost:5000\r\n";
        QTest::newRow("the sign-in page") << line + "Sec-Fetch-Mode: navigate\r\nSec-Fetch-Dest: document\r\nSec-Fetch-Site: cross-site\r\n\r\n" << "mra_abc";
        QTest::newRow("a browser that does not say") << line + "\r\n" << "mra_abc";
        QTest::newRow("written as an address") << QByteArray("GET /?x=1&code=a%2Bb%3D HTTP/1.1\r\n\r\n") << "a+b=";
        QTest::newRow("a page's picture") << line + "Sec-Fetch-Mode: no-cors\r\nSec-Fetch-Dest: image\r\n\r\n" << "";
        QTest::newRow("a page's script") << line + "sec-fetch-mode: cors\r\n\r\n" << "";
        QTest::newRow("an older browser's script") << line + "Origin: https://example.org\r\n\r\n" << "";
        QTest::newRow("the page's hidden frame") << line + "Sec-Fetch-Mode: navigate\r\nSec-Fetch-Dest: iframe\r\n\r\n" << "mra_abc";
        QTest::newRow("the tab's picture") << QByteArray("GET /favicon.ico HTTP/1.1\r\n\r\n") << "";
        QTest::newRow("sent, not asked") << QByteArray("POST /?code=mra_abc HTTP/1.1\r\n\r\n") << "";
        QTest::newRow("nothing in it") << QByteArray("\r\n\r\n") << "";
    }

    void onlyTheBrowserItselfHandsOverASession()
    {
        QFETCH(QByteArray, asked);
        QFETCH(QString, code);
        // It arrives in pieces, and nothing is decided before the whole of it is here.
        for (qsizetype size = 0; size < asked.size(); size++) {
            if (!asked.left(size).contains("\r\n\r\n"))
                QVERIFY(ModrinthSignIn::read(asked.left(size)).kind == Asked::Kind::Unfinished);
        }
        const Asked got = ModrinthSignIn::read(asked);
        QCOMPARE(got.code, code);
        QVERIFY(got.kind == (code.isEmpty() ? Asked::Kind::Other : Asked::Kind::Session));
    }

    // What Edge sends from modrinth.com, both ways the page has.
    void theNumberSaysItIsTheSignInPage_data()
    {
        QTest::addColumn<QByteArray>("asked");
        QTest::addColumn<bool>("taken");
        const QByteArray frame = "Host: 127.0.0.1:5000\r\nSec-Fetch-Site: cross-site\r\nSec-Fetch-Mode: navigate\r\nSec-Fetch-Dest: iframe\r\n\r\n";
        const QByteArray button = "Host: 127.0.0.1:5000\r\nSec-Fetch-Site: cross-site\r\nSec-Fetch-Mode: no-cors\r\nSec-Fetch-Dest: empty\r\n\r\n";
        QTest::newRow("in its frame") << "GET /?code=AgBb-_x&nonce=n1 HTTP/1.1\r\n" + frame << true;
        QTest::newRow("from its button") << "GET /?code=AgBb-_x&nonce=n1 HTTP/1.1\r\n" + button << true;
        QTest::newRow("an earlier sign-in") << "GET /?code=AgBb-_x&nonce=n0 HTTP/1.1\r\n" + frame << false;
        QTest::newRow("another page") << "GET /?code=AgBb-_x HTTP/1.1\r\n" + frame << false;
    }

    void theNumberSaysItIsTheSignInPage()
    {
        QFETCH(QByteArray, asked);
        QFETCH(bool, taken);
        const Asked got = ModrinthSignIn::read(asked, QStringLiteral("n1"));
        QVERIFY(got.kind == (taken ? Asked::Kind::Session : Asked::Kind::Other));
        QCOMPARE(got.code, taken ? QStringLiteral("AgBb-_x") : QString());
    }

    void itComesAsALinkToo()
    {
        const auto link = ModrinthSignIn::readLink(QUrl(QStringLiteral("modrinth://auth?code=AgBb-_x&nonce=n1")));
        QVERIFY(link.is);
        QCOMPARE(link.code, QStringLiteral("AgBb-_x"));
        QCOMPARE(link.nonce, QStringLiteral("n1"));
        QVERIFY(!ModrinthSignIn::readLink(QUrl(QStringLiteral("modrinth://modpack/auth"))).is);
        QVERIFY(!ModrinthSignIn::readLink(QUrl(QStringLiteral("portal://auth?code=a&nonce=b"))).is);
    }

    // Locked by the page's own script (crypto.subtle), so both sides mean the same thing by it.
    void onlyItsOwnAnswerOpens()
    {
        const auto key = [](const char* text) { return QByteArray::fromBase64(text, QByteArray::Base64UrlEncoding); };
        const QString nonce = QStringLiteral("c2lnbi1pbi1udW1iZXI");
        const ModrinthSignInSeal seal(key("MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgbZ9TV-g3Qj4r8bdEJhq_7OVGNgW0GBQLuMaQAdMm7AqhRANCAARsFQRBb4mvXN3oj58h"
                                          "-kCl5nR3SlxL9wS2feU-vQc0W5E7S2-6jnZCXtBhYh36vvNzC8fhP9Ycg0hXmnyE8RGO"),
                                      nonce);
        if (!seal.ready())
            QSKIP("Built without OpenSSL");
        const QString page = QStringLiteral("AgBbMFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEzSfMBNFNTXiCW4dpa6Byyx8A3ABvvw6JthmmVmn4IQHTro87FagKWFWjPtue1gMdNvQSA9EFFVvxRLPwZaPy");
        const QString right = page + QStringLiteral("5N7QQkFUetmFcm38NS0Z5hyQf0IivCRSuQfV9DInwiIcTc4lEJ4Vurm-neVbF56XX3h40oTpCNClPJb0mOKEW3v0Y1cGwuuYZtNnMCJG0e0jRHMVqG5UFgucl"
                                                    "kxIvVnYbDu7J8KzBWPPckqdGRWnXQw");
        const QString anothers = page + QStringLiteral("5M0ekbPf8kNXx1EC_UKlHdemkUzw828WVaKHxThSU4yI8VMDgTgnQO1UtX40dyM_rrHawKogtHr5zF-XbLsNw2ekn0SugSjve4ORW3viMI0_nV5DZwaZ0-6"
                                                       "_q96GGV2jRGywlrQ");
        const QString noSession = page + QStringLiteral("5CM47uRJvgbbpSW0WuV0X7fbsb7b6ihWyR25XejTPhAYCDZnvx1ciD-jXk8YUFktHTFeD_2PB2dOSBJlTYw");
        QCOMPARE(seal.publicKey(), QStringLiteral("MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEbBUEQW-Jr1zd6I-fIfpApeZ0d0pcS_cEtn3lPr0HNFuRO0tvuo52Ql7QYWId-r7zcwvH4T_WHINIV5p8hPERjg"));
        QCOMPARE(seal.open(right), QStringLiteral("mra_") + QStringLiteral("Ab3").repeated(20));
        QCOMPARE(seal.open(anothers), QString());
        QCOMPARE(seal.open(noSession), QString());
        QCOMPARE(seal.open(right.left(right.size() - 4)), QString());
        QCOMPARE(seal.open(QStringLiteral("AgBb")), QString());
        QCOMPARE(seal.open(QStringLiteral("not base64!")), QString());
        QCOMPARE(ModrinthSignInSeal(QByteArray(), nonce).open(right), QString());

        const ModrinthSignInSeal one;
        const ModrinthSignInSeal two;
        QVERIFY(one.ready() && two.ready());
        QVERIFY(one.nonce() != two.nonce() && one.publicKey() != two.publicKey());
        QCOMPARE(one.open(right), QString());
    }

    void oneWithoutAnEndIsLetGo() { QVERIFY(ModrinthSignIn::read(QByteArray(40000, 'a')).kind == Asked::Kind::TooLong); }

    void theTabSaysWhoIsSignedIn()
    {
        const QByteArray in = ModrinthSignIn::answer(Page::SignedIn, "Ann<b>");
        QVERIFY(in.contains("Ann&lt;b&gt;"));
        QVERIFY(!ModrinthSignIn::answer(Page::NotSignedIn).contains("<title>Signed in"));
        QVERIFY(ModrinthSignIn::answer(Page::Nothing).startsWith("HTTP/1.1 404"));
    }
};

QTEST_GUILESS_MAIN(ModrinthSignInTest)

#include "ModrinthSignIn_test.moc"
