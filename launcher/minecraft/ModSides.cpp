// SPDX-License-Identifier: GPL-3.0-only
#include "ModSides.h"

#include <QDir>
#include <QHash>

#include "modplatform/packwiz/Packwiz.h"

namespace ModSides {

Runtime::Side settle(Runtime::Side jar, ModPlatform::SideType site)
{
    if (jar != Runtime::Side::Unknown)
        return jar;
    if (site == ModPlatform::SideType::ClientSide)
        return Runtime::Side::Players;
    if (site == ModPlatform::SideType::ServerSide)
        return Runtime::Side::Server;
    return site == ModPlatform::SideType::UniversalSide ? Runtime::Side::Both : Runtime::Side::Unknown;
}

QList<Mod> of(const QString& modsFolder, const QString& loader)
{
    struct Site {
        QString name;
        ModPlatform::SideType side;
    };
    QHash<QString, Site> sites;
    const QDir index(QDir(modsFolder).filePath(QStringLiteral(".index")));
    for (const QString& file : index.entryList({ QStringLiteral("*.pw.toml") }, QDir::Files)) {
        const Packwiz::V1::Mod mod = Packwiz::V1::getIndexForMod(index, file);
        if (!mod.filename.isEmpty())
            sites.insert(mod.filename, { mod.name, mod.side });
    }
    QList<Mod> out;
    for (const Runtime::ModFile& file : Runtime::readModFolder(modsFolder)) {
        if (!file.on)
            continue;
        Mod mod;
        mod.fileName = file.fileName;
        const auto site = sites.constFind(file.fileName);
        mod.side = settle(Runtime::sideOf(file.says, loader), site == sites.cend() ? ModPlatform::SideType(ModPlatform::SideType::NoSide) : site->side);
        if (site != sites.cend())
            mod.name = site->name;
        for (const auto& mods : file.says.mods) {
            if (mod.name.isEmpty() && !mods.isEmpty())
                mod.name = mods.constFirst().name;
        }
        if (mod.name.isEmpty())
            mod.name = file.fileName;
        out.append(mod);
    }
    return out;
}

QHash<QString, Tag> tags(const QString& modsFolder, const QString& loader)
{
    // Modrinth's word first, as on the instance's own page: plenty of mods for players never say so in their file.
    // CurseForge only has tags that authors tick as they please.
    QHash<QString, ModPlatform::SideType> sites;
    const QDir index(QDir(modsFolder).filePath(QStringLiteral(".index")));
    for (const QString& file : index.entryList({ QStringLiteral("*.pw.toml") }, QDir::Files)) {
        const Packwiz::V1::Mod mod = Packwiz::V1::getIndexForMod(index, file);
        if (!mod.filename.isEmpty() && mod.provider == ModPlatform::ResourceProvider::MODRINTH)
            sites.insert(mod.filename, mod.side);
    }

    const QList<Runtime::ModFile> files = Runtime::readModFolder(modsFolder);
    QHash<QString, QString> fileOf;
    for (const Runtime::ModFile& file : files) {
        if (!file.on)
            continue;
        for (const Runtime::ModSays& mod : Runtime::modsFor(file.says, loader)) {
            for (const QString& id : QStringList{ mod.id } + mod.provides) {
                if (!id.isEmpty() && !fileOf.contains(id))
                    fileOf.insert(id, file.fileName);
            }
        }
    }

    QHash<QString, Tag> out;
    for (const Runtime::ModFile& file : files) {
        if (!file.on)
            continue;
        const ModPlatform::SideType site = sites.value(file.fileName, ModPlatform::SideType::NoSide);
        Runtime::Side side = settle(Runtime::Side::Unknown, site);
        if (side != Runtime::Side::Players && side != Runtime::Side::Server)
            side = Runtime::sideOf(file.says, loader);
        out[file.fileName].side = side == Runtime::Side::Players ? QStringLiteral("client")
                                  : side == Runtime::Side::Server ? QStringLiteral("server")
                                                                  : QString();
        for (const Runtime::ModSays& mod : Runtime::modsFor(file.says, loader)) {
            for (const auto& need : mod.needs) {
                const QString other = fileOf.value(need.id);
                // What is carried inside the file itself is there whether or not the other one is.
                if (other.isEmpty() || other == file.fileName || Runtime::carries(file.says, loader, need.id))
                    continue;
                QStringList& by = out[other].neededBy;
                if (!by.contains(file.fileName))
                    by.append(file.fileName);
            }
        }
    }
    return out;
}

}  // namespace ModSides
