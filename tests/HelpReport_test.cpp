// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "portalsocial/HelpReport.h"

using namespace PortalSocial;

namespace {

QString nameOf(const QString& project)
{
    return project == QLatin1String("m:AANobbMI") ? QStringLiteral("Sodium") : QStringLiteral("Iris");
}
HelpReport laptop()
{
    HelpReport out;
    out.minecraft = QStringLiteral("1.21.1");
    out.loader = QStringLiteral("fabric");
    out.loaderVersion = QStringLiteral("0.16.9");
    out.version = out.newest = 9;
    out.given = 4096;
    out.memory = 16384;
    out.chips = QStringList{ QStringLiteral("Intel(R) UHD Graphics 620"), QStringLiteral("NVIDIA GeForce MX450") };
    out.used = QStringLiteral("Intel(R) UHD Graphics 620");
    out.render = 10;
    out.settings = true;
    out.ended = QStringLiteral("fine");
    return out;
}
QStringList keys(const HelpReport& theirs, const HelpReport& mine = {})
{
    QStringList out;
    for (const HelpCause& cause : helpCauses(theirs, mine, nameOf))
        out.append(cause.key);
    return out;
}

}  // namespace

class HelpReportTest : public QObject {
    Q_OBJECT

   private slots:
    void theSlowerChipIsNamedFirst()
    {
        QCOMPARE(keys(laptop()), QStringList{ QStringLiteral("chip") });
        HelpReport one = laptop();
        one.used = QStringLiteral("NVIDIA GeForce MX450");
        QVERIFY(keys(one).isEmpty());
        // Two chips, and the game did not say which: that is no reason to claim anything.
        one.used.clear();
        QVERIFY(keys(one).isEmpty());
    }

    void outOfMemoryGetsMoreOnlyWhereThereIsMore()
    {
        HelpReport one = laptop();
        one.used.clear();
        one.ended = QStringLiteral("memory");
        const QList<HelpCause> causes = helpCauses(one, {}, nameOf);
        QCOMPARE(causes.constFirst().key, QStringLiteral("memory"));
        QCOMPARE(causes.constFirst().fixes.constFirst().to.toInt(), 6144);
        one.memory = 8192;
        QCOMPARE(keys(one).constFirst(), QStringLiteral("memoryFull"));
    }

    void aModTheyAddedIsNamedWhenTheCrashDoes()
    {
        HelpReport one = laptop();
        one.used.clear();
        one.ended = QStringLiteral("mods");
        one.more = QStringList{ QStringLiteral("m:AANobbMI"), QStringLiteral("m:YL57xq9U") };
        QCOMPARE(keys(one), QStringList{ QStringLiteral("more") });
        one.suspects = QStringList{ QStringLiteral("m:AANobbMI") };
        const QList<HelpCause> causes = helpCauses(one, {}, nameOf);
        QCOMPARE(causes.size(), 1);
        QCOMPARE(causes.constFirst().fixes.constFirst(), (HelpFix{ QStringLiteral("off"), QStringLiteral("m:AANobbMI") }));
        QVERIFY(causes.constFirst().title.contains(QLatin1String("Sodium")));
    }

    static HelpReport played(int fps, int pauses, int collecting, int longest)
    {
        HelpReport one = laptop();
        one.used.clear();
        one.ended = QStringLiteral("fine");
        one.played = 60;
        one.fps = fps;
        one.low = fps / 2;
        one.pauses = pauses;
        one.collecting = collecting;
        one.longest = longest;
        return one;
    }

    void longPausesHaveTheirReason()
    {
        QVERIFY(keys(played(90, 2, 0, 400)).isEmpty());
        const HelpReport tidying = played(90, 40, 33, 1800);
        QList<HelpCause> causes = helpCauses(tidying, {}, nameOf);
        QCOMPARE(causes.constFirst().key, QStringLiteral("tidying"));
        QCOMPARE(causes.constFirst().sure, HelpCause::Sure::Likely);
        QCOMPARE(causes.constFirst().fixes.constFirst(), (HelpFix{ QStringLiteral("memory"), 6144 }));
        QVERIFY(causes.constFirst().why.contains(QLatin1String("40")) && causes.constFirst().why.contains(QLatin1String("33")));
        QCOMPARE(HelpReport::read(tidying.json()), tidying);
        // Something else held it up: no more memory for that.
        causes = helpCauses(played(90, 40, 3, 1800), {}, nameOf);
        QCOMPARE(causes.constFirst().key, QStringLiteral("still"));
        QVERIFY(std::none_of(causes.constFirst().fixes.cbegin(), causes.constFirst().fixes.cend(), [](const HelpFix& fix) { return fix.what == QLatin1String("memory"); }));
        // Three minutes say nothing.
        HelpReport brief = tidying;
        brief.played = 3;
        QVERIFY(keys(brief).isEmpty());
    }

