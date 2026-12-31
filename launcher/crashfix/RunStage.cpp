// SPDX-License-Identifier: GPL-3.0-only
#include "RunStage.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QStringList>

#include <algorithm>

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

int clockOf(const QByteArray& line)
{
    if (!line.startsWith('['))
        return -1;
    const qsizetype end = std::min<qsizetype>(line.indexOf(']'), 40);
    for (qsizetype i = 1; i + 8 <= end; ++i) {
        const auto digit = [&line, i](int at) { return line.at(i + at) >= '0' && line.at(i + at) <= '9'; };
        if (!digit(0) || !digit(1) || line.at(i + 2) != ':' || !digit(3) || !digit(4) || line.at(i + 5) != ':' || !digit(6) || !digit(7))
            continue;
        const auto two = [&line, i](int at) { return (line.at(i + at) - '0') * 10 + (line.at(i + at + 1) - '0'); };
        return two(0) * 3600 + two(3) * 60 + two(6);
    }
    return -1;
}

Facts read(QIODevice& log)
{
    Facts out;
    // When the world now open was entered, and the last time a line gave.
    int entered = -1;
    int last = -1;
    const auto leave = [&] {
        // Past midnight the clock starts again.
        if (entered >= 0 && last >= 0)
            out.worldSeconds += last >= entered ? last - entered : last + 24 * 3600 - entered;
        entered = -1;
    };
    while (!log.atEnd()) {
        // Some mods write a whole registry into one line; its start says all that is asked here.
        const QByteArray line = log.readLine(4096);
        if (line.isEmpty())
            break;
        if (const int now = clockOf(line); now >= 0)
            last = now;
        if (out.stage < World || entered < 0) {
            const int stage = reached(QString::fromUtf8(line));
            out.stage = std::max(out.stage, stage);
            if (stage == World)
                entered = last;
        }
        if (line.contains("Stopping singleplayer server") || line.contains("Stopping server") || line.contains("Disconnecting from server") ||
            line.contains("Client disconnected with reason"))
            leave();
        if (line.contains("Stopping!"))
            out.stopping = true;
    }
    leave();
    return out;
}

bool past(int crash, int test)
{
    return test > crash && test >= Frame;
}

}  // namespace RunStage
