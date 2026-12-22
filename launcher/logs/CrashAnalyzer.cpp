// SPDX-License-Identifier: GPL-3.0-only
#include "CrashAnalyzer.h"
#include "SystemWords.h"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace CrashAnalyzer {

namespace {

/** Map a JVM class-file major version to the Java release that produces it. */
int javaVersionForClassFile(int classFileMajor)
{
    // Class file 45 = Java 1.1; the offset has been stable ever since.
    return classFileMajor - 44;
}

void addCulprit(Finding& finding, const QString& raw)
{
    const QString id = raw.trimmed();
    // Ignore obvious non-mod ids the regexes can catch.
    static const QSet<QString> ignored = { "minecraft", "java", "fabricloader", "fabric", "forge", "neoforge", "quilt_loader" };
    if (id.isEmpty() || ignored.contains(id.toLower()))
        return;
    if (!finding.culprits.contains(id))
        finding.culprits.append(id);
}

// "[4.2.1,)" or "[4.2.1,5)" says the lowest version that would do; "*" and "[MISSING]" say nothing.
QString lowestOf(const QString& range)
{
    static const QRegularExpression lowest(QStringLiteral("^[\\[(]\\s*([^,\\])]+)\\s*,"));
    const auto match = lowest.match(range.trimmed());
    return match.hasMatch() ? match.captured(1).trimmed() : QString();
}

// Loader and library ids that show up in stack frames without being anybody's mod.
bool isPlatform(const QString& id)
{
    static const QSet<QString> platform = { "minecraft", "neoforge", "forge", "fml_loader", "fmlcore", "javafmllanguage", "lowcodelanguage",
                                            "mclanguage", "fml", "java.base", "jdk.internal", "fabricloader", "quilt_loader", "mixinextras" };
    return platform.contains(id.toLower());
}

}  // namespace

QList<Finding> analyzeFatalError(const QString& text)
{
    QList<Finding> findings;
    if (text.isEmpty())
        return findings;
    if (text.contains(QLatin1String("insufficient memory for the Java Runtime")) || text.contains(QLatin1String("Native memory allocation")) ||
        text.contains(QLatin1String("Out of Memory Error"))) {
        Finding f;
        f.kind = QStringLiteral("nativeMemory");
        f.title = (OnWindows ? QObject::tr("Windows ran out of memory to give Java") : QObject::tr("The computer ran out of memory to give Java"));
        f.explanation = QObject::tr(
            "Java asked the system for memory of its own and did not get it. That happens when the game is told it may take most of "
            "the PC's memory, so nothing is left over for Java itself.");
        f.suggestion = QObject::tr("Give the game less memory, or close other programs before you play.");
        findings.append(f);
        return findings;
    }
    static const QRegularExpression frame(QStringLiteral("Problematic frame:\\s*\\n#\\s*[CVJj]\\s+\\[([^\\]+]+)"));
    const auto match = frame.match(text);
    const QString library = match.hasMatch() ? match.captured(1).trimmed().toLower() : QString();
    QString maker;
    if (library.startsWith(QLatin1String("atio")) || library.startsWith(QLatin1String("atig")) || library.startsWith(QLatin1String("amdxx")))
        maker = QStringLiteral("AMD");
    else if (library.startsWith(QLatin1String("nvoglv")) || library.startsWith(QLatin1String("nvd3d")))
        maker = QStringLiteral("NVIDIA");
    else if (library.startsWith(QLatin1String("ig")) && library.contains(QLatin1String("icd")))
        maker = QStringLiteral("Intel");
    if (!maker.isEmpty() || library.startsWith(QLatin1String("lwjgl")) || library.startsWith(QLatin1String("glfw")) ||
        library.startsWith(QLatin1String("opengl32"))) {
        Finding f;
        f.kind = QStringLiteral("driver");
        f.driverMaker = maker;
        f.title = maker.isEmpty() ? QObject::tr("The graphics driver crashed the game") : QObject::tr("The %1 graphics driver crashed the game").arg(maker);
        f.explanation = QObject::tr("Java itself stopped inside %1, which belongs to the graphics driver. No mod setting changes that.").arg(match.captured(1).trimmed());
        f.suggestion = maker.isEmpty() ? QObject::tr("Update the graphics driver from the maker's site, then restart the PC.")
                                       : QObject::tr("Update the driver from %1's site, then restart the PC.").arg(maker);
        findings.append(f);
        return findings;
    }
    Finding f;
    f.kind = QStringLiteral("exception");
    f.title = QObject::tr("Java itself stopped");
    f.explanation = library.isEmpty() ? QObject::tr("The Java the game runs on hit a fatal error and closed without a crash report.")
                                      : QObject::tr("The Java the game runs on hit a fatal error inside %1 and closed without a crash report.").arg(match.captured(1).trimmed());
    f.suggestion = QObject::tr("Try another Java for this instance, or find the mod that sets it off.");
    findings.append(f);
    return findings;
}

