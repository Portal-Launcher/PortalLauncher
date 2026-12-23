// SPDX-License-Identifier: GPL-3.0-only
#include "ModrinthSharedSettle.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

#include "minecraft/mod/Mod.h"
#include "minecraft/mod/tasks/LocalModParseTask.h"
#include "store/StoreFiles.h"

namespace ModrinthShared {

namespace {

const QLatin1String kOff(".disabled");

// The file as it is there, switched on or off. Empty when it is neither.
QString present(const QString& root, const QString& rel)
{
    const QString path = root + QLatin1Char('/') + rel;
    if (QFile::exists(path))
        return path;
    return QFile::exists(path + kOff) ? path + kOff : QString();
}

QString stampOf(const QString& root, const QString& rel)
{
    QString out;
    for (const QString& path : QStringList{ root + QLatin1Char('/') + rel, root + QLatin1Char('/') + rel + kOff }) {
        const QFileInfo file(path);
        out += file.exists() ? QStringLiteral("%1:%2;").arg(file.size()).arg(file.lastModified().toMSecsSinceEpoch()) : QStringLiteral(";");
    }
    return out;
}

}  // namespace

QString folderForType(const QString& type)
{
    if (type == QLatin1String("resourcepack"))
        return "resourcepacks";
    if (type == QLatin1String("shader"))
        return "shaderpacks";
    if (type == QLatin1String("datapack"))
        return "datapacks";
    return "mods";
}

ConfigChoice chooseConfig(const QString& packWrote, const QString& here, const QString& coming)
{
    if (here == coming)
        return ConfigChoice::Same;
    if (here.isEmpty() ? packWrote.isEmpty() : here == packWrote)
        return ConfigChoice::Pack;
    if (packWrote.isEmpty())
        return ConfigChoice::PackOverOwn;
    // From here on the player changed it, or deleted it, since the pack last wrote it.
    if (coming == packWrote)
        return ConfigChoice::Player;
    return here.isEmpty() ? ConfigChoice::Pack : ConfigChoice::PackOverOwn;
}

QHash<QString, QString> uploadHashes(const QByteArray& meta)
{
    static const QRegularExpression sha1(QStringLiteral("\\A[0-9a-f]{40}\\z"));
    QHash<QString, QString> out;
    const QJsonObject hashes = QJsonDocument::fromJson(meta).object().value(QStringLiteral("hashes")).toObject();
    for (auto it = hashes.constBegin(); it != hashes.constEnd(); ++it) {
        if (sha1.match(it.value().toString()).hasMatch())
            out.insert(it.key(), it.value().toString());
    }
    return out;
}

bool isSettingsFile(const QString& name)
{
    static const QStringList extensions{ "json", "json5", "jsonc", "yml", "yaml", "css", "toml", "txt", "ini", "cfg", "conf", "properties", "xml", "nbt" };
    return extensions.contains(QFileInfo(name).suffix().toLower());
}

QString modIdOf(const QString& jar, QString* name)
{
    Mod mod{ QFileInfo(jar) };
    if (mod.type() != ResourceType::ZIPFILE && mod.type() != ResourceType::LITEMOD)
        return {};
    if (!ModUtils::process(mod))
        return {};
    if (name)
        *name = mod.name();
    return mod.details().mod_id.trimmed().toLower();
}

bool stillSo(const QString& gameRoot, const SettleAnswer& answer)
{
    const QString root = QDir::cleanPath(gameRoot);
    for (auto it = answer.stamps.cbegin(); it != answer.stamps.cend(); ++it) {
        if (stampOf(root, it.key()) != it.value())
            return false;
    }
    return true;
}

SettleAnswer settle(const SettleQuestion& question)
{
    SettleAnswer out;
    const QString root = QDir::cleanPath(question.gameRoot);
    // Always before the contents are read: what changes in between is then seen as changed.
    const auto stamp = [&out, &root](const QString& rel) { out.stamps.insert(rel, stampOf(root, rel)); };
    for (const PackMod& mod : question.mods)
        stamp(mod.rel);
    for (auto it = question.leaving.cbegin(); it != question.leaving.cend(); ++it)
        stamp(it.key());

    // What the player had switched off, by id: the next version of a mod mostly comes under another file name.
    QSet<QString> off;
    for (auto it = question.idsBefore.cbegin(); it != question.idsBefore.cend(); ++it) {
        const QString path = root + QLatin1Char('/') + it.key();
        if (!it.key().startsWith(QLatin1String("mods/")) || QFile::exists(path) || !QFile::exists(path + kOff))
            continue;
        if (const QString id = it.value().isEmpty() ? modIdOf(path + kOff) : it.value(); !id.isEmpty())
            off.insert(id);
    }

    QSet<QString> packFiles;
    QSet<QString> packIds;
    QSet<QString> everyId;
    for (const PackMod& mod : question.mods) {
        packFiles.insert(mod.rel.toLower());
        if (mod.external && mod.arriving) {
            const QString sha1 = StoreFiles::sha1Of(mod.path);
            out.sha1s.insert(mod.rel, sha1);
            const QString old = present(root, mod.rel);
            if (sha1.isEmpty() || old.isEmpty() || !StoreFiles::sameBytes(old, mod.path))
                out.unverified.append(mod.rel);
        }
        if (mod.arriving) {
            const QString there = present(root, mod.rel);
            const QString wrote = question.sha1Before.value(mod.rel);
            // From the last version, by an older Portal that did not note what it wrote: nobody can tell.
            const bool unknown = wrote.isEmpty() && question.idsBefore.contains(mod.rel);
            if (!there.isEmpty() && !unknown && StoreFiles::sha1Of(there) != wrote && !StoreFiles::sameBytes(there, mod.path))
                out.own.append(mod.rel);
        }
        // Switched off under the name it still has: also what has no id, a resource pack for one.
        const QString place = root + QLatin1Char('/') + mod.rel;
        bool keepOff = mod.arriving && !mod.switchedOff && !QFile::exists(place) && QFile::exists(place + kOff);
        if (keepOff)
            out.keepOff.append(mod.rel);
        if (!mod.rel.startsWith(QLatin1String("mods/")))
            continue;
        QString id = mod.modId;
        if (id.isEmpty() || mod.arriving)
            id = modIdOf(mod.path);
        if (id.isEmpty())
            continue;
        out.modIds.insert(mod.rel, id);
        everyId.insert(id);
        if (!keepOff && mod.arriving && !mod.switchedOff && off.contains(id)) {
            keepOff = true;
            out.keepOff.append(mod.rel);
        }
        // A mod the player switched off leaves room for a version of their own.
        if (!mod.switchedOff && !keepOff)
            packIds.insert(id);
    }

    for (auto it = question.leaving.cbegin(); it != question.leaving.cend(); ++it) {
        const QString there = present(root, it.key());
        if (!there.isEmpty() && !it.value().isEmpty() && StoreFiles::sha1Of(there) != it.value())
            out.keep.append(it.key());
        else if (it.key().startsWith(QLatin1String("mods/")) && QFile::exists(root + QLatin1Char('/') + it.key())) {
            const QString known = question.idsBefore.value(it.key());
            const QString id = known.isEmpty() ? modIdOf(there) : known;
            if (id.isEmpty() || !everyId.contains(id))
                out.gone.append(it.key());
        }
    }
    out.keep.sort();
    out.gone.sort();

    // Everything else that is switched on in the mods folder is the player's own.
    const QFileInfoList jars = QDir(root + QStringLiteral("/mods")).entryInfoList({ QStringLiteral("*.jar"), QStringLiteral("*.zip"), QStringLiteral("*.litemod") }, QDir::Files, QDir::Name);
    for (const QFileInfo& jar : jars) {
        const QString rel = QStringLiteral("mods/") + jar.fileName();
        if (packFiles.contains(rel.toLower()) || (question.leaving.contains(rel) && !out.keep.contains(rel)))
            continue;
        QString name;
        stamp(rel);
        const QString id = modIdOf(jar.filePath(), &name);
        if (!id.isEmpty() && packIds.contains(id))
            out.doubles.append({ rel, name.isEmpty() ? jar.completeBaseName() : name });
    }

    if (!question.configFolder.isEmpty()) {
        const QDir from(question.configFolder);
        QDirIterator it(from.path(), QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString file = it.next();
            SettleAnswer::Config config;
            config.rel = from.relativeFilePath(file);
            if (!isSettingsFile(config.rel)) {
                out.refused.append(config.rel);
                continue;
            }
            stamp(QStringLiteral("config/") + config.rel);
            config.sha1 = StoreFiles::sha1Of(file);
            const QString mine = root + QStringLiteral("/config/") + config.rel;
            config.choice = chooseConfig(question.configBefore.value(config.rel), QFile::exists(mine) ? StoreFiles::sha1Of(mine) : QString(), config.sha1);
            out.configs.append(config);
        }
        std::sort(out.configs.begin(), out.configs.end(), [](const auto& a, const auto& b) { return a.rel < b.rel; });
        out.refused.sort();
    }
    return out;
}

}  // namespace ModrinthShared
