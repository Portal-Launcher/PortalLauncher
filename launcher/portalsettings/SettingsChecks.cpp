// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsChecks.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

#include "settings/Setting.h"
#include "settings/SettingsObject.h"

namespace PortalSettings {

namespace {

// The longest and shortest gap between two update checks the page offers: an hour, a week.
constexpr int kShortestHours = 1;
constexpr int kLongestHours = 24 * 7;

bool driveThere(const QString& path)
{
    const QString drive = pathDrive(path);
    return drive.isEmpty() || QDir(drive).exists();
}

}  // namespace

QString pathDrive(const QString& path)
{
#ifndef Q_OS_WIN
    return path.trimmed().startsWith(QLatin1Char('/')) ? QStringLiteral("/") : QString();
#else
    const QString clean = QDir::fromNativeSeparators(path.trimmed());
    if (clean.startsWith(QLatin1String("//"))) {
        // A share: the server and the share name.
        const QStringList parts = clean.mid(2).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        return parts.size() >= 2 ? QStringLiteral("//%1/%2").arg(parts.at(0), parts.at(1)) : QString();
    }
    if (clean.size() >= 2 && clean.at(1) == QLatin1Char(':') && clean.at(0).isLetter())
        return clean.left(2).toUpper() + QLatin1Char('/');
    if (clean.startsWith(QLatin1Char('/')))
        return QStringLiteral("/");
    return {};
#endif
}

PathState folderState(const QString& path)
{
    const QString clean = path.trimmed();
    if (clean.isEmpty() || QDir::isRelativePath(clean))
        return PathState::Fine;
    if (!driveThere(clean))
        return PathState::DriveGone;
    const QFileInfo info(clean);
    if (!info.exists())
        return PathState::Missing;
    return info.isDir() ? PathState::Fine : PathState::NotAFolder;
}

PathState programState(const QString& path)
{
    const QString clean = path.trimmed();
    if (clean.isEmpty())
        return PathState::Fine;
    if (QDir::isRelativePath(clean) && !clean.contains(QLatin1Char('/')) && !clean.contains(QLatin1Char('\\')))
        return QStandardPaths::findExecutable(clean).isEmpty() ? PathState::Missing : PathState::Fine;
    if (!driveThere(clean))
        return PathState::DriveGone;
    const QFileInfo info(clean);
    if (!info.exists())
        return PathState::Missing;
    return info.isFile() && info.isExecutable() ? PathState::Fine : PathState::NotAProgram;
}

PathState fileState(const QString& path)
{
    const QString clean = path.trimmed();
    if (clean.isEmpty())
        return PathState::Fine;
    if (!driveThere(clean))
        return PathState::DriveGone;
    const QFileInfo info(clean);
    if (!info.exists())
        return PathState::Missing;
    return info.isFile() ? PathState::Fine : PathState::NotAFile;
}

int intervalHours(double seconds)
{
    if (!(seconds > 0))
        return 24;
    return std::clamp(static_cast<int>(std::lround(seconds / 3600.0)), kShortestHours, kLongestHours);
}

double intervalSeconds(int hours)
{
    return std::clamp(hours, kShortestHours, kLongestHours) * 3600.0;
}

void registerAutomaticJava(SettingsObject& settings)
{
    const bool picked = settings.isRead() && !settings.get(QStringLiteral("JavaPath")).toString().isEmpty();
    for (const QString& id : { QStringLiteral("AutomaticJavaSwitch"), QStringLiteral("AutomaticJavaDownload") }) {
        const auto setting = settings.registerSetting(id, true);
        if (picked && setting && !setting->isStored())
            setting->set(false);
    }
    // Only does something while Java is downloaded at all.
    settings.registerSetting(QStringLiteral("AutomaticJavaUpdate"), true);
}

}  // namespace PortalSettings
