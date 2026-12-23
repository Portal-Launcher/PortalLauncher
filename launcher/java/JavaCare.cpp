// SPDX-License-Identifier: GPL-3.0-only
#include "JavaCare.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QThread>

#include <algorithm>

#include "FileSystem.h"
#include "minecraft/runtime/JvmPolicy.h"

namespace JavaCare {

namespace {

const QString Mojang = QStringLiteral("net.minecraft.java");
const QString Temurin = QStringLiteral("net.adoptium.java");
const QString Zulu = QStringLiteral("com.azul.java");

const QString AsidePrefix = QStringLiteral("old-");
constexpr qint64 KeepHalvesSeconds = 14 * 24 * 60 * 60;

QString tr(const char* text)
{
    return QCoreApplication::translate("JavaCare", text);
}

QString stagingRoot(const QString& root)
{
    return QDir(root).filePath(QStringLiteral(".unfinished"));
}

bool moveFolder(const QString& from, const QString& to)
{
    // A virus scanner looks into files that have just been written, and a folder cannot be moved meanwhile.
    for (int attempt = 0; attempt < 6; attempt++) {
        if (QDir().rename(from, to))
            return true;
        QThread::msleep(50u << attempt);
    }
    return false;
}

bool isOracle(const QString& vendor)
{
    return vendor.startsWith(QLatin1String("Oracle"), Qt::CaseInsensitive);
}

bool isProgram(const QString& path)
{
    const QFileInfo info(path);
    return !path.isEmpty() && info.isFile() && info.size() > 0;
}

// Whether a folder that has just been put together holds a Java that can be started.
bool holdsProgram(const QString& folder)
{
    if (isProgram(programIn(folder)))
        return true;
#ifdef Q_OS_MACOS
    // There the Java lies inside a bundle, and the links to it are only made once the folder has its place.
    const QString inBundle = QStringLiteral("Contents/Home/bin/java");
    if (isProgram(QDir(folder).filePath(inBundle)))
        return true;
    const QFileInfoList inside = QDir(folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& entry : inside) {
        if (isProgram(QDir(entry.absoluteFilePath()).filePath(inBundle)))
            return true;
    }
#endif
    return false;
}

}  // namespace

Release parseRelease(const QByteArray& contents)
{
    Release out;
    for (const QByteArray& line : contents.split('\n')) {
        const QString text = QString::fromUtf8(line).trimmed();
        const QString value = text.section(QLatin1Char('='), 1).remove(QLatin1Char('"')).trimmed();
        if (text.startsWith(QLatin1String("JAVA_VERSION=")))
            out.version = JavaVersion(value);
        else if (text.startsWith(QLatin1String("IMPLEMENTOR=")))
            out.vendor = value;
    }
    return out;
}

Release releaseIn(const QString& home)
{
    if (home.isEmpty())
        return {};
    QFile file(QDir(home).filePath(QStringLiteral("release")));
    if (!file.exists()) {
        // On macOS the Java itself lies deeper, and "bin" here is only a link to it.
        const QString bin = QFileInfo(QDir(home).filePath(QStringLiteral("bin"))).canonicalFilePath();
        if (!bin.isEmpty())
            file.setFileName(QDir(QFileInfo(bin).path()).filePath(QStringLiteral("release")));
    }
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return parseRelease(file.read(64 * 1024));
}

QString homeOf(const QString& program)
{
    const QFileInfo info(program);
    if (program.isEmpty() || info.dir().dirName().compare(QLatin1String("bin"), Qt::CaseInsensitive) != 0)
        return {};
    return QFileInfo(info.path()).path();
}

bool isWrongFor(const QString& program, const QList<int>& majors)
{
    if (majors.isEmpty())
        return false;
    // Through the links Linux puts in /usr/bin.
    const Release release = releaseIn(homeOf(QFileInfo(program).canonicalFilePath()));
    return release.valid() && !majors.contains(release.version.major());
}

QString programIn(const QString& home)
{
#ifdef Q_OS_WIN
    const QStringList names = { QStringLiteral("bin/javaw.exe"), QStringLiteral("bin/java.exe") };
#else
    const QStringList names = { QStringLiteral("bin/java") };
#endif
    for (const QString& name : names) {
        const QString path = QDir(home).filePath(name);
        if (QFileInfo(path).isFile())
            return QDir::fromNativeSeparators(path);
    }
    return {};
}

QString managedFolder(const QString& program, const QString& root)
{
    if (program.isEmpty() || root.isEmpty())
        return {};
    const QDir top(QDir(root).absolutePath());
    const QString inside = top.relativeFilePath(QFileInfo(program).absoluteFilePath());
    const QString folder = safeFolder(inside.section(QLatin1Char('/'), 0, 0));
    // A program right in the root is in no folder of its own.
    if (folder.isEmpty() || !inside.contains(QLatin1Char('/')) || QDir::isAbsolutePath(inside))
        return {};
    return top.filePath(folder);
}

QString findFitting(const QString& root, const QList<int>& majors)
{
    struct Found {
        JavaVersion version;
        QString program;
    };
    QList<Found> found;
    for (const QFileInfo& entry : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString program = programIn(entry.absoluteFilePath());
        const Release release = releaseIn(entry.absoluteFilePath());
        if (!program.isEmpty() && release.valid())
            found.append({ release.version, program });
    }
    std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return b.version < a.version; });
    for (const int major : majors) {
        const auto fits = std::find_if(found.cbegin(), found.cend(), [major](const Found& f) { return f.version.major() == major; });
        if (fits != found.cend())
            return fits->program;
    }
    return {};
}

