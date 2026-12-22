// SPDX-License-Identifier: GPL-3.0-only
#include "ModrinthSharedSettle.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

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

}  // namespace

ConfigChoice chooseConfig(const QString& packWrote, const QString& here, const QString& coming)
{
    if (here == coming)
        return ConfigChoice::Same;
    if (packWrote.isEmpty() || here == packWrote)
        return ConfigChoice::Pack;
    // From here on the player changed it, or deleted it, since the pack last wrote it.
    if (coming == packWrote)
        return ConfigChoice::Player;
    return here.isEmpty() ? ConfigChoice::Pack : ConfigChoice::PackOverOwn;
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

SettleAnswer settle(const SettleQuestion& question)
{
    SettleAnswer out;
    const QString root = QDir::cleanPath(question.gameRoot);

    QSet<QString> packFiles;
    QSet<QString> packIds;
    for (const PackMod& mod : question.mods) {
        packFiles.insert(mod.rel.toLower());
        if (mod.external && mod.arriving) {
            const QString sha1 = StoreFiles::sha1Of(mod.path);
            out.sha1s.insert(mod.rel, sha1);
            const QString old = present(root, mod.rel);
            if (sha1.isEmpty() || old.isEmpty() || StoreFiles::sha1Of(old) != sha1)
                out.unverified.append(mod.rel);
        }
        if (!mod.rel.startsWith(QLatin1String("mods/")))
            continue;
        QString id = mod.modId;
        if (id.isEmpty() || mod.arriving)
            id = modIdOf(mod.path);
        if (id.isEmpty())
            continue;
        out.modIds.insert(mod.rel, id);
        // An optional mod the player switched off leaves room for a version of their own.
        if (!mod.switchedOff)
            packIds.insert(id);
    }

    for (auto it = question.leaving.cbegin(); it != question.leaving.cend(); ++it) {
        const QString there = present(root, it.key());
        if (!there.isEmpty() && !it.value().isEmpty() && StoreFiles::sha1Of(there) != it.value())
            out.keep.append(it.key());
    }
    out.keep.sort();

    // Everything else that is switched on in the mods folder is the player's own.
    const QFileInfoList jars = QDir(root + QStringLiteral("/mods")).entryInfoList({ QStringLiteral("*.jar"), QStringLiteral("*.zip"), QStringLiteral("*.litemod") }, QDir::Files, QDir::Name);
    for (const QFileInfo& jar : jars) {
        const QString rel = QStringLiteral("mods/") + jar.fileName();
        if (packFiles.contains(rel.toLower()) || (question.leaving.contains(rel) && !out.keep.contains(rel)))
            continue;
        QString name;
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
            config.sha1 = StoreFiles::sha1Of(file);
            const QString mine = root + QStringLiteral("/config/") + config.rel;
            config.choice = chooseConfig(question.configBefore.value(config.rel), QFile::exists(mine) ? StoreFiles::sha1Of(mine) : QString(), config.sha1);
            out.configs.append(config);
        }
        std::sort(out.configs.begin(), out.configs.end(), [](const auto& a, const auto& b) { return a.rel < b.rel; });
    }
    return out;
}

}  // namespace ModrinthShared
