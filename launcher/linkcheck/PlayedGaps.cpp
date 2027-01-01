// SPDX-License-Identifier: GPL-3.0-only
#include "PlayedGaps.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "ModLinks.h"
#include "UpdateFit.h"

namespace LinkCheck {

PlayedGaps playedGaps(const QString& logPath, const QString& modsFolder, const QString& modsMark, const PlayedGaps& known)
{
    const QFileInfo info(logPath);
    PlayedGaps out;
    out.mark = modsMark + QLatin1Char('|') + QString::number(info.size()) + QLatin1Char('|') + QString::number(info.lastModified().toMSecsSinceEpoch());
    if (out.mark == known.mark)
        return known;
    QFile log(logPath);
    if (!log.open(QIODevice::ReadOnly))
        return out;
    // A log that filled up with the same error says it early too.
    QByteArray said;
    for (qint64 read = 0; read < 64 * 1024 * 1024 && said.size() < 256 * 1024 && !log.atEnd();) {
        const QByteArray line = log.readLine(64 * 1024);
        read += line.size();
        if (line.contains("NoSuchMethodError: ") || line.contains("NoSuchFieldError: "))
            said += line;
    }
    if (said.isEmpty())
        return out;
    QStringList paths;
    for (const QFileInfo& jar : QDir(modsFolder).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files, QDir::Name))
        paths.append(jar.filePath());
    const QDir folder(modsFolder);
    for (const Gap& gap : seenIn(gapsIn(readJars(paths)), QString::fromUtf8(said)))
        out.list.append({ gap.from, titleOf(folder.filePath(gap.from)), titleOf(folder.filePath(gap.to)) });
    return out;
}

}  // namespace LinkCheck