bool hasHeapBug(const JavaVersion& version, const QString& vendor)
{
    if (version.major() != 25 || version.minor() != 0)
        return false;
    // OpenJ9 brings collectors of its own.
    if (Runtime::javaFlavorFromVendor(vendor) == Runtime::JavaFlavor::OpenJ9)
        return false;
    return version.security() < (isOracle(vendor) ? 5 : 3);
}

bool avoidsG1(const QString& jvmArgs)
{
    static const QRegularExpression s_other(QStringLiteral("-XX:(?:\\+Use(?!G1)\\w*GC\\b|-UseG1GC\\b)"));
    return s_other.match(jvmArgs).hasMatch();
}

QString heapBugFixedIn(const QString& vendor)
{
    return isOracle(vendor) ? QStringLiteral("25.0.5") : QStringLiteral("25.0.3");
}

QStringList sources()
{
    return { Mojang, Temurin, Zulu };
}

QStringList sourcesFor(const QString& vendor)
{
    QStringList out = sources();
    QString first = Mojang;
    if (vendor.contains(QLatin1String("Adoptium"), Qt::CaseInsensitive) || vendor.contains(QLatin1String("Temurin"), Qt::CaseInsensitive))
        first = Temurin;
    else if (vendor.contains(QLatin1String("Azul"), Qt::CaseInsensitive))
        first = Zulu;
    out.removeOne(first);
    out.prepend(first);
    return out;
}

QList<Attempt> attempts(const QList<int>& majors)
{
    QList<Attempt> out;
    for (const int major : majors)
        out.append({ Mojang, major });
    for (const int major : majors) {
        for (const QString& source : { Temurin, Zulu })
            out.append({ source, major });
    }
    return out;
}

Java::MetadataPtr newestFor(const QList<Java::MetadataPtr>& all, const QString& system)
{
    Java::MetadataPtr best;
    for (const Java::MetadataPtr& one : all) {
        if (!one || one->runtimeOS != system)
            continue;
        if (!best) {
            best = one;
            continue;
        }
        const bool newer = *best < *one;
        const bool same = !newer && !(*one < *best);
        if (newer || (same && one->packageType == QLatin1String("jre") && best->packageType != QLatin1String("jre")))
            best = one;
    }
    return best;
}

Java::MetadataPtr newestGoodFor(const QList<Java::MetadataPtr>& all, const QString& system, bool* passedOver)
{
    QList<Java::MetadataPtr> good;
    for (const Java::MetadataPtr& one : all) {
        if (!one || one->runtimeOS != system)
            continue;
        if (hasHeapBug(one->version, one->vendor)) {
            if (passedOver)
                *passedOver = true;
            continue;
        }
        good.append(one);
    }
    return newestFor(good, system);
}

QString safeFolder(const QString& name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed == QLatin1String(".") || trimmed == QLatin1String("..") || trimmed.contains(QLatin1Char('/')) ||
        trimmed.contains(QLatin1Char('\\')) || trimmed.contains(QLatin1Char(':')) || trimmed.startsWith(QLatin1Char('.')))
        return {};
    return trimmed;
}

QString stagingFor(const QString& finalPath)
{
    const QFileInfo info(finalPath);
    return QDir(stagingRoot(info.path())).filePath(info.fileName());
}

QString putInPlace(const QString& staged, const QString& finalPath)
{
    if (!QFileInfo(staged).isDir())
        return tr("The downloaded Java is gone");
    // Before anything that is in place is touched: a folder without a program would take the place of a Java that works.
    if (!holdsProgram(staged))
        return tr("There was no Java program in the download");
    QString aside;
    if (QFileInfo::exists(finalPath)) {
        aside = QDir(stagingRoot(QFileInfo(finalPath).path()))
                    .filePath(AsidePrefix + QString::number(QDateTime::currentMSecsSinceEpoch()) + QLatin1Char('-') + QFileInfo(finalPath).fileName());
        if (!moveFolder(finalPath, aside))
            return tr("The Java in %1 is in use").arg(QDir::toNativeSeparators(finalPath));
    }
    if (!moveFolder(staged, finalPath)) {
        if (!aside.isEmpty() && !moveFolder(aside, finalPath))
            qCritical() << "The Java that was in" << finalPath << "could not be put back, it is in" << aside;
        return tr("Java could not be moved to %1").arg(QDir::toNativeSeparators(finalPath));
    }
    if (!aside.isEmpty())
        FS::deletePath(aside);
    return {};
}

void tidyStaging(const QString& root)
{
    const QDateTime now = QDateTime::currentDateTime();
    for (const QFileInfo& entry : QDir(stagingRoot(root)).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const bool aside = entry.fileName().startsWith(AsidePrefix);
        // The one it was set aside for never got there: this is the only copy.
        const QString place = QDir(root).filePath(entry.fileName().section(QLatin1Char('-'), 2));
        if (aside && !QFileInfo::exists(place)) {
            moveFolder(entry.absoluteFilePath(), place);
            continue;
        }
        if (aside || entry.lastModified().secsTo(now) > KeepHalvesSeconds)
            FS::deletePath(entry.absoluteFilePath());
    }
}

}  // namespace JavaCare
