// SPDX-License-Identifier: GPL-3.0-only
#include "ProvedMods.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include "FileSystem.h"
#include "minecraft/RuntimeLaunch.h"

namespace PlayFlow {

namespace {

// Used on the interface thread only.
QHash<QString, QString>& starting()
{
    static QHash<QString, QString> marks;
    return marks;
}

QString provedFile()
{
    return QDir(RuntimeLaunch::dataDir(QStringLiteral("mod-check"))).filePath(QStringLiteral("started.json"));
}

QJsonObject proved()
{
    QFile file(provedFile());
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

}  // namespace

QString modsMark(const QString& modsFolder, const Runtime::LoaderFacts& facts)
{
    QCryptographicHash mark(QCryptographicHash::Sha1);
    mark.addData(QStringLiteral("%1|%2|%3\n").arg(static_cast<int>(facts.loader)).arg(facts.loaderVersion, facts.minecraftVersion).toUtf8());
    const QFileInfoList jars = QDir(modsFolder).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files, QDir::Name);
    for (const QFileInfo& jar : jars)
        mark.addData(QStringLiteral("%1|%2|%3\n").arg(jar.fileName()).arg(jar.size()).arg(jar.lastModified().toMSecsSinceEpoch()).toUtf8());
    return QString::fromLatin1(mark.result().toHex());
}

void modsStarting(const QString& instanceId, const QString& mark)
{
    starting().insert(instanceId, mark);
}

void modsReached(const QString& instanceId)
{
    const QString mark = starting().take(instanceId);
    if (mark.isEmpty())
        return;
    QJsonObject all = proved();
    if (all.value(instanceId).toString() == mark)
        return;
    // Instances that were deleted leave theirs behind. Starting over costs one look at each of the others.
    if (all.size() > 1000)
        all = {};
    all.insert(instanceId, mark);
    const QString path = provedFile();
    if (!FS::ensureFilePathExists(path))
        return;
    QSaveFile save(path);
    const QByteArray json = QJsonDocument(all).toJson(QJsonDocument::Compact);
    if (save.open(QIODevice::WriteOnly) && save.write(json) == json.size())
        save.commit();
}

bool modsProved(const QString& instanceId, const QString& mark)
{
    return proved().value(instanceId).toString() == mark;
}

}  // namespace PlayFlow
