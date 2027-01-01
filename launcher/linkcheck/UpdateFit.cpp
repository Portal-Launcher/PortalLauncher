// SPDX-License-Identifier: GPL-3.0-only
#include "UpdateFit.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

#include "ModLinks.h"
#include "minecraft/runtime/ModCheck.h"

namespace LinkCheck {

QString titleOf(const QString& path)
{
    const Runtime::JarSays says = Runtime::readJar(path);
    for (const QList<Runtime::ModSays>& mods : says.mods) {
        for (const Runtime::ModSays& mod : mods) {
            if (!mod.name.isEmpty())
                return mod.name;
        }
    }
    return QFileInfo(path).completeBaseName();
}

QList<Hold> holdsFor(const QString& modsFolder, const QList<Change>& changes, const QSet<QString>& anyway)
{
    const auto isMod = [](const QString& name) { return name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive); };
    QHash<QString, Change> byNew;
    QStringList fresh;
    for (const Change& change : changes) {
        if (!isMod(change.newName))
            continue;
        byNew.insert(change.newName, change);
        fresh.append(change.newPath);
    }
    if (byNew.isEmpty())
        return {};
    QStringList there;
    for (const QFileInfo& info : QDir(modsFolder).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files, QDir::Name))
        there.append(info.filePath());

    const QList<Jar> now = readJars(there);
    QHash<QString, Jar> incoming;
    for (const Change& change : std::as_const(byNew)) {
        // It waits under another name than the one it will have.
        auto jar = std::make_shared<JarLinks>(*readJar(change.newPath));
        jar->file = change.newName;
        incoming.insert(change.newName, jar);
    }
    const QList<Gap> before = gapsIn(now);

    QHash<QString, Hold> holds;
    // One left out can be what another of them needed, so it is looked at again until nothing is left to say.
    for (int round = 0; round < 8; round++) {
        QHash<QString, QString> renamed;
        QSet<QString> gone;
        QList<Jar> after;
        for (const Change& change : std::as_const(byNew)) {
            if (holds.contains(change.key))
                continue;
            after.append(incoming.value(change.newName));
            gone.insert(change.oldName);
            if (!change.oldName.isEmpty())
                renamed.insert(change.newName, change.oldName);
        }
        if (after.isEmpty())
            break;
        for (const Jar& jar : now) {
            if (!gone.contains(jar->file))
                after.append(jar);
        }
        bool more = false;
        for (const Gap& gap : newGaps(before, gapsIn(after), renamed)) {
            const auto goesIn = [&](const QString& name) { return byNew.contains(name) && !holds.contains(byNew.value(name).key); };
            const bool asks = goesIn(gap.from);
            const QString mine = asks ? gap.from : gap.to;
            const QString other = asks ? gap.to : gap.from;
            if (!goesIn(mine) || anyway.contains(byNew.value(mine).key) || (byNew.contains(other) && anyway.contains(byNew.value(other).key)))
                continue;
            const QString path = goesIn(other) ? byNew.value(other).newPath : QDir(modsFolder).filePath(other);
            holds.insert(byNew.value(mine).key, { byNew.value(mine).key, titleOf(path), goesIn(other) ? QString() : other, asks });
            more = true;
        }
        if (!more)
            break;
    }
    return holds.values();
}

}  // namespace LinkCheck
