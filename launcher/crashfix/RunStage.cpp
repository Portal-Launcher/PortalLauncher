// SPDX-License-Identifier: GPL-3.0-only
#include "RunStage.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

namespace RunStage {

int reached(const QString& log)
{
    const auto has = [&log](const char* text) { return log.contains(QLatin1String(text)); };
    // Into a world: a single player world being made ready, or a server being joined.
    if (has("Preparing spawn area") || has("Preparing start region for dimension") || has("Connecting to ") ||
        has("[portal] world-join"))
        return World;
    if (has("[portal] title-screen"))
        return Title;
    // The sound engine starts while the loading screen is drawn, after the first frames.
    if (has("[portal] first-frame") || has("Sound engine started"))
        return Frame;
    if (has("[portal] window-create") || has("Backend library: LWJGL version"))
        return Window;
    return Started;
}

QString logSince(const QString& path, double since, qint64 bytes)
{
    if (static_cast<double>(QFileInfo(path).lastModified().toMSecsSinceEpoch()) < since)
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    if (file.size() > bytes)
        file.seek(file.size() - bytes);
    return QString::fromUtf8(file.readAll());
}

bool past(int crash, int test)
{
    return test > crash && test >= Frame;
}

}  // namespace RunStage
