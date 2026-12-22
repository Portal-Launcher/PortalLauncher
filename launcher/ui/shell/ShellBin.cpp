// SPDX-License-Identifier: GPL-3.0-only
#include "ShellBin.h"

#include <QDir>
#include <QFileInfo>

#include <atomic>

#include "Application.h"
#include "FileSystem.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal::Bin {

namespace {

std::atomic<int> g_refuse{ -1 };

QString g_standIn;

bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

}  // namespace

void setStandIn(const QString& folder)
{
    g_standIn = folder;
}

void setRefusing(bool refuse)
{
    g_refuse.store(refuse ? 1 : 0);
}

bool refusing()
{
    if (!scripted() && g_standIn.isEmpty())
        return false;
    int now = g_refuse.load();
    if (now < 0) {
        now = qEnvironmentVariable("PORTAL_UI_BIN") == QLatin1String("refuse") ? 1 : 0;
        g_refuse.store(now);
    }
    return now == 1;
}

bool toBin(const QString& path, QString* where)
{
    if (!scripted() && g_standIn.isEmpty())
        return FS::trash(path, where);

    if (refusing() || !QFileInfo::exists(path))
        return false;
    const QDir bin(g_standIn.isEmpty() ? FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("scripted-bin")) : g_standIn);
    if (!bin.exists() && !QDir().mkpath(bin.absolutePath()))
        return false;
    const QString name = QFileInfo(path).fileName();
    QString target = bin.filePath(name);
    for (int n = 2; QFileInfo::exists(target); n++)
        target = bin.filePath(QStringLiteral("%1 (%2)").arg(name).arg(n));
    if (!FS::move(path, target))
        return false;
    if (where)
        *where = target;
    return true;
}

}  // namespace Portal::Bin
