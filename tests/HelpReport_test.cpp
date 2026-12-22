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
