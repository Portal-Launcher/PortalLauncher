// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "updater/ReleaseChecksum.h"

class ReleaseChecksumTest : public QObject {
    Q_OBJECT

   private slots:
    void test_findsAssetInComment()
    {
        const QString body =
            "Notes above.\n\n## Download and install\n...\n\n<!--\n"
            "sha256 PortalLauncher-Setup-1.0.8.exe 37FBD23F4B8B80DB676FFD01A765E21B5CB0A0924BDDA8B8CD978C1659E0E1BF\n"
            "sha256 PortalLauncher-Windows-MSVC-1.0.8.zip ad6d48d9099e7c6e9eb8ca07db93fb94c0ec1f37193404772535f53e5724eae4\n"
            "-->\n";
        QCOMPARE(releaseBodyChecksum(body, "PortalLauncher-Windows-MSVC-1.0.8.zip"),
                 QString("ad6d48d9099e7c6e9eb8ca07db93fb94c0ec1f37193404772535f53e5724eae4"));
        // case of the hex digits does not matter, the result is normalised
        QCOMPARE(releaseBodyChecksum(body, "portallauncher-setup-1.0.8.exe"),
                 QString("37fbd23f4b8b80db676ffd01a765e21b5cb0a0924bdda8b8cd978c1659e0e1bf"));
    }

    void test_missingOrMalformed()
    {
        QCOMPARE(releaseBodyChecksum("", "x.zip"), QString());
        QCOMPARE(releaseBodyChecksum("sha256 x.zip deadbeef\n", "x.zip"), QString());  // too short
        QCOMPARE(releaseBodyChecksum("sha256 y.zip " + QString(64, 'a') + "\n", "x.zip"), QString());
        // a hash mentioned in running text, not on its own line, is not trusted
        QCOMPARE(releaseBodyChecksum("the sha256 x.zip " + QString(64, 'a') + " is fine", "x.zip"), QString());
    }

    void test_findsAssetInVisibleList()
    {
        const QString hash = "ad6d48d9099e7c6e9eb8ca07db93fb94c0ec1f37193404772535f53e5724eae4";
        const QString body =
            "## Checksums\n\nThe SHA-256 of each download:\n\n"
            "- `PortalLauncher-Setup-2.2.1.exe`: `" +
            QString(64, 'b') +
            "`\n"
            "- `PortalLauncher-Windows-MSVC-2.2.1.zip`: `" +
            hash.toUpper() + "`\n";
        QCOMPARE(releaseBodyChecksum(body, "PortalLauncher-Windows-MSVC-2.2.1.zip"), hash);
        QCOMPARE(releaseBodyChecksum(body, "PortalLauncher-Setup-2.2.1.exe"), QString(64, 'b'));
        QCOMPARE(releaseBodyChecksum("* `x.zip`: `" + hash + "`\r\n", "x.zip"), hash);
    }

    void test_visibleListIsAsStrict()
    {
        const QString hash(64, 'a');
        QCOMPARE(releaseBodyChecksum("- `x.zip`: `" + hash.left(63) + "`\n", "x.zip"), QString());     // too short
        QCOMPARE(releaseBodyChecksum("- `x.zip`: `" + hash + "a`\n", "x.zip"), QString());             // too long
        QCOMPARE(releaseBodyChecksum("- `x.zip`: `" + QString(64, 'g') + "`\n", "x.zip"), QString());  // not hex
        QCOMPARE(releaseBodyChecksum("- `y.zip`: `" + hash + "`\n", "x.zip"), QString());
        // only a line of its own: not inside running text, not after other words
        QCOMPARE(releaseBodyChecksum("Its hash is - `x.zip`: `" + hash + "`\n", "x.zip"), QString());
        QCOMPARE(releaseBodyChecksum("- `x.zip`: `" + hash + "` is the hash\n", "x.zip"), QString());
        // the name in full, not a part of it
        QCOMPARE(releaseBodyChecksum("- `old-x.zip`: `" + hash + "`\n", "x.zip"), QString());
    }

    void test_bothFormsMustAgree()
    {
        const QString a(64, 'a'), b(64, 'b');
        const QString hidden = "<!--\nsha256 x.zip " + a + "\n-->\n";
        QCOMPARE(releaseBodyChecksum("- `x.zip`: `" + a + "`\n\n" + hidden, "x.zip"), a);
        QCOMPARE(releaseBodyChecksum("- `x.zip`: `" + a.toUpper() + "`\n\n" + hidden, "x.zip"), a);
        // a release whose two lists disagree (a hand edit gone wrong) gives no checksum, so nothing installs
        QCOMPARE(releaseBodyChecksum("- `x.zip`: `" + b + "`\n\n" + hidden, "x.zip"), QString());
        QCOMPARE(releaseBodyChecksum(hidden + "sha256 x.zip " + b + "\n", "x.zip"), QString());
        // the other assets of such a release are unaffected
        QCOMPARE(releaseBodyChecksum("- `x.zip`: `" + b + "`\n- `y.zip`: `" + b + "`\n" + hidden, "y.zip"), b);
    }
};

QTEST_GUILESS_MAIN(ReleaseChecksumTest)

#include "ReleaseChecksum_test.moc"
