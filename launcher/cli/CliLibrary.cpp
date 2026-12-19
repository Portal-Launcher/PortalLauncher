// SPDX-License-Identifier: GPL-3.0-only
#include "CliLibrary.h"

#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimeZone>
#include <algorithm>

#include "InstanceList.h"
#include "settings/INIFile.h"
#include "settings/InstanceDirList.h"

namespace Cli {

namespace {

QJsonObject jsonFile(const QString& path, qint64 most = 8 * 1024 * 1024)
{
    QFile file(path);
    if (file.size() > most || !file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

// instance id -> group
QHash<QString, QString> groups(const Places& places)
{
    QString path = QDir(places.dataDir).filePath(QStringLiteral("instgroups.json"));
    // Where it was kept before it moved beside the settings.
    if (!QFileInfo::exists(path) && !places.instanceDirs.isEmpty())
        path = QDir(places.instanceDirs.first()).filePath(QStringLiteral("instgroups.json"));
    QHash<QString, QString> out;
    const QJsonObject all = jsonFile(path).value(QLatin1String("groups")).toObject();
    for (auto it = all.begin(); it != all.end(); ++it) {
        for (const QJsonValue& id : it.value().toObject().value(QLatin1String("instances")).toArray())
            out.insert(id.toString(), it.key());
    }
    return out;
}

void readComponents(Instance& instance)
{
    static const QHash<QString, QString> loaders{ { QStringLiteral("net.fabricmc.fabric-loader"), QStringLiteral("Fabric") },
                                                  { QStringLiteral("org.quiltmc.quilt-loader"), QStringLiteral("Quilt") },
                                                  { QStringLiteral("net.minecraftforge"), QStringLiteral("Forge") },
                                                  { QStringLiteral("net.neoforged"), QStringLiteral("NeoForge") },
                                                  { QStringLiteral("com.mumfrey.liteloader"), QStringLiteral("LiteLoader") } };
    const QJsonObject pack = jsonFile(QDir(instance.root).filePath(QStringLiteral("mmc-pack.json")));
    const QJsonArray components = pack.value(QLatin1String("components")).toArray();
    for (const QJsonValue& value : components) {
        const QJsonObject component = value.toObject();
        const QString uid = component.value(QLatin1String("uid")).toString();
        QString version = component.value(QLatin1String("version")).toString();
        if (version.isEmpty())
            version = component.value(QLatin1String("cachedVersion")).toString();
        if (uid == QLatin1String("net.minecraft")) {
            instance.minecraft = version;
        } else if (const auto loader = loaders.constFind(uid); loader != loaders.constEnd() && instance.loader.isEmpty()) {
            instance.loader = loader.value();
            instance.loaderVersion = version;
        }
    }
}

}  // namespace

Places Places::fromDisk(const QString& dataDir, const QStringList& configNames)
{
    Places out;
    out.dataDir = QDir(dataDir).absolutePath();
    const QDir data(out.dataDir);
    INIFile settings;
    for (const QString& name : configNames) {
        if (QFileInfo::exists(data.filePath(name))) {
            settings.loadFile(data.filePath(name));
            break;
        }
    }
    // Relative folders are meant from the data folder, as the launcher itself reads them.
    auto absolute = [&data](const QString& dir) { return QDir::cleanPath(data.absoluteFilePath(dir)); };
    out.instanceDirs.append(absolute(settings.get(QStringLiteral("InstanceDir"), QStringLiteral("instances")).toString()));
    for (const QString& dir : InstanceDirList::read(settings.get(QStringLiteral("AdditionalInstanceDirs"), QString()))) {
        if (!dir.isEmpty() && !out.instanceDirs.contains(absolute(dir)))
            out.instanceDirs.append(absolute(dir));
    }
    out.iconsDir = absolute(settings.get(QStringLiteral("IconsDir"), QStringLiteral("icons")).toString());
    return out;
}

QList<Instance> instances(const Places& places, const QSet<QString>& running)
{
    const QHash<QString, QString> grouped = groups(places);
    const InstanceList::Discovery found = InstanceList::scanInstanceDirs(places.instanceDirs, false);
    QList<Instance> out;
    for (const QString& id : found.ids) {
        Instance instance;
        instance.id = id;
        instance.root = QDir(found.roots.value(id)).absoluteFilePath(id);
        INIFile cfg;
        cfg.loadFile(QDir(instance.root).filePath(QStringLiteral("instance.cfg")));
        const QString type = cfg.get(QStringLiteral("InstanceType"), QString()).toString();
        // The launcher shows no others either.
        if (!type.isEmpty() && type != QLatin1String("OneSix"))
            continue;
        instance.name = cfg.get(QStringLiteral("name"), QStringLiteral("Unnamed Instance")).toString();
        instance.iconKey = cfg.get(QStringLiteral("iconKey"), QStringLiteral("default")).toString();
        instance.playedSeconds = std::max<qint64>(0, cfg.get(QStringLiteral("totalTimePlayed"), 0).toLongLong());
        instance.lastSeconds = std::max<qint64>(0, cfg.get(QStringLiteral("lastTimePlayed"), 0).toLongLong());
        instance.lastLaunch = std::max<qint64>(0, cfg.get(QStringLiteral("lastLaunchTime"), 0).toLongLong());
        instance.group = grouped.value(id);
        instance.running = running.contains(id);
        const QDir root(instance.root);
        // As MinecraftInstance::gameRoot() picks it.
        instance.gameRoot = root.filePath(root.exists(QStringLiteral(".minecraft")) && !root.exists(QStringLiteral("minecraft"))
                                              ? QStringLiteral(".minecraft")
                                              : QStringLiteral("minecraft"));
        readComponents(instance);
        out.append(instance);
    }
    QCollator order;
    order.setNumericMode(true);
    order.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(out.begin(), out.end(), [&order](const Instance& a, const Instance& b) {
        const int byName = order.compare(a.name, b.name);
        return byName != 0 ? byName < 0 : a.id < b.id;
    });
    return out;
}

Found find(const QList<Instance>& all, const QString& idOrName)
{
    for (int i = 0; i < all.size(); i++) {
        if (all.at(i).id == idOrName)
            return { i, {} };
    }
    QList<int> named;
    for (int i = 0; i < all.size(); i++) {
        if (all.at(i).name.compare(idOrName, Qt::CaseInsensitive) == 0)
            named.append(i);
    }
    if (named.size() == 1)
        return { named.first(), {} };
    if (named.isEmpty())
        return { -1, QStringLiteral("There is no instance called %1. --list shows the ones there are.").arg(idOrName) };
    QStringList ids;
    for (const int i : named)
        ids.append(all.at(i).id);
    return { -1, QStringLiteral("%1 instances are called %2. Use the ID of the one you mean: %3")
                     .arg(named.size())
                     .arg(idOrName, ids.join(QStringLiteral(", "))) };
}

QStringList Instance::worlds() const
{
    QStringList out;
    const QDir saves(QDir(gameRoot).filePath(QStringLiteral("saves")));
    for (const QString& folder : saves.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
        if (QFileInfo::exists(saves.filePath(folder + QStringLiteral("/level.dat"))))
            out.append(folder);
    }
    return out;
}

QJsonObject Instance::toJson(bool details) const
{
    QJsonObject out{ { QStringLiteral("id"), id },
                     { QStringLiteral("name"), name },
                     { QStringLiteral("group"), group },
                     { QStringLiteral("minecraft"), minecraft },
                     { QStringLiteral("loader"), loader },
                     { QStringLiteral("loaderVersion"), loaderVersion },
                     { QStringLiteral("playedSeconds"), playedSeconds },
                     { QStringLiteral("lastPlayed"),
                       lastLaunch > 0 ? QJsonValue(QDateTime::fromMSecsSinceEpoch(lastLaunch, QTimeZone::UTC).toString(Qt::ISODate))
                           : QJsonValue() },
                     { QStringLiteral("running"), running },
                     { QStringLiteral("path"), root } };
    if (!details)
        return out;
    out.insert(QStringLiteral("gamePath"), gameRoot);
    int mods = 0;
    int off = 0;
    for (const QString& file : QDir(QDir(gameRoot).filePath(QStringLiteral("mods"))).entryList(QDir::Files)) {
        const bool disabled = file.endsWith(QLatin1String(".disabled"), Qt::CaseInsensitive);
        const QString plain = disabled ? file.chopped(9) : file;
        if (!plain.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive) && !plain.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive) &&
            !plain.endsWith(QLatin1String(".litemod"), Qt::CaseInsensitive))
            continue;
        mods++;
        off += disabled ? 1 : 0;
    }
    out.insert(QStringLiteral("mods"), QJsonObject{ { QStringLiteral("total"), mods }, { QStringLiteral("disabled"), off } });
    out.insert(QStringLiteral("worlds"), QJsonArray::fromStringList(worlds()));
    return out;
}

QStringList profiles(const QString& dataDir)
{
    QStringList out;
    const QJsonObject file = jsonFile(QDir(dataDir).filePath(QStringLiteral("accounts.json")));
    const QJsonArray accounts = file.value(QLatin1String("accounts")).toArray();
    for (const QJsonValue& account : accounts) {
        const QString name = account.toObject().value(QLatin1String("profile")).toObject().value(QLatin1String("name")).toString();
        if (!name.isEmpty())
            out.append(name);
    }
    return out;
}

}  // namespace Cli
