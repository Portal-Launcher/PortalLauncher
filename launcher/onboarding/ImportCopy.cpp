// SPDX-License-Identifier: GPL-3.0-only
#include "ImportCopy.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <system_error>

#include "StringUtils.h"

namespace Onboarding {

namespace {

// The first segment of a relative path.
QString firstSegment(const QString& relativePath)
{
    return QDir::fromNativeSeparators(relativePath).section('/', 0, 0, QString::SectionSkipEmpty);
}

bool excluded(const QString& relativePath, const QStringList& names)
{
    return names.contains(firstSegment(relativePath), Qt::CaseInsensitive);
}

/*
 * Every file in a folder, with the ones in folders it only links to: Prism can make a copy of an instance whose worlds, or
 * whole game folder, are links to the original's. `each` gets the path inside `root` and the file, and says whether to go on.
 * A link back to a folder this came through is left out, as it would never end.
 */
bool everyFile(const QString& folder, const QString& inside, const QStringList& through, const QStringList& excludedTopLevel,
               const std::function<bool(const QString& relative, const QFileInfo& file)>& each)
{
    const auto entries = QDir(folder).entryInfoList(QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot, QDir::NoSort);
    for (const QFileInfo& entry : entries) {
        const QString relative = inside + entry.fileName();
        if (inside.isEmpty() && excluded(relative, excludedTopLevel))
            continue;
        // A .lnk file is a file, whatever it points to.
        if (!entry.isDir() || entry.isShortcut()) {
            if (entry.isFile() && !each(relative, entry))
                return false;
            continue;
        }
        QString real = through.last() + QLatin1Char('/') + entry.fileName();
        if (entry.isSymbolicLink() || entry.isJunction()) {
            real = entry.canonicalFilePath();
            const bool goesBack = real.isEmpty() || std::ranges::any_of(through, [&real](const QString& passed) {
                return passed.compare(real, Qt::CaseInsensitive) == 0 || passed.startsWith(real + QLatin1Char('/'), Qt::CaseInsensitive);
            });
            if (goesBack)
                continue;
        }
        if (!everyFile(entry.filePath(), relative + QLatin1Char('/'), through + QStringList{ real }, excludedTopLevel, each))
            return false;
    }
    return true;
}

bool everyFile(const QString& root, const QStringList& excludedTopLevel, const std::function<bool(const QString&, const QFileInfo&)>& each)
{
    return everyFile(root, QString(), { QFileInfo(root).canonicalFilePath() }, excludedTopLevel, each);
}

}  // namespace

bool isSharedPath(const QString& relativePath, bool multiMCFormat)
{
    static const QStringList folders = { QStringLiteral("mods"), QStringLiteral("resourcepacks"), QStringLiteral("shaderpacks") };
    const QStringList parts = QDir::fromNativeSeparators(relativePath).split('/', Qt::SkipEmptyParts);
    int at = 0;
    if (multiMCFormat) {
        if (parts.isEmpty() || (parts[0].compare(QLatin1String("minecraft"), Qt::CaseInsensitive) != 0 &&
                                parts[0].compare(QLatin1String(".minecraft"), Qt::CaseInsensitive) != 0))
            return false;
        at = 1;
    }
    // Something has to be inside the folder: the folder itself is not a file.
    return parts.size() > at + 1 && folders.contains(parts[at], Qt::CaseInsensitive);
}

TreeSize measureTree(const QString& root, const QStringList& excludedTopLevel, bool multiMCFormat)
{
    TreeSize size;
    everyFile(root, excludedTopLevel, [&](const QString& relative, const QFileInfo& file) {
        const qint64 bytes = file.size();
        size.bytes += bytes;
        size.files++;
        if (isSharedPath(relative, multiMCFormat))
            size.shared += bytes;
        return true;
    });
    return size;
}

CopyReport copyTree(const QString& from, const QString& to, const CopyOptions& options, const std::function<void(qint64)>& progress,
                    const std::atomic<bool>& cancel)
{
    CopyReport report;
    const QDir source(from);
    if (!source.exists()) {
        report.error = QObject::tr("The folder %1 is not there any more.").arg(QDir::toNativeSeparators(from));
        return report;
    }
    const QDir target(to);
    QDir().mkpath(target.absolutePath());

    qint64 handled = 0;
    const bool whole = everyFile(from, options.excludedTopLevel, [&](const QString& relative, const QFileInfo& file) {
        if (cancel.load()) {
            report.cancelled = true;
            return false;
        }
        // What a link leads to, so that nothing here depends on it being there.
        const QString original = file.isSymbolicLink() ? file.canonicalFilePath() : file.filePath();
        const QString destination = target.filePath(relative);
        QDir().mkpath(QFileInfo(destination).absolutePath());
        const qint64 bytes = file.size();

        bool linked = false;
        if (options.linkShared && isSharedPath(relative, options.multiMCFormat)) {
            std::error_code error;
            std::filesystem::create_hard_link(StringUtils::toStdString(original), StringUtils::toStdString(destination), error);
            linked = !error;
        }
        if (linked) {
            report.linkedBytes += bytes;
            report.linkedFiles++;
        } else {
            if (!QFile::copy(original, destination)) {
                // The path inside the instance says which file; the whole path would not fit anywhere.
                report.error = QObject::tr("%1 could not be copied. It may be open in another program.").arg(QDir::toNativeSeparators(relative));
                return false;
            }
            report.copiedBytes += bytes;
            report.copiedFiles++;
        }
        handled += bytes;
        if (progress)
            progress(handled);
        return true;
    });
    if (!whole)
        return report;
    report.ok = true;
    return report;
}

}  // namespace Onboarding
