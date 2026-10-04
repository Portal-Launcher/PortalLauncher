// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/LoaderInjection.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QSet>
#include <QVersionNumber>

#include "minecraft/runtime/McVersion.h"

namespace Runtime {

namespace {

const QString& mavenGroup()
{
    static const QString s_group = QStringLiteral("portal");
    return s_group;
}

QString native(const QString& path)
{
    return QDir::toNativeSeparators(QDir::cleanPath(path));
}

// maven coordinates are separated by colons and live in file names, so keep to a safe alphabet
QString sanitized(const QString& text, bool keepCase)
{
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        const bool ok = c.isLetterOrNumber() && c.unicode() < 128;
        if (ok || c == QLatin1Char('.') || c == QLatin1Char('_') || c == QLatin1Char('-'))
            out.append(keepCase ? c : c.toLower());
        else
            out.append(QLatin1Char('-'));
    }
    return out.isEmpty() ? QStringLiteral("mod") : out;
}

QString artifactFor(const QString& slug)
{
    return sanitized(slug, false);
}

QString mavenRoot(const QString& layerDir)
{
    return QDir(layerDir).filePath(QStringLiteral("maven"));
}

QByteArray linesOf(const QStringList& lines)
{
    return (lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8();
}

bool versionBelow(const QString& text, int major, int minor)
{
    const QVersionNumber have = QVersionNumber::fromString(text.trimmed());
    if (have.isNull())
        return false;  // unknown: assume it is new enough, and the plan says so
    return QVersionNumber::compare(have, QVersionNumber(major, minor)) < 0;
}

QList<ModsFolderLink> linksFor(const QList<JarSlot>& jars)
{
    QList<ModsFolderLink> links;
    for (const JarSlot& jar : jars) {
        // the maven file name already carries slug and version, which keeps two versions apart
        links.append({ jar.path, LoaderInjection::linkPrefix() + QFileInfo(jar.path).fileName() });
    }
    return links;
}

void useMavenLayout(InjectionPlan& plan, const QString& layerDir, const QList<ChosenMod>& chosen)
{
    plan.status = InjectionStatus::Ready;
    plan.mechanism = QStringLiteral("fml-maven");
    QStringList coordinates;
    for (const ChosenMod& mod : chosen)
        coordinates.append(mavenGroup() + QLatin1Char(':') + artifactFor(mod.slug) + QLatin1Char(':') + sanitized(mod.versionId, true));
    const QString list = QDir(layerDir).filePath(QStringLiteral("portal-mods.list"));
    plan.files.append({ list, linesOf(coordinates) });
    // Direct jar paths are impossible on these generations; jars sit in a maven layout. The list file
    // form is used because a coordinate missing from it only warns, where --fml.mods would throw.
    plan.programArgs = { QStringLiteral("--fml.mavenRoots"), native(mavenRoot(layerDir)), QStringLiteral("--fml.modLists"), native(list) };
}

void useLinkedSubfolder(InjectionPlan& plan)
{
    plan.status = InjectionStatus::NeedsLinkedSubfolder;
    plan.mechanism = QStringLiteral("linked-subfolder");
    plan.jvmArgs.clear();
    plan.programArgs.clear();
    plan.files.clear();
}

}  // namespace

QString LoaderInjection::linkPrefix()
{
    return QStringLiteral("portal-managed--");
}

QString LoaderInjection::jarPath(const QString& layerDir, const QString& slug, const QString& versionId)
{
    const QString artifact = artifactFor(slug);
    const QString version = sanitized(versionId, true);
    return native(QDir(mavenRoot(layerDir)).filePath(QStringLiteral("%1/%2/%3/%2-%3.jar").arg(mavenGroup(), artifact, version)));
}

InjectionPlan LoaderInjection::plan(Loader loader,
                                    const QString& loaderVersion,
                                    const QString& minecraftVersion,
                                    const QList<ChosenMod>& chosen,
                                    const QString& layerDir)
{
    InjectionPlan plan;
    if (chosen.isEmpty()) {
        plan.status = InjectionStatus::NothingToInject;
        return plan;
    }
    if (loader == Loader::Vanilla) {
        plan.status = InjectionStatus::Unsupported;
        plan.notes.append(QStringLiteral(
            "A vanilla instance has no loader to hand mods to. Fabric has to be added underneath first, with the user's agreement."));
        return plan;
    }

    for (const ChosenMod& mod : chosen) {
        plan.jars.append({ mod.slug, jarPath(layerDir, mod.slug, mod.versionId), mod.url, mod.sha1, mod.sha512, mod.size });
    }
    plan.fallbackLinks = linksFor(plan.jars);

    QStringList paths;
    for (const JarSlot& jar : plan.jars)
        paths.append(jar.path);

    const McVersion mc = McVersion::parse(minecraftVersion);

    switch (loader) {
        case Loader::Vanilla:
            break;

        case Loader::Fabric: {
            // fabric.addMods exists from Fabric Loader 0.12.0
            if (versionBelow(loaderVersion, 0, 12)) {
                useLinkedSubfolder(plan);
                plan.verifiedBySource = true;
                plan.notes.append(QStringLiteral("Fabric Loader %1 is older than 0.12.0, which has no way to load mods from elsewhere.")
                                      .arg(loaderVersion));
                break;
            }
            plan.status = InjectionStatus::Ready;
            plan.mechanism = QStringLiteral("fabric-addmods");
            plan.verifiedBySource = true;
            const QString list = QDir(layerDir).filePath(QStringLiteral("fabric-addmods.txt"));
            plan.files.append({ list, linesOf(paths) });
            // an entry starting with @ is a file with one path per line, which also keeps the command line short
            plan.jvmArgs = { QStringLiteral("-Dfabric.addMods=@") + native(list) };
            if (QVersionNumber::fromString(loaderVersion).isNull())
                plan.notes.append(QStringLiteral("The Fabric Loader version is unknown; 0.12.0 or newer is assumed."));
            break;
        }

        case Loader::Quilt: {
            // loader.addMods exists from Quilt Loader 0.16, and Quilt does not read fabric.addMods
            if (versionBelow(loaderVersion, 0, 16)) {
                useLinkedSubfolder(plan);
                plan.verifiedBySource = true;
                plan.notes.append(
                    QStringLiteral("Quilt Loader %1 is older than 0.16, which has no way to load mods from elsewhere.").arg(loaderVersion));
                break;
            }
            plan.status = InjectionStatus::Ready;
            plan.mechanism = QStringLiteral("quilt-addmods");
            plan.verifiedBySource = true;
            const QString list = QDir(layerDir).filePath(QStringLiteral("quilt-addmods.txt"));
            plan.files.append({ list, linesOf(paths) });
            plan.jvmArgs = { QStringLiteral("-Dloader.addMods=@") + native(list) };
            plan.notes.append(QStringLiteral("Quilt reports a missing path as an error, so download every jar before launching."));
            if (QVersionNumber::fromString(loaderVersion).isNull())
                plan.notes.append(QStringLiteral("The Quilt Loader version is unknown; 0.16 or newer is assumed."));
            break;
        }

        case Loader::Forge: {
            if (!mc.isValid()) {
                useLinkedSubfolder(plan);
                plan.notes.append(QStringLiteral("The game version is not a release number, so no Forge generation could be picked."));
                break;
            }
            if (!mc.atLeast(1, 16)) {
                useLinkedSubfolder(plan);
                plan.notes.append(QStringLiteral("Forge before 1.16 was not part of the loader research, so the mods folder is used."));
                break;
            }
            if (mc.atLeast(1, 20, 3)) {
                // the maven arguments are gone from 49.0; the only other hook is a classpath locator
                useLinkedSubfolder(plan);
                plan.notes.append(QStringLiteral("Forge 1.20.3 and later (49.0 and up) has no argument for mods outside the mods folder."));
                plan.notes.append(QStringLiteral(
                    "Unverified: adding the jars to the class path (the classpath locator) was not tried in a real launch."));
                break;
            }
            useMavenLayout(plan, layerDir, chosen);
            const bool read = mc == McVersion::parse(QStringLiteral("1.16.5")) || mc == McVersion::parse(QStringLiteral("1.18.2")) ||
                              mc == McVersion::parse(QStringLiteral("1.19.2")) || mc == McVersion::parse(QStringLiteral("1.20.1"));
            plan.verifiedBySource = read;
            if (!read) {
                plan.notes.append(QStringLiteral("Unverified for this version: the source was read for Forge 1.16.5, 1.18.2, 1.19.2 and "
                                                 "1.20.1. %1 is in the same range "
                                                 "(up to Forge 48.1) but was not read.")
                                      .arg(minecraftVersion));
            }
            break;
        }

        case Loader::NeoForge: {
            if (!mc.isValid()) {
                useLinkedSubfolder(plan);
                plan.notes.append(QStringLiteral("The game version is not a release number, so no NeoForge generation could be picked."));
                break;
            }
            if (!mc.atLeast(1, 20, 1)) {
                plan.status = InjectionStatus::Unsupported;
                plan.notes.append(QStringLiteral("NeoForge does not exist for Minecraft %1.").arg(minecraftVersion));
                plan.jars.clear();
                plan.fallbackLinks.clear();
                break;
            }
            const bool atOrPast1211 = mc.isYearly() || mc.atLeast(1, 21, 11);
            if (atOrPast1211) {
                useLinkedSubfolder(plan);
                plan.notes.append(QStringLiteral("NeoForge 1.21.11 and later has no maven argument. The mods folder is used."));
                plan.notes.append(QStringLiteral(
                    "Unverified: -Dfml.modFolders is probably usable here, but its locators are meant for development and no real launch "
                    "was tried. It is offered as experimentalJvmArgs and never passed automatically."));
                QStringList entries;
                for (const JarSlot& jar : plan.jars)
                    entries.append(QStringLiteral("portal_%1%%%2").arg(artifactFor(jar.slug), jar.path));
                plan.experimentalJvmArgs = { QStringLiteral("-Dfml.modFolders=") + entries.join(QDir::listSeparator()) };
                break;
            }
            useMavenLayout(plan, layerDir, chosen);
            const bool is1201 = mc == McVersion::parse(QStringLiteral("1.20.1"));
            const bool in21x = mc.major() == 1 && mc.minor() == 21;
            const bool read = is1201 || (in21x && mc.patch() <= 8);
            plan.verifiedBySource = read;
            if (!read && mc.major() == 1 && mc.minor() == 20) {
                plan.notes.append(QStringLiteral("Unverified: NeoForge 20.2 to 20.6 was not read, only 47.1 (1.20.1) and 21.0 to 21.8."));
            } else if (!read) {
                plan.notes.append(
                    QStringLiteral("Unverified: which FML build NeoForge 21.9 and 21.10 ship was not checked; 21.8 and older were read."));
            }
            break;
        }
    }
    return plan;
}

bool LoaderInjection::applyFiles(const InjectionPlan& plan, QString* error)
{
    for (const FileWrite& write : plan.files) {
        QString problem;
        if (!QDir().mkpath(QFileInfo(write.path).absolutePath())) {
            problem = QStringLiteral("could not create the folder");
        } else {
            QSaveFile file(write.path);
            if (!file.open(QIODevice::WriteOnly) || file.write(write.contents) != write.contents.size() || !file.commit())
                problem = file.errorString();
        }
        if (!problem.isEmpty()) {
            if (error)
                *error = QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(write.path), problem);
            return false;
        }
    }
    return true;
}