bool endsInError(const QString& logText)
{
    // Only the end counts: an error early in a run that then went on to close cleanly is not a crash.
    const QString tail = logText.right(6000);
    const qsizetype stopped = std::max(tail.lastIndexOf(QLatin1String("Stopping!")), tail.lastIndexOf(QLatin1String("Stopping the server")));
    qsizetype error = tail.lastIndexOf(QLatin1String("Exception in thread \"main\""));
    error = std::max(error, tail.lastIndexOf(QLatin1String("/FATAL]")));
    error = std::max(error, tail.lastIndexOf(QLatin1String("Reported exception thrown!")));
    error = std::max(error, tail.lastIndexOf(QLatin1String("Encountered an unexpected exception")));
    return error >= 0 && error > stopped;
}

QList<Finding> analyze(const QString& logText)
{
    QList<Finding> findings;

    // --- Out of memory -----------------------------------------------------
    if (logText.contains(QLatin1String("java.lang.OutOfMemoryError"))) {
        Finding f;
        f.kind = QStringLiteral("memory");
        f.title = QObject::tr("The game ran out of memory");
        f.explanation = QObject::tr(
            "Java hit its memory limit and the game could not continue. Big modpacks and high render distances need "
            "more memory than the default.");
        f.suggestion = QObject::tr(
            "Raise the maximum memory in Settings > Java > Memory (or this instance's Settings > Java). 6-8 GB is a "
            "good range for large packs; avoid giving Java more than half your RAM.");
        findings.append(f);
    }

    // --- Java 8 era loaders on a newer Java ---------------------------------
    if (logText.contains(QLatin1String("cannot be cast to class java.net.URLClassLoader")) ||
        logText.contains(QLatin1String("cannot be cast to java.net.URLClassLoader"))) {
        Finding f;
        f.kind = QStringLiteral("java");
        f.javaNeeded = 8;
        f.title = QObject::tr("This pack needs Java 8");
        f.explanation = QObject::tr("Its loader was written for Java 8 and cannot start on a newer Java, which is what this instance used.");
        f.suggestion = QObject::tr("Run this instance on Java 8.");
        findings.append(f);
    }

    // --- Wrong Java version ------------------------------------------------
    {
        static const QRegularExpression classFileRe(
            QStringLiteral("class file version (\\d+)\\.0"));
        const auto match = classFileRe.match(logText);
        if (match.hasMatch() || logText.contains(QLatin1String("UnsupportedClassVersionError"))) {
            Finding f;
            f.kind = QStringLiteral("java");
            f.title = QObject::tr("This pack needs a newer Java than it was launched with");
            if (match.hasMatch()) {
                const int needed = javaVersionForClassFile(match.captured(1).toInt());
                f.javaNeeded = needed;
                f.explanation =
                    QObject::tr("Something in this instance was built for Java %1, but the instance launched with an "
                                "older Java, so the game refused to start.")
                        .arg(needed);
                f.suggestion = QObject::tr(
                    "Install Java %1 (Settings > Java > Management > Download) and select it for this instance, or "
                    "turn auto-detection back on so the launcher picks the right one.")
                                   .arg(needed);
            } else {
                f.explanation = QObject::tr(
                    "Something in this instance was built for a newer Java than the one it launched with, so the game "
                    "refused to start.");
                f.suggestion = QObject::tr(
                    "Install a newer Java (Settings > Java > Management > Download) and select it for this instance.");
            }
            findings.append(f);
        }
    }

    // --- Mixin failures ----------------------------------------------------
    {
        static const QRegularExpression mixinFromModRe(
            QStringLiteral("[Mm]ixin (?:apply|transformation)[^\\n]{0,200}?(?:for|from) mod ([A-Za-z0-9_\\-]+)"));
        static const QRegularExpression mixinConfigRe(
            QStringLiteral("(?:MixinApplyError|MixinTransformerError|InvalidMixinException)[^\\n]{0,300}?([A-Za-z0-9_\\-]+)\\.mixins?\\.json"));
        Finding f;
        f.kind = QStringLiteral("mixin");
        auto it = mixinFromModRe.globalMatch(logText);
        while (it.hasNext())
            addCulprit(f, it.next().captured(1));
        auto configIt = mixinConfigRe.globalMatch(logText);
        while (configIt.hasNext())
            addCulprit(f, configIt.next().captured(1));
        if (!f.culprits.isEmpty() || logText.contains(QLatin1String("MixinApplyError")) ||
            logText.contains(QLatin1String("MixinTransformerError"))) {
            f.title = f.culprits.isEmpty()
                          ? QObject::tr("A mod's mixin failed to apply")
                          : QObject::tr("A mixin from %1 failed to apply").arg(f.culprits.first());
            f.explanation = QObject::tr(
                "A mod tried to patch the game's code and the patch no longer fits, which usually means the mod is "
                "incompatible with your Minecraft version or with another installed mod.");
            f.suggestion = f.culprits.isEmpty()
                               ? QObject::tr("Update your mods, then disable recently added ones until the crash stops.")
                               : QObject::tr("Update %1 first; if there is no update, disable it and try again.")
                                     .arg(f.culprits.first());
            findings.append(f);
        }
    }

    // --- Missing dependencies (Fabric/Quilt) --------------------------------
    {
        // "Mod 'Iris Shaders' (iris) 1.8.8 requires version 0.6.13 or later of mod 'Sodium' (sodium), but only the wrong
        // version is present: 0.6.0!" and "... requires any version of mod 'Fabric API' (fabric-api), which is missing!"
        static const QRegularExpression fabricDepRe(QStringLiteral(
            "[Mm]od '([^']{1,80})' \\(([a-z0-9_\\-]+)\\)[^\\n]{0,120}requires ([^\\n]{0,120}?)of (?:mod )?'([^']{1,80})' \\(([a-z0-9_\\-]+)\\)([^\\n]{0,160})"));
        static const QRegularExpression atLeastRe(QStringLiteral("version ([^\\s,]+) or later"));
        static const QRegularExpression presentRe(QStringLiteral("wrong version is present: ([^\\s!]+)"));
        Finding f;
        f.kind = QStringLiteral("dependency");
        QStringList missing;
        auto it = fabricDepRe.globalMatch(logText);
        while (it.hasNext()) {
            const auto match = it.next();
            addCulprit(f, match.captured(2));
            if (!missing.contains(match.captured(4)))
                missing.append(match.captured(4));
            Requirement need;
            need.requesterName = match.captured(1);
            need.requesterId = match.captured(2);
            need.name = match.captured(4);
            need.id = match.captured(5);
            need.minimum = atLeastRe.match(match.captured(3)).captured(1);
            need.present = presentRe.match(match.captured(6)).captured(1);
            const bool seen = std::any_of(f.requirements.begin(), f.requirements.end(),
                                          [&need](const Requirement& r) { return r.id == need.id && r.requesterId == need.requesterId; });
            if (!seen)
                f.requirements.append(need);
        }
        if (!missing.isEmpty()) {
            f.title = QObject::tr("Missing or outdated required mods: %1").arg(missing.join(", "));
            f.explanation = QObject::tr(
                "A mod in this pack depends on other mods (or newer versions of them) that are not installed, so the "
                "loader stopped before the game could start.");
            f.suggestion = QObject::tr("Install or update the listed mods; the log's full text names the versions needed.");
            findings.append(f);
        } else if (logText.contains(QLatin1String("Unmet dependency listing")) ||
                   logText.contains(QLatin1String("DependencyResolutionException"))) {
            f.title = QObject::tr("Some mods are missing required dependencies");
            f.explanation = QObject::tr(
                "The mod loader refused to start because one or more mods need other mods that are not installed.");
            f.suggestion = QObject::tr("Scroll the log for the words \"requires\" or \"depends\" to see which ones.");
            findings.append(f);
        }
    }

    // --- Missing dependencies (Forge/NeoForge) ------------------------------
    if (logText.contains(QLatin1String("Missing or unsupported mandatory dependencies")) ||
        logText.contains(QLatin1String("Missing mandatory dependencies"))) {
        Finding f;
        f.kind = QStringLiteral("dependency");
        static const QRegularExpression forgeDepRe(QStringLiteral(
            "Mod ID: '([a-z0-9_\\-]+)'[^\\n]{0,120}Requested by: '([a-z0-9_\\-]+)'(?:[^\\n]{0,40}Expected range: '([^']*)')?(?:[^\\n]{0,40}Actual version: '([^']*)')?"));
        QStringList missing;
        auto it = forgeDepRe.globalMatch(logText);
        while (it.hasNext()) {
            const auto match = it.next();
            if (!missing.contains(match.captured(1)))
                missing.append(match.captured(1));
            addCulprit(f, match.captured(2));
            Requirement need;
            need.id = match.captured(1);
            need.name = match.captured(1);
            need.requesterId = match.captured(2);
            need.requesterName = match.captured(2);
            need.minimum = lowestOf(match.captured(3));
            const QString actual = match.captured(4).trimmed();
            need.present = actual.isEmpty() || actual.contains(QLatin1String("MISSING"), Qt::CaseInsensitive) ? QString() : actual;
            f.requirements.append(need);
        }
        f.title = missing.isEmpty() ? QObject::tr("Some mods are missing required dependencies")
                                    : QObject::tr("Missing required mods: %1").arg(missing.join(", "));
        f.explanation =
            QObject::tr("Forge stopped loading because one or more mods need other mods that are not installed.");
        f.suggestion = QObject::tr("Install the missing mods (or remove the mods that require them).");
        findings.append(f);
    }

    // --- Duplicate mods -----------------------------------------------------
    {
        static const QRegularExpression duplicateRe(
            QStringLiteral("[Dd]uplicate mods? (?:found[:\\s]*)?['\"]?([a-z0-9_\\-]+)"));
        if (logText.contains(QLatin1String("DuplicateModsFoundException")) ||
            logText.contains(QLatin1String("duplicate mod")) || logText.contains(QLatin1String("Duplicate mod"))) {
            Finding f;
            f.kind = QStringLiteral("duplicate");
            auto it = duplicateRe.globalMatch(logText);
            while (it.hasNext())
                addCulprit(f, it.next().captured(1));
            f.title = QObject::tr("The same mod is installed twice");
            f.explanation = QObject::tr(
                "Two copies of one mod (usually an old version next to a new one) are in the mods folder, and the "
                "loader refuses to pick one.");
            f.suggestion =
                QObject::tr("Use Find Duplicates on the Mods page to clean this up in one click.");
            findings.append(f);
        }
    }

    // --- Graphics driver / display init -------------------------------------
    if (logText.contains(QLatin1String("Pixel format not accelerated")) ||
        logText.contains(QLatin1String("WGL: The driver does not appear to support OpenGL")) ||
        logText.contains(QLatin1String("Failed to create display")) ||
        logText.contains(QLatin1String("GLFW error 65542"))) {
        Finding f;
        f.kind = QStringLiteral("driver");
        f.title = QObject::tr("Your graphics driver could not start the game");
        f.explanation = OnWindows ? QObject::tr(
            "The game could not create an OpenGL window. That is the graphics driver, not a mod, and it often "
            "appears after a Windows update replaces the GPU driver with a generic one.")
                                  : QObject::tr("The game could not create an OpenGL window. That is the graphics driver, not a mod.");
        f.suggestion = OnWindows ? QObject::tr(
            "Update your graphics driver from the GPU maker's site (NVIDIA/AMD/Intel), then reboot. On laptops, also "
            "make sure Java runs on the dedicated GPU in Windows graphics settings.")
                                 : QObject::tr("Install your system's updates, which bring the graphics driver, then restart the computer.");
        findings.append(f);
    }

    // --- NoSuchMethod / NoClassDef (generic version mismatch) ---------------
    {
        static const QRegularExpression missingRefRe(
            QStringLiteral("java\\.lang\\.(?:NoSuchMethodError|NoClassDefFoundError|NoSuchFieldError): ([\\w.$/]+)"));
        const auto match = missingRefRe.match(logText);
        if (match.hasMatch()) {
            Finding f;
            f.kind = QStringLiteral("mismatch");
            f.title = QObject::tr("Two mods (or a mod and the game) do not fit together");
            f.explanation = QObject::tr(
                "A mod called code that does not exist in this setup (%1). That almost always means one mod was built "
                "against a different version of another mod, of the loader, or of Minecraft.")
                                .arg(match.captured(1));
            f.suggestion = QObject::tr(
                "Update all mods to versions for this exact Minecraft and loader version. If it started after adding "
                "or updating one mod, put that one back.");
            findings.append(f);
        }
    }

    // --- A mod that failed while the loader built it (Forge/NeoForge) --------
    {
        static const QRegularExpression failedRe(QStringLiteral("Failed to create mod instance\\. ModID: ([a-z0-9_\\-]+)"));
        const auto match = failedRe.match(logText);
        if (match.hasMatch() && !isPlatform(match.captured(1))) {
            Finding f;
            f.kind = QStringLiteral("mixin");
            addCulprit(f, match.captured(1));
            f.title = QObject::tr("%1 failed while the game loaded it").arg(match.captured(1));
            f.explanation = QObject::tr("The loader could not start this mod, so it stopped the game before the title screen.");
            f.suggestion = QObject::tr("Update %1 first; if there is no update, try without it.").arg(match.captured(1));
            findings.append(f);
        }
    }

    // --- Where it happened, when nothing above named a mod -------------------
    const bool named = std::any_of(findings.begin(), findings.end(), [](const Finding& f) { return !f.culprits.isEmpty(); });
    if (!named) {
        // Forge 1.19 and later write who it suspects; the line is the mod's own name and id.
        static const QRegularExpression suspectedRe(QStringLiteral("Suspected Mods?:\\s*\\n?\\s*([^\\n(]{1,80}?) \\(([a-z0-9_\\-]+)\\)"));
        // NeoForge frames carry the mod and its jar: "at TRANSFORMER/supplementaries@4.5.20/net.meh... ~[supplementaries-....jar%23412!/".
        static const QRegularExpression frameRe(QStringLiteral("\\tat TRANSFORMER/([a-z0-9_\\-]+)@[^/\\s]+/[^\\n]*?~\\[([^\\]%!]+\\.jar)"));
        Finding f;
        f.kind = QStringLiteral("inside");
        f.namedCause = false;
        const auto suspected = suspectedRe.match(logText);
        if (suspected.hasMatch() && !isPlatform(suspected.captured(2))) {
            addCulprit(f, suspected.captured(2));
            f.namedCause = true;
        } else {
            // Only the first trace counts: what comes later is usually the same crash told again.
            const qsizetype first = logText.indexOf(QLatin1String("\tat "));
            const QString trace = first < 0 ? QString() : logText.mid(first, 40000);
            auto it = frameRe.globalMatch(trace);
            while (it.hasNext()) {
                const auto match = it.next();
                if (isPlatform(match.captured(1)))
                    continue;
                addCulprit(f, match.captured(1));
                f.culpritFile = match.captured(2).trimmed();
                break;
            }
        }
        if (!f.culprits.isEmpty()) {
            f.title = f.namedCause ? QObject::tr("Minecraft names %1 as the cause").arg(f.culprits.first())
                                   : QObject::tr("The crash happened inside %1").arg(f.culprits.first());
            f.explanation = f.namedCause ? QObject::tr("The crash report lists it as the suspect.")
                                         : QObject::tr("It is the first mod in the error's trail, which is where the trouble showed, not always where it began.");
            f.suggestion = QObject::tr("Update %1 if there is a newer version; if not, try without it.").arg(f.culprits.first());
            findings.append(f);
        }
    }

    // --- Ended in an error without a report ---------------------------------
    if (findings.isEmpty() && endsInError(logText)) {
        static const QRegularExpression exceptionRe(QStringLiteral("(?:Exception in thread \"main\" |Caused by: )?([a-zA-Z_$][\\w.$]*(?:Exception|Error)(?::[^\\n]{0,160})?)"));
        const qsizetype at = std::max(logText.lastIndexOf(QLatin1String("Exception in thread \"main\"")), logText.lastIndexOf(QLatin1String("Reported exception thrown!")));
        const auto match = exceptionRe.match(logText, std::max<qsizetype>(0, at));
        Finding f;
        f.kind = QStringLiteral("exception");
        f.title = QObject::tr("The game stopped with an error before it could write a crash report");
        f.explanation = match.hasMatch() ? QObject::tr("The last thing it said was: %1").arg(match.captured(1).trimmed())
                                         : QObject::tr("The log ends in an error and nothing after it.");
        f.suggestion = QObject::tr("Nothing in the log names a mod, so the way to find one is to switch mods off until it stops.");
        findings.append(f);
    }

    return findings;
}

}  // namespace CrashAnalyzer
