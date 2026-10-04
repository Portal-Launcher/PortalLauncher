// SPDX-License-Identifier: GPL-3.0-only
#include "ImportCopy.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <filesystem>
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
    const QDir dir(root);
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QString relative = dir.relativeFilePath(it.filePath());
        if (excluded(relative, excludedTopLevel))
            continue;
        const qint64 bytes = it.fileInfo().size();
        size.bytes += bytes;
        size.files++;
        if (isSharedPath(relative, multiMCFormat))
            size.shared += bytes;
    }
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
    QDirIterator it(from, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        if (cancel.load()) {
            report.cancelled = true;
            return report;
        }
        it.next();
        const QString relative = source.relativeFilePath(it.filePath());
        if (excluded(relative, options.excludedTopLevel))
            continue;
        const QString destination = target.filePath(relative);
        QDir().mkpath(QFileInfo(destination).absolutePath());
        const qint64 bytes = it.fileInfo().size();

        bool linked = false;
        if (options.linkShared && isSharedPath(relative, options.multiMCFormat)) {
            std::error_code error;
            std::filesystem::create_hard_link(StringUtils::toStdString(it.filePath()), StringUtils::toStdString(destination), error);
            linked = !error;
        }
        if (linked) {
            report.linkedBytes += bytes;
            report.linkedFiles++;
        } else {
            if (!QFile::copy(it.filePath(), destination)) {
                // The path inside the instance says which file; the whole path would not fit anywhere.
                report.error = QObject::tr("%1 could not be copied. It may be open in another program.").arg(QDir::toNativeSeparators(relative));
                return report;
            }
            report.copiedBytes += bytes;
            report.copiedFiles++;
        }
        handled += bytes;
        if (progress)
            progress(handled);
    }
    report.ok = true;
    return report;
}

}  // namespace Onboarding
