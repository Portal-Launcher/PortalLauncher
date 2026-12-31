// SPDX-License-Identifier: GPL-3.0-only
#include "CrashPost.h"

#include <algorithm>

#include "crashfix/RunStage.h"

namespace CrashPost {

namespace {

// More than this is no longer read.
constexpr qsizetype kLines = 12;

QString listOf(const QStringList& all)
{
    const QString said = all.mid(0, kLines).join(QStringLiteral(", "));
    return all.size() > kLines ? Words::tr("%1 and %2 more").arg(said).arg(all.size() - kLines) : said;
}

}  // namespace

QString write(const Facts& facts)
{
    QStringList out;
    const QString title = facts.stage >= RunStage::World   ? Words::tr("%1 crashes while playing")
                          : facts.stage >= RunStage::Title ? Words::tr("%1 crashes")
                                                           : Words::tr("%1 crashes while starting");
    out.append(QStringLiteral("**%1**").arg(title.arg(facts.name)));
    if (!facts.what.isEmpty())
        out.append(facts.what);
    out.append(QString());
    const auto add = [&out](const QString& name, const QString& value) {
        if (!value.isEmpty())
            out.append(QStringLiteral("- %1: %2").arg(name, value));
    };
    if (facts.seconds >= 0)
        add(Words::tr("After"), facts.seconds < 90 ? Words::tr("%1 seconds").arg(facts.seconds) : Words::tr("%1 min").arg((facts.seconds + 30) / 60));
    if (!facts.mod.isEmpty()) {
        const QString mod = facts.modVersion.isEmpty() ? facts.mod : facts.mod + QLatin1Char(' ') + facts.modVersion;
        add(facts.sure ? Words::tr("Mod") : Words::tr("It leads to, not certain"), mod);
    }
    add(QStringLiteral("Minecraft"), facts.loader.isEmpty() ? facts.minecraft : facts.minecraft + QStringLiteral(", ") + facts.loader);
    if (facts.mods > 0)
        add(Words::tr("Mods"), QString::number(facts.mods));
    add(QStringLiteral("Java"), facts.java);
    if (facts.memoryMb > 0)
        add(Words::tr("Memory for the game"), facts.memoryMb % 1024 == 0 ? Words::tr("%1 GB").arg(facts.memoryMb / 1024) : Words::tr("%1 MB").arg(facts.memoryMb));
    add(Words::tr("Launcher"), facts.portal);
    add(Words::tr("System"), facts.system);
    add(Words::tr("Changed since it last worked"), listOf(facts.changed));
    add(Words::tr("Tried"), listOf(facts.tried));
    // On its own at the end, so both a chat and an issue page make a link of it.
    if (!facts.link.isEmpty())
        out << QString() << Words::tr("Log: %1").arg(facts.link);
    return out.join(QLatin1Char('\n'));
}

}  // namespace CrashPost
