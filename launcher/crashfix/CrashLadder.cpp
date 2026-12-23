// SPDX-License-Identifier: GPL-3.0-only
#include "CrashLadder.h"

#include <QRegularExpression>

#include <algorithm>

namespace CrashLadder {

QStringList order(const Facts& f)
{
    QStringList out;
    // A search the player already started comes first: it is their own way, half walked.
    if (f.searchPaused)
        out.append(QStringLiteral("resume"));

    // When the log says plainly what is wrong, the fix for that is the way; nothing about mods helps.
    if ((f.kind == QLatin1String("memory") || f.kind == QLatin1String("nativeMemory")) && f.memoryCanChange)
        out.append(QStringLiteral("memory"));
    if (f.kind == QLatin1String("java"))
        out.append(f.javaHere ? QStringLiteral("java") : QStringLiteral("getJava"));
    if (f.canMendAll)
        out.append(QStringLiteral("getAll"));
    if (f.kind == QLatin1String("dependency") && !f.canMendAll) {
        if (f.dependencyMissing)
            out.append(QStringLiteral("getDependency"));
        else if (f.dependencyUpdateFits)
            out.append(QStringLiteral("updateDependency"));
    }

    // Rules Portal itself out with one start, before anybody touches their mods.
    if (f.boostOn && f.boostIsNew)
        out.append(QStringLiteral("noBoost"));

    // Taking back the one update the crash began after changes the least.
    if (f.canUndoUpdate)
        out.append(QStringLiteral("undo"));
    const bool aboutMods = f.kind != QLatin1String("memory") && f.kind != QLatin1String("nativeMemory") && f.kind != QLatin1String("java") &&
                           f.kind != QLatin1String("driver");
    if (aboutMods && f.suspectIsFile) {
        // A newer version keeps the mod; asking whether there is one costs nothing.
        if (f.suspectUpdateKnown && f.kind != QLatin1String("dependency"))
            out.append(QStringLiteral("update"));
        else if (f.suspectCanLook && f.kind != QLatin1String("dependency"))
            out.append(QStringLiteral("look"));
    }
    // Then the whole set that last worked, which keeps every mod.
    if (f.canGoBack)
        out.append(QStringLiteral("goBack"));
    // Playing without the suspect: a world may miss what it added, so it comes after the ways that keep it.
    if (aboutMods && f.suspectIsFile && f.suspectEnabled)
        out.append(QStringLiteral("fix"));
    // Finding the mod by switching halves off, when nothing better is known or as the last resort.
    if (aboutMods && f.kind != QLatin1String("duplicate") && f.modsOn >= 2 && !f.searchPaused)
        out.append(QStringLiteral("hunt"));
    if (f.boostOn && !f.boostIsNew)
        out.append(QStringLiteral("noBoost"));
    // A member can fix it for now; the owner fixes it for everybody, so the note sits right after the first way.
    if (f.member)
        out.insert(std::min<qsizetype>(1, out.size()), QStringLiteral("note"));
    return out;
}

QStringList arrange(const QStringList& order, const QStringList& inVain, const QString& cure)
{
    QStringList out;
    QStringList last;
    for (const QString& key : order)
        (inVain.contains(key) ? last : out).append(key);
    // What the player began themselves stays in front of what helped another time.
    if (!cure.isEmpty() && out.removeOne(cure))
        out.insert(out.startsWith(QStringLiteral("resume")) ? 1 : 0, cure);
    return out + last;
}

namespace {

int snap(double mb)
{
    return static_cast<int>(mb / 512.0 + 0.5) * 512;
}

}  // namespace

int raisedMemory(int currentMb, int recommendedMb, int ceilingMb)
{
    const int wanted = std::min(ceilingMb, snap(std::max(currentMb + 2048, recommendedMb)));
    return wanted > currentMb ? wanted : 0;
}

int loweredMemory(int currentMb, int recommendedMb)
{
    const int wanted = snap(recommendedMb);
    return wanted > 0 && wanted < currentMb ? wanted : 0;
}

int javaMajorOf(const QString& releaseText)
{
    static const QRegularExpression versionRe(QStringLiteral("JAVA_VERSION=\"?([0-9][0-9._+a-zA-Z-]*)"));
    const auto match = versionRe.match(releaseText);
    if (!match.hasMatch())
        return 0;
    const QStringList parts = match.captured(1).split(QRegularExpression(QStringLiteral("[._+-]")));
    const int first = parts.value(0).toInt();
    // Java 8 and older call themselves 1.8.
    return first == 1 ? parts.value(1).toInt() : first;
}

QString bundledIn(const QString& suspect, const QStringList& installedIds)
{
    const QString wanted = suspect.toLower();
    QString found;
    for (const QString& id : installedIds) {
        const QString own = id.toLower();
        if (own.size() < 3 || own == wanted || !wanted.startsWith(own))
            continue;
        const QChar next = wanted.at(own.size());
        if (next != QLatin1Char('_') && next != QLatin1Char('-'))
            continue;
        // When two fit ("create" and "create_sa" for "create_sa_compat") the longer one is the nearer owner.
        if (own.size() > found.size())
            found = id;
    }
    return found;
}

}  // namespace CrashLadder