    void thoseItRunsWellForAreTheMeasure()
    {
        HelpReport far = played(80, 30, 1, 900);
        far.render = 32;
        HelpReport fine = played(100, 1, 0, 300);
        fine.render = 12;
        HelpReport bad = played(100, 60, 0, 4000);
        bad.render = 30;
        QVERIFY(runsWell(fine) && !runsWell(bad) && !runsWell(far));
        const auto still = [&](const QList<HelpReport>& others) { return helpCauses(far, {}, nameOf, others).constFirst(); };
        QVERIFY(still({ fine, fine, bad }).fixes.contains(HelpFix{ QStringLiteral("render"), 12 }));
        // Somebody it runs badly for, too, is no measure.
        QVERIFY(!still({ bad }).fixes.contains(HelpFix{ QStringLiteral("render"), 30 }));
        // Slow next to the others, with nothing else to blame.
        const HelpReport slow = played(25, 1, 0, 300);
        QVERIFY(keys(slow).isEmpty());
        const QList<HelpCause> causes = helpCauses(slow, {}, nameOf, { fine });
        QCOMPARE(causes.size(), 1);
        QCOMPARE(causes.constFirst().key, QStringLiteral("slow"));
        // Another Java than all of them.
        HelpReport old = played(90, 0, 0, 0);
        old.java = 17;
        HelpReport right = fine;
        right.java = 21;
        QCOMPARE(helpCauses(old, {}, nameOf, { right, right }).constFirst().key, QStringLiteral("java"));
    }

    void nothingFoundIsNothingSaid()
    {
        HelpReport fine = laptop();
        fine.used = QStringLiteral("NVIDIA GeForce MX450");
        QVERIFY(keys(fine).isEmpty());
        QVERIFY(keys(HelpReport()).isEmpty());
    }

    void whatIsTakenOutIsGoneAndNamed()
    {
        const HelpReport sent = laptop().without({ QStringLiteral("chips"), QStringLiteral("memory") });
        const QJsonObject body = sent.json();
        for (const char* gone : { "chips", "used", "given", "memory" })
            QVERIFY(!body.contains(QLatin1String(gone)));
        QCOMPARE(sent.leftOut.size(), 4);
        const QList<HelpLine> lines = helpLines(sent, nameOf);
        QVERIFY(std::none_of(lines.cbegin(), lines.cend(), [](const HelpLine& line) { return line.group == QLatin1String("chips") || line.group == QLatin1String("memory"); }));
        QCOMPARE(HelpReport::read(body), sent);
    }

    void nothingButTheFieldsGetsThrough()
    {
        QJsonObject body = laptop().json();
        body.insert(QStringLiteral("processor"), QStringLiteral("C:\\Users\\Mia\\secret"));
        body.insert(QStringLiteral("minecraft"), QStringLiteral("../../x"));
        body.insert(QStringLiteral("more"), QJsonArray{ QStringLiteral("m:AANobbMI"), QStringLiteral("https://example.com") });
        body.insert(QStringLiteral("given"), 99999999);
        const HelpReport one = HelpReport::read(body);
        QVERIFY(!one.processor.contains(QLatin1Char('\\')) && !one.processor.contains(QLatin1Char(':')));
        QVERIFY(one.minecraft.isEmpty());
        QCOMPARE(one.more, QStringList{ QStringLiteral("m:AANobbMI") });
        QCOMPARE(one.given, 0);
        const QJsonArray fixes{ QJsonObject{ { "do", "run" }, { "to", "x" } }, QJsonObject{ { "do", "memory" }, { "to", 4 } }, QJsonObject{ { "do", "pack" } } };
        QCOMPARE(HelpFix::read(fixes), QList<HelpFix>{ HelpFix({ QStringLiteral("pack"), {} }) });
    }

    void theGameSaysWhichChip()
    {
        QCOMPARE(chipNamedIn(QStringLiteral("[12:00:01] [main/INFO]: OpenGL Renderer: NVIDIA GeForce RTX 3080/PCIe/SSE2\n")), QStringLiteral("NVIDIA GeForce RTX 3080"));
        QCOMPARE(chipNamedIn(QStringLiteral("\tBackend API: Intel(R) UHD Graphics 620 GL version 3.2.0 - Build 31.0, Intel\n")), QStringLiteral("Intel(R) UHD Graphics 620"));
        QVERIFY(chipNamedIn(QStringLiteral("nothing")).isEmpty());
        QCOMPARE(chipKind(QStringLiteral("AMD Radeon RX 6700 XT")), Chip::Discrete);
        QCOMPARE(chipKind(QStringLiteral("AMD Radeon(TM) Graphics")), Chip::Integrated);
        QCOMPARE(chipKind(QStringLiteral("Something 9000")), Chip::Unknown);
    }

    void theGamesSettings()
    {
        HelpReport one;
        readGameOptions(QStringLiteral("version:3955\nrenderDistance:16\nsimulationDistance:12\nmaxFps:260\nenableVsync:false\n"), &one);
        QCOMPARE(one.render, 16);
        QCOMPARE(one.simulation, 12);
        QCOMPARE(one.frames, 0);
        QVERIFY(one.settings && !one.vsync);
    }
};

QTEST_GUILESS_MAIN(HelpReportTest)

#include "HelpReport_test.moc"
