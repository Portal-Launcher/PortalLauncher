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

}  // namespace ModSides
