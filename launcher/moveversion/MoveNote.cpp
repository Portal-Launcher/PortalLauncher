// SPDX-License-Identifier: GPL-3.0-only
#include "MoveNote.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include "SafeNames.h"
#include "modplatform/packwiz/Packwiz.h"

namespace MoveVersion {

namespace {

QJsonObject sideJson(const Note::Side& side)
{
    return { { "minecraft", side.minecraft }, { "loader", side.loader }, { "loaderVersion", side.loaderVersion } };
}

Note::Side sideFrom(const QJsonObject& json)
{
    return { json.value(QLatin1String("minecraft")).toString(), json.value(QLatin1String("loader")).toString(), json.value(QLatin1String("loaderVersion")).toString() };
}

}  // namespace

QString Note::fileIn(const QString& instanceRoot)
{
    return QDir(instanceRoot).filePath(QStringLiteral("portal-move.json"));
}

Note Note::read(const QString& instanceRoot)
{
    Note out;
    QFile file(fileIn(instanceRoot));
    if (!file.open(QIODevice::ReadOnly))
        return out;
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    out.from = sideFrom(json.value(QLatin1String("from")).toObject());
    out.to = sideFrom(json.value(QLatin1String("to")).toObject());
    out.at = json.value(QLatin1String("at")).toInteger();
    out.copyOf = json.value(QLatin1String("copyOf")).toString();
    out.change = json.value(QLatin1String("change")).toString();
    out.settings = json.value(QLatin1String("settings")).toObject();
    out.seen = json.value(QLatin1String("seen")).toBool();
    for (const QJsonValue& value : json.value(QLatin1String("waiting")).toArray()) {
        const QJsonObject one = value.toObject();
        out.waiting.append({ one.value(QLatin1String("file")).toString(), one.value(QLatin1String("title")).toString(), one.value(QLatin1String("key")).toString(),
                             one.value(QLatin1String("why")).toString(), one.value(QLatin1String("text")).toString(), one.value(QLatin1String("page")).toString() });
    }
    for (const QJsonValue& value : json.value(QLatin1String("brought")).toArray()) {
        const QJsonObject one = value.toObject();
        out.brought.append({ one.value(QLatin1String("file")).toString(), one.value(QLatin1String("index")).toString(), one.value(QLatin1String("was")).toString() });
    }
    for (const QJsonValue& value : json.value(QLatin1String("left")).toArray())
        out.left.append(value.toString());
    return out;
}

bool Note::write(const QString& instanceRoot) const
{
    QJsonArray list;
    for (const Waiting& one : waiting)
        list.append(QJsonObject{ { "file", one.file }, { "title", one.title }, { "key", one.key }, { "why", one.why }, { "text", one.text }, { "page", one.page } });
    QJsonArray found;
    for (const Brought& one : brought)
        found.append(QJsonObject{ { "file", one.file }, { "index", one.index }, { "was", one.was } });
    const QJsonObject json{ { "version", 1 },
                            { "from", sideJson(from) },
                            { "to", sideJson(to) },
                            { "at", at },
                            { "copyOf", copyOf },
                            { "change", change },
                            { "settings", settings },
                            { "waiting", list },
                            { "brought", found },
                            { "left", QJsonArray::fromStringList(left) },
                            { "seen", seen } };
    QSaveFile file(fileIn(instanceRoot));
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(json).toJson(QJsonDocument::Indented)) >= 0 && file.commit();
}

QHash<QString, QString> Note::indexOf(const QString& mods)
{
    QHash<QString, QString> out;
    const QDir index(QDir(mods).filePath(QStringLiteral(".index")));
    for (const QString& name : index.entryList({ QStringLiteral("*.pw.toml") }, QDir::Files)) {
        QFile file(index.filePath(name));
        if (file.open(QIODevice::ReadOnly))
            out.insert(name, QString::fromUtf8(file.readAll()));
    }
    return out;
}

void Note::noteBrought(const QString& mods, const QHash<QString, QString>& before)
{
    const QHash<QString, QString> now = indexOf(mods);
    for (auto it = now.cbegin(); it != now.cend(); ++it) {
        if (before.value(it.key()) == *it)
            continue;
        const auto mod = Packwiz::V1::getIndexForMod(QDir(QDir(mods).filePath(QStringLiteral(".index"))), it.key());
        if (!mod.filename.isEmpty())
            brought.append({ mod.filename, it.key(), before.value(it.key()) });
    }
}

bool Note::takeOut(const QString& mods) const
{
    const QDir folder(mods);
    const QDir index(folder.filePath(QStringLiteral(".index")));
    for (const Brought& one : brought) {
        // The note can have come from somebody else's folder, so a name is only ever a name.
        if (!SafeNames::isPlain(one.file) || !SafeNames::isPlain(one.index) || !one.index.endsWith(QLatin1String(".pw.toml")))
            continue;
        // Exchanged for another since: that one is the player's.
        if (Packwiz::V1::getIndexForMod(index, one.index).filename != one.file)
            continue;
        for (const QString& name : { one.file, one.file + QStringLiteral(".disabled") }) {
            if (QFile::exists(folder.filePath(name)) && !QFile::remove(folder.filePath(name)))
                return false;
        }
        if (one.was.isEmpty()) {
            QFile::remove(index.filePath(one.index));
            continue;
        }
        QSaveFile file(index.filePath(one.index));
        if (file.open(QIODevice::WriteOnly)) {
            file.write(one.was.toUtf8());
            file.commit();
        }
    }
    return true;
}

void Note::remove(const QString& instanceRoot)
{
    QFile::remove(fileIn(instanceRoot));
}

}  // namespace MoveVersion
