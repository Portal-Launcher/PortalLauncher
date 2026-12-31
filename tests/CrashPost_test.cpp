// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "crashfix/CrashPost.h"
#include "crashfix/RunStage.h"

// A crash written up for others.
class CrashPostTest : public QObject {
    Q_OBJECT

   private slots:
    void everythingThatHelpsIsInIt()
    {
        CrashPost::Facts facts;
        facts.name = QStringLiteral("Cozy Pack");
        facts.stage = RunStage::World;
        facts.seconds = 12 * 60;
        facts.what = QStringLiteral("The crash happened inside Sodium.");
        facts.mod = QStringLiteral("Sodium");
        facts.modVersion = QStringLiteral("0.6.2");
        facts.minecraft = QStringLiteral("1.21.1");
        facts.loader = QStringLiteral("Fabric 0.16.9");
        facts.java = QStringLiteral("21.0.7");
        facts.memoryMb = 6144;
        facts.mods = 84;
        facts.portal = QStringLiteral("Portal 2.4.0");
        facts.system = QStringLiteral("Windows 11");
        facts.changed = { QStringLiteral("Sodium 0.6.1 to 0.6.2") };
        facts.tried = { QStringLiteral("More memory (did not help)") };
        facts.link = QStringLiteral("https://mclo.gs/abc1234");
        QCOMPARE(CrashPost::write(facts), QStringLiteral("**Cozy Pack crashes while playing**\n"
                                                        "The crash happened inside Sodium.\n"
                                                        "\n"
                                                        "- After: 12 min\n"
                                                        "- It leads to, not certain: Sodium 0.6.2\n"
                                                        "- Minecraft: 1.21.1, Fabric 0.16.9\n"
                                                        "- Mods: 84\n"
                                                        "- Java: 21.0.7\n"
                                                        "- Memory for the game: 6 GB\n"
                                                        "- Launcher: Portal 2.4.0\n"
                                                        "- System: Windows 11\n"
                                                        "- Changed since it last worked: Sodium 0.6.1 to 0.6.2\n"
                                                        "- Tried: More memory (did not help)\n"
                                                        "\n"
                                                        "Log: https://mclo.gs/abc1234"));
    }

    void whatIsNotKnownIsLeftOut()
    {
        CrashPost::Facts facts;
        facts.name = QStringLiteral("Cozy Pack");
        facts.minecraft = QStringLiteral("1.21.1");
        QCOMPARE(CrashPost::write(facts), QStringLiteral("**Cozy Pack crashes while starting**\n\n- Minecraft: 1.21.1"));
        facts.sure = true;
        facts.mod = QStringLiteral("Zoomify");
        QVERIFY(CrashPost::write(facts).contains(QStringLiteral("- Mod: Zoomify")));
    }
};

QTEST_GUILESS_MAIN(CrashPostTest)

#include "CrashPost_test.moc"
