// SPDX-License-Identifier: GPL-3.0-only
#include "WorldModList.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QtConcurrentMap>

#include <algorithm>
#include <optional>

#include "minecraft/runtime/ModCheck.h"
#include "modplatform/helpers/HashUtils.h"

namespace WorldModList {

namespace {

using PortalAccount::WorldMod;

QString word(Runtime::Loader loader)
{
    switch (loader) {
        case Runtime::Loader::Fabric:
            return QStringLiteral("fabric");
        case Runtime::Loader::Quilt:
            return QStringLiteral("quilt");
        case Runtime::Loader::Forge:
            return QStringLiteral("forge");
        case Runtime::Loader::NeoForge:
            return QStringLiteral("neoforge");
        default:
            return {};
    }
}

struct Sums {
    qint64 size = 0;
    qint64 changed = 0;
    QString sha1;
    QString sha512;
    quint32 fingerprint = 0;
};

// Nothing when the file cannot be read from one end to the other.
std::optional<Sums> sumsOf(const QFileInfo& info, bool all)
{
    static QMutex mutex;
    static QHash<QString, Sums> known;
    const QString key = info.absoluteFilePath();
    const qint64 changed = info.lastModified().toMSecsSinceEpoch();
    {
        const QMutexLocker lock(&mutex);
        if (const auto have = known.constFind(key); have != known.cend() && have->size == info.size() && have->changed == changed && (!all || !have->sha512.isEmpty()))
            return *have;
    }
    QFile file(key);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    Sums out;
    out.size = info.size();
    out.changed = changed;
    QCryptographicHash sha1(QCryptographicHash::Sha1);
    QCryptographicHash sha512(QCryptographicHash::Sha512);
    QByteArray piece(256 * 1024, Qt::Uninitialized);
    qint64 seen = 0;
    while (true) {
        const qint64 got = file.read(piece.data(), piece.size());
        if (got < 0)
            return std::nullopt;
        if (got == 0)
            break;
        seen += got;
        const QByteArrayView part(piece.constData(), got);
        sha1.addData(part);
        if (all)
            sha512.addData(part);
    }
    // Written to while it was read: its sums belong to no file there ever was.
    if (seen != out.size)
        return std::nullopt;
    out.sha1 = QString::fromLatin1(sha1.result().toHex());
    if (all) {
        out.sha512 = QString::fromLatin1(sha512.result().toHex());
        file.close();
        out.fingerprint = Hashing::hash(key, Hashing::Algorithm::Murmur2).toUInt();
    }
    const QMutexLocker lock(&mutex);
    // Far more than anybody plays in one sitting; it is only there to save reading twice.
    if (known.size() > 6000)
        known.clear();
    known.insert(key, out);
    return out;
}

// Of a jar that holds several mods, the first is the one it is called after.
void sayWhatItIs(WorldMod& mod, const Runtime::JarSays& says, Runtime::Loader loader)
{
    const bool fabric = loader == Runtime::Loader::Fabric || loader == Runtime::Loader::Quilt;
    const QStringList files = fabric                                         ? QStringList{ QStringLiteral("fabric.mod.json") }
                              : loader == Runtime::Loader::NeoForge ? QStringList{ QStringLiteral("META-INF/neoforge.mods.toml"), QStringLiteral("META-INF/mods.toml") }
                                                                             : QStringList{ QStringLiteral("META-INF/mods.toml") };
    for (const QString& file : files) {
        const auto found = says.mods.constFind(file);
        if (found == says.mods.cend())
            continue;
        if (found->isEmpty()) {
            // A Fabric jar that is read and has no mod for a player is one for servers.
            if (fabric && says.complete)
                mod.side = WorldMod::Side::Server;
            return;
        }
        const Runtime::ModSays& first = found->constFirst();
        mod.id = first.id;
        mod.name = first.name;
        // Forge fills this in while the mod is built, and some jars go out without.
        mod.version = first.version.contains(QStringLiteral("${")) ? QString() : first.version;
        const bool alone = std::all_of(found->cbegin(), found->cend(), [](const Runtime::ModSays& one) { return one.clientOnly; });
        mod.side = alone ? WorldMod::Side::Client : WorldMod::Side::Both;
        return;
    }
}

QList<WorldMod> modsOf(const Of& instance, bool all)
{
    const QDir folder(instance.modsFolder);
    QList<WorldMod> out;
    if (instance.loader == Runtime::Loader::Vanilla || !folder.exists())
        return out;
    const QList<Runtime::ModFile> files = Runtime::readModFolder(instance.modsFolder);
    const auto read = QtConcurrent::blockingMapped<QList<std::optional<WorldMod>>>(files, [&](const Runtime::ModFile& file) -> std::optional<WorldMod> {
        if (!file.on)
            return std::nullopt;
        const auto sums = sumsOf(QFileInfo(folder.filePath(file.fileName)), all);
        if (!sums)
            return std::nullopt;
        WorldMod mod;
        mod.file = file.fileName;
        mod.size = sums->size;
        mod.sha1 = sums->sha1;
        mod.sha512 = sums->sha512;
        mod.fingerprint = sums->fingerprint;
        sayWhatItIs(mod, file.says, instance.loader);
        return mod;
    });
    for (const auto& one : read) {
        if (one)
            out.append(*one);
    }
    return out;
}

}  // namespace

PortalAccount::WorldMods read(const Of& instance)
{
    PortalAccount::WorldMods out;
    out.minecraft = instance.minecraft;
    out.loader = word(instance.loader);
    out.loaderVersion = out.loader.isEmpty() ? QString() : instance.loaderVersion;
    out.mods = modsOf(instance, true);
    return out;
}

QList<PortalAccount::WorldMod> readForComparing(const Of& instance)
{
    return modsOf(instance, false);
}

}  // namespace WorldModList
