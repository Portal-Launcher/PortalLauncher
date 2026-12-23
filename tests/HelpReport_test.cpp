// SPDX-License-Identifier: GPL-3.0-only
#include <QJsonArray>
#include <QTest>

#include <algorithm>
#include <optional>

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

    // Everything a report can hold, each with something in it.
    static HelpReport full()
    {
        HelpReport one = played(48, 40, 33, 1800);
        one.java = 21;
        one.version = 8;
        one.newest = 9;
        one.more = QStringList{ QStringLiteral("m:AAAAAAA1"), QStringLiteral("m:AAAAAAA2"), QStringLiteral("m:AAAAAAA3"), QStringLiteral("m:AAAAAAA4"), QStringLiteral("m:AAAAAAA5"), QStringLiteral("m:AAAAAAA6") };
        one.less = QStringList{ QStringLiteral("m:BBBBBBB1") };
        one.off = QStringList{ QStringLiteral("m:CCCCCCC1") };
        one.apart = QStringList{ QStringLiteral("m:DDDDDDD1") };
        one.compared = true;
        one.others = 2;
        one.mods = 143;
        one.processor = QStringLiteral("AMD Ryzen 7 5800X");
        one.threads = 16;
        one.used = one.chips.constLast();
        one.render = 16;
        one.simulation = 12;
        one.frames = 144;
        one.vsync = true;
        one.shader = true;
        one.start = 95;
        one.ended = QStringLiteral("mods");
        one.suspects = QStringList{ QStringLiteral("m:EEEEEEE1") };
        one.otherSuspects = 1;
        return one;
    }

    void whatIsSentIsWhatIsShown()
    {
        const NameOf plain = [](const QString& project) { return project; };
        const auto text = [&](const HelpReport& one) {
            QStringList out;
            for (const HelpLine& line : helpLines(one, plain))
                out.append(line.group + QLatin1Char(' ') + line.text);
            return out;
        };
        const HelpReport all = full();
        const QJsonObject body = all.json();
        QCOMPARE(HelpReport::read(body), all);
        // Every field a report has is in this one: a new one has to be added here, and to a line.
        QCOMPARE(body.size(), 34);
        const QStringList shown = text(all);
        // Six added mods are six names, not four "and more".
        for (const QString& project : all.more)
            QVERIFY2(shown.join(QLatin1Char('\n')).contains(project), qPrintable(project));
        QStringList groups;
        for (const HelpLine& line : helpLines(all, plain))
            groups.append(line.group);
        for (const QString& key : body.keys()) {
            // Another value in any one field reads differently.
            QJsonObject other = body;
            const QJsonValue was = body.value(key);
            if (key == QLatin1String("minecraft"))
                other.insert(key, QStringLiteral("1.20.1"));
            else if (key == QLatin1String("loader"))
                other.insert(key, QStringLiteral("forge"));
            else if (key == QLatin1String("loaderVersion"))
                other.insert(key, QStringLiteral("0.17.2"));
            else if (key == QLatin1String("ended"))
                other.insert(key, QStringLiteral("graphics"));
            else if (was.isBool())
                other.insert(key, !was.toBool());
            else if (was.isDouble())
                other.insert(key, key == QLatin1String("newest") || key == QLatin1String("version") ? was.toInt() + 3 : key == QLatin1String("collecting") ? 5 : was.toInt() * 2 % 100000);
            else if (was.isString())
                other.insert(key, QStringLiteral("Something else"));
            else if (key == QLatin1String("chips"))
                other.insert(key, QJsonArray{ QStringLiteral("Something else") });
            else
                other.insert(key, QJsonArray{ QStringLiteral("m:ZZZZZZZ9") });
            const HelpReport changed = HelpReport::read(other);
            QVERIFY2(!(changed == all), qPrintable(key));
            QVERIFY2(text(changed) != shown, qPrintable(key));
            // And it goes with one of the lines that can be taken out.
            QVERIFY2(std::any_of(groups.cbegin(), groups.cend(), [&](const QString& group) { return !all.without({ group }).json().contains(key); }), qPrintable(key));
        }
        // With every line taken out nothing is left but the word that something was.
        QCOMPARE(all.without(groups).json().keys(), QStringList{ QStringLiteral("left") });
        QVERIFY(helpLines(all.without(groups), plain).isEmpty());
    }

    void aLimitOfOnesOwnIsNoTrouble()
    {
        HelpReport held = played(30, 0, 0, 0);
        held.frames = 30;
        QVERIFY(runsWell(held));
        const HelpReport quick = played(144, 0, 0, 0);
        QVERIFY(helpCauses(held, {}, nameOf, { quick }).isEmpty());
        held.frames = 0;
        QCOMPARE(helpCauses(held, {}, nameOf, { quick }).constFirst().key, QStringLiteral("slow"));
    }

    void whatTheGameSaidItselfComesFirst()
    {
        HelpReport one = laptop();
        one.used.clear();
        one.version = 7;
        one.ended = QStringLiteral("crash");
        const auto old = [](const HelpReport& report) {
            const QList<HelpCause> causes = helpCauses(report, {}, nameOf);
            const auto it = std::find_if(causes.cbegin(), causes.cend(), [](const HelpCause& cause) { return cause.key == QLatin1String("old"); });
            return it == causes.cend() ? std::nullopt : std::optional(it->sure);
        };
        QCOMPARE(old(one), std::optional(HelpCause::Sure::Likely));
        for (const char* own : { "memory", "system", "java", "graphics" }) {
            one.ended = QString::fromLatin1(own);
            QCOMPARE(old(one), std::optional(HelpCause::Sure::Maybe));
        }
    }

    void onlyThoseWithNothingBesideThePackSaySo()
    {
        HelpReport one = laptop();
        one.used.clear();
        one.ended = QStringLiteral("crash");
        one.more = QStringList{ QStringLiteral("m:AANobbMI"), QStringLiteral("m:YL57xq9U") };
        const auto why = [&](const HelpReport& other) { return helpCauses(one, {}, nameOf, { other }).constFirst().why; };
        HelpReport plain = laptop();
        // Nobody looked at what is added there, so nothing is said about it.
        QVERIFY(!why(plain).contains(QLatin1String("only the pack")));
        plain.compared = true;
        QVERIFY(why(plain).contains(QLatin1String("only the pack")));
        HelpReport more = plain;
        more.more = QStringList{ QStringLiteral("m:P7dR8mSH") };
        QVERIFY(!why(more).contains(QLatin1String("only the pack")));
        // Whoever left that out is not spoken for.
        QVERIFY(!why(plain.without({ QStringLiteral("pack") })).contains(QLatin1String("only the pack")));
    }

    void theModACrashNamesIsFoundByWhatItCallsItself()
    {
        const auto mod = [](const char* file, const char* id, const char* name, const QStringList& inside = {}) {
            Runtime::ModFile out;
            out.fileName = QString::fromLatin1(file);
            Runtime::ModSays says;
            says.id = QString::fromLatin1(id);
            says.name = QString::fromLatin1(name);
            out.says.mods.insert(QStringLiteral("fabric.mod.json"), { says });
            QList<Runtime::ModSays> carried;
            for (const QString& one : inside) {
                Runtime::ModSays other;
                other.id = one;
                carried.append(other);
            }
            out.says.inside.insert(QStringLiteral("fabric.mod.json"), carried);
            return out;
        };
        const QStringList both{ QStringLiteral("shared-library") };
        const QList<Runtime::ModFile> mods{ mod("sodium-extra-0.6.jar", "sodium-extra", "Sodium Extra", both), mod("sodium-fabric-0.6.jar", "sodium", "Sodium", both), mod("better.jar", "create", "Create", { QStringLiteral("flywheel") }) };
        const auto found = [&](const char* named) { return suspectFiles({ QString::fromLatin1(named) }, mods); };
        // The one that starts with the same letters is another mod.
        QCOMPARE(found("sodium"), QStringList{ QStringLiteral("sodium-fabric-0.6.jar") });
        QCOMPARE(found("Create"), QStringList{ QStringLiteral("better.jar") });
        QCOMPARE(found("flywheel"), QStringList{ QStringLiteral("better.jar") });
        QCOMPARE(found("Sodium-Extra-0.6.jar"), QStringList{ QStringLiteral("sodium-extra-0.6.jar") });
        // It could have come from either, or from nowhere: then nobody is named.
        QVERIFY(found("shared-library").isEmpty());
        QVERIFY(found("sod").isEmpty());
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

    void theOwnerIsOnlyToldOfTheCrash()
    {
        HelpReport one = laptop();
        one.version = 14;
        one.newest = 14;
        one.ended = QStringLiteral("mods");
        one.suspects = { QStringLiteral("m:LNytGWDc") };
        const HelpReport told = one.crashOnly();
        QVERIFY(told.isCrashOnly());
        QVERIFY(!one.isCrashOnly());
        // Nothing of the PC is in it.
        QStringList fields = told.json().keys();
        fields.sort();
        QCOMPARE(fields, QStringList({ QStringLiteral("ended"), QStringLiteral("left"), QStringLiteral("newest"), QStringLiteral("suspects"), QStringLiteral("version") }));
        // It arrives as it was sent, and says nothing about what it leaves out.
        QCOMPARE(HelpReport::read(told.json()), told);
        const QList<HelpLine> lines = helpLines(told, [](const QString&) { return QStringLiteral("Create"); });
        QCOMPARE(lines.size(), 2);
        QCOMPARE(lines.at(0).text, QStringLiteral("The last game crashed over a mod. The report points at Create."));
        QCOMPARE(lines.at(1).text, QStringLiteral("Version 14 of the pack, the newest."));
        one.ended = QStringLiteral("fine");
        QVERIFY(!one.crashOnly().isCrashOnly());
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
