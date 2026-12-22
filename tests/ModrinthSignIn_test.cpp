// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "modplatform/modrinth/shared/ModrinthSignInAnswer.h"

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
        QTest::newRow("a frame in a page") << line + "Sec-Fetch-Mode: navigate\r\nSec-Fetch-Dest: iframe\r\n\r\n" << "";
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
