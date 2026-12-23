// SPDX-License-Identifier: GPL-3.0-only
#include "SkinImports.h"

#include "SkinFiles.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>

namespace Wardrobe {

namespace {

QByteArray readSmall(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxSkinBytes * 64)
        return {};
    return file.readAll();
}

struct Finder {
    QList<FoundSkin> found;
    QSet<QString> seen;

    void add(const QString& name, const QString& launcher, const QByteArray& png, bool slim)
    {
        if (png.isEmpty() || png.size() > MaxSkinBytes || !checkData(png).ok)
            return;
        const QString digest = pictureDigest(png);
        if (digest.isEmpty() || seen.contains(digest))
            return;
        seen.insert(digest);
        QString shown = name.trimmed();
        if (shown.isEmpty() || !nameProblem(shown).isEmpty())
            shown = prettyName(shown);
        found.append({ shown, launcher, png, slim, digest });
    }

    // The official launcher keeps its saved skins inside one JSON file, pictures and all.
    void minecraftLauncher(const QString& minecraft)
    {
        const QByteArray data = readSmall(QDir(minecraft).filePath(QStringLiteral("launcher_custom_skins.json")));
        const QJsonObject skins = QJsonDocument::fromJson(data).object().value(QLatin1String("customSkins")).toObject();
        for (auto it = skins.begin(); it != skins.end(); ++it) {
            const QJsonObject o = it.value().toObject();
            const QString image = o.value(QLatin1String("skinImage")).toString();
            const int comma = image.indexOf(QLatin1Char(','));
            if (!image.startsWith(QLatin1String("data:image/png")) || comma < 0)
                continue;
            add(o.value(QLatin1String("name")).toString(), QStringLiteral("Minecraft Launcher"),
                QByteArray::fromBase64(image.mid(comma + 1).toLatin1()), o.value(QLatin1String("slim")).toBool());
        }
    }

    // Prism and the launchers made from it: a skins folder with an index that says which arms each one has.
    void prismLike(const QString& roaming, const QString& folder, const QString& launcher, const QString& skip)
    {
        const QDir dir(QDir(roaming).filePath(folder + QStringLiteral("/skins")));
        if (!dir.exists())
            return;
        if (!skip.isEmpty() && QDir(skip).canonicalPath() == dir.canonicalPath())
            return;
        QSet<QString> slim;
        const QJsonArray index = QJsonDocument::fromJson(readSmall(dir.filePath(QStringLiteral("index.json")))).object().value(QLatin1String("skins")).toArray();
        for (const QJsonValue& value : index) {
            const QJsonObject o = value.toObject();
            if (o.value(QLatin1String("model")).toString().compare(QLatin1String("SLIM"), Qt::CaseInsensitive) == 0)
                slim.insert(o.value(QLatin1String("name")).toString());
        }
        const QFileInfoList files = dir.entryInfoList({ QStringLiteral("*.png") }, QDir::Files, QDir::Name);
        for (const QFileInfo& file : files) {
            if (file.size() <= MaxSkinBytes)
                add(file.completeBaseName(), launcher, readSmall(file.absoluteFilePath()), slim.contains(file.completeBaseName()));
        }
    }

    // Launchers that only keep loose PNG files somewhere.
    void looseFiles(const QString& folder, const QString& launcher)
    {
        const QDir dir(folder);
        if (!dir.exists())
            return;
        const QFileInfoList files = dir.entryInfoList({ QStringLiteral("*.png") }, QDir::Files, QDir::Name);
        for (const QFileInfo& file : files) {
            if (file.size() <= MaxSkinBytes)
                add(prettyName(file.completeBaseName()), launcher, readSmall(file.absoluteFilePath()), false);
        }
    }
};

}  // namespace

QString pictureDigest(const QByteArray& png)
{
    const QImage image = QImage::fromData(png, "PNG").convertToFormat(QImage::Format_ARGB32);
    if (image.isNull())
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(QByteArrayView(reinterpret_cast<const char*>(image.constBits()), image.sizeInBytes()));
    hash.addData(QByteArray::number(image.height()));
    return QString::fromLatin1(hash.result().toHex());
}

QString launcherDataFolder()
{
#ifdef Q_OS_WIN
    return QDir::fromNativeSeparators(qEnvironmentVariable("APPDATA"));
#else
    // ~/.local/share, or ~/Library/Application Support on a Mac
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
#endif
}

QList<FoundSkin> findLauncherSkins(const QString& roaming, const QString& skip)
{
    Finder finder;
    if (roaming.isEmpty() || !QDir(roaming).exists())
        return finder.found;

    for (const char* const name : { ".minecraft", "minecraft" })  // the second is a Mac's
        finder.minecraftLauncher(QDir(roaming).filePath(QString::fromLatin1(name)));
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
    // On Linux Minecraft's own folder is in the home folder, not with the other launchers' data.
    if (QDir(roaming).canonicalPath() == QDir(launcherDataFolder()).canonicalPath()) {
        finder.minecraftLauncher(QDir::home().filePath(QStringLiteral(".minecraft")));
        finder.looseFiles(QDir::home().filePath(QStringLiteral(".minecraft/skins")), QStringLiteral("Minecraft folder"));
    }
#endif
    static const struct {
        const char* folder;
        const char* name;
    } family[] = {
        { "PrismLauncher", "Prism Launcher" }, { "PollyMC", "PollyMC" },           { "FjordLauncher", "Fjord Launcher" },
        { "ElyPrismLauncher", "ElyPrism" },    { "ShatteredPrism", "Shattered Prism" },
    };
    for (const auto& member : family)
        finder.prismLike(roaming, QString::fromLatin1(member.folder), QString::fromLatin1(member.name), skip);
    finder.looseFiles(QDir(roaming).filePath(QStringLiteral("ATLauncher/assets/skins")), QStringLiteral("ATLauncher"));
    finder.looseFiles(QDir(roaming).filePath(QStringLiteral(".minecraft/skins")), QCoreApplication::translate("Wardrobe::SkinImports", "Minecraft folder"));
    return finder.found;
}

}  // namespace Wardrobe