QStringList LoaderInjection::staleJars(const QString& layerDir, const QList<ChosenMod>& chosen)
{
    QSet<QString> wanted;
    for (const ChosenMod& mod : chosen)
        wanted.insert(QDir::cleanPath(jarPath(layerDir, mod.slug, mod.versionId)).toLower());

    QStringList stale;
    const QString root = QDir(mavenRoot(layerDir)).filePath(mavenGroup());
    if (!QFileInfo(root).isDir())
        return stale;
    QDirIterator it(root, QStringList{ QStringLiteral("*.jar") }, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (!wanted.contains(QDir::cleanPath(path).toLower()))
            stale.append(native(path));
    }
    stale.sort();
    return stale;
}

int LoaderInjection::removeStaleJars(const QString& layerDir, const QList<ChosenMod>& chosen)
{
    int removed = 0;
    for (const QString& path : staleJars(layerDir, chosen)) {
        if (QFile::remove(path))
            ++removed;
        // clean up the version and artifact folders when they are empty; rmdir refuses otherwise
        QDir dir = QFileInfo(path).dir();
        const QString stop = QDir(mavenRoot(layerDir)).filePath(mavenGroup());
        for (int i = 0; i < 2 && dir.absolutePath() != QDir(stop).absolutePath(); ++i) {
            const QString current = dir.absolutePath();
            dir.cdUp();
            QDir().rmdir(current);
        }
    }
    return removed;
}

}  // namespace Runtime
