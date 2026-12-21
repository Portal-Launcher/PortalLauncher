// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceCfgRules.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QVariant>

#include "settings/INIFile.h"

namespace InstanceCfgRules {

namespace {

// No instance.cfg is anywhere near this long.
constexpr qint64 kMostBytes = 1024 * 1024;

// A key some older launcher wrote under another name, and the name it has now.
struct Renamed {
    const char* old;
    const char* now;
};
constexpr Renamed kRenamed[] = {
    { "MCWindowMaximize", "LaunchMaximized" }, { "MCWindowWidth", "MinecraftWinWidth" }, { "MCWindowHeight", "MinecraftWinHeight" },
    { "MinMemoryAlloc", "MinMemAlloc" },       { "MaxMemoryAlloc", "MaxMemAlloc" },
};

// What a person hears about, with the older name the key may be under. A switch counts when it is on,
// anything else when it is not empty.
struct Told {
    const char* name;
    const char* old;
    bool isSwitch;
    const char* words;
};
constexpr Told kTold[] = {
    { "PreLoadCommand", "PreLoadCmd", false, QT_TRANSLATE_NOOP("InstanceCfgRules", "a pre-load command") },
    { "PreLaunchCommand", "PreLaunchCmd", false, QT_TRANSLATE_NOOP("InstanceCfgRules", "a pre-launch command") },
    { "WrapperCommand", nullptr, false, QT_TRANSLATE_NOOP("InstanceCfgRules", "a wrapper command") },
    { "PostExitCommand", "PostExitCmd", false, QT_TRANSLATE_NOOP("InstanceCfgRules", "a post-exit command") },
    { "Env", nullptr, false, QT_TRANSLATE_NOOP("InstanceCfgRules", "environment variables") },
    { "JavaPath", nullptr, false, QT_TRANSLATE_NOOP("InstanceCfgRules", "a Java path of its own") },
    { "JvmArgs", nullptr, false, QT_TRANSLATE_NOOP("InstanceCfgRules", "Java arguments") },
    { "CustomOpenALPath", nullptr, false, QT_TRANSLATE_NOOP("InstanceCfgRules", "an OpenAL library of its own") },
    { "CustomGLFWPath", nullptr, false, QT_TRANSLATE_NOOP("InstanceCfgRules", "a GLFW library of its own") },
    { "CustomSDLPath", nullptr, false, QT_TRANSLATE_NOOP("InstanceCfgRules", "an SDL library of its own") },
    { "GlobalDataPacksPath", nullptr, false, QT_TRANSLATE_NOOP("InstanceCfgRules", "a data packs folder outside the instance") },
    { "Profiler", nullptr, false, QT_TRANSLATE_NOOP("InstanceCfgRules", "a profiler") },
    { "ManagedPackURL", nullptr, false, QT_TRANSLATE_NOOP("InstanceCfgRules", "an address for pack updates") },
    { "ManagedPackUpdateOnLaunch", nullptr, true, QT_TRANSLATE_NOOP("InstanceCfgRules", "installing pack updates on launch") },
    { "JoinServerOnLaunch", nullptr, true, QT_TRANSLATE_NOOP("InstanceCfgRules", "joining a server or a world on launch") },
    { "UseAccountForInstance", nullptr, true, QT_TRANSLATE_NOOP("InstanceCfgRules", "an account of its own") },
};

bool isOn(const QVariant& value)
{
    const QString text = value.toString().trimmed();
    return text.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0 || text == QLatin1String("1");
}

// Not empty, and not the way "nothing" is written for a map or a list.
bool holdsSomething(const QVariant& value)
{
    if (!value.isValid())
        return false;
    if (value.typeId() == QMetaType::QVariantMap)
        return !value.toMap().isEmpty();
    if (value.typeId() == QMetaType::QStringList || value.typeId() == QMetaType::QVariantList)
        return !value.toList().isEmpty();
    const QString text = value.toString().trimmed();
    return !text.isEmpty() && text != QLatin1String("{}") && text != QLatin1String("[]") && text != QLatin1String("\"\"");
}

// An icon is named, never pointed at: the name becomes part of a file name in the icons folder.
bool plainIconKey(const QString& key)
{
    if (key.isEmpty() || key.size() > 200 || key == QLatin1String(".") || key == QLatin1String(".."))
        return false;
    for (const QChar letter : key) {
        if (letter == QLatin1Char('/') || letter == QLatin1Char('\\') || letter == QLatin1Char(':') || letter.unicode() < 0x20)
            return false;
    }
    return true;
}

// Only what travels, under the names of today.
INIFile onlyCarried(const INIFile& all)
{
    INIFile kept;
    for (const QString& key : carried()) {
        const auto at = all.constFind(key);
        if (at != all.constEnd())
            kept.insert(key, at.value());
    }
    for (const Renamed& one : kRenamed) {
        const QString now = QString::fromLatin1(one.now);
        const auto at = all.constFind(QString::fromLatin1(one.old));
        if (at != all.constEnd() && !kept.contains(now))
            kept.insert(now, at.value());
    }
    // Whatever the file said of itself: what was read is in the form of today.
    kept.insert(QStringLiteral("ConfigVersion"), QStringLiteral("1.3"));
    const auto icon = kept.constFind(QStringLiteral("iconKey"));
    if (icon != kept.constEnd() && !plainIconKey(icon.value().toString()))
        kept.remove(QStringLiteral("iconKey"));
    return kept;
}

}  // namespace

const QStringList& carried()
{
    static const QStringList keys = {
        // the file itself, and which kind of instance it is
        QStringLiteral("ConfigVersion"),
        QStringLiteral("InstanceType"),
        // what the person sees of it
        QStringLiteral("name"),
        QStringLiteral("iconKey"),
        QStringLiteral("notes"),
        // which pack it is, so the recipient can be told of a newer one; never where updates come from
        QStringLiteral("ManagedPack"),
        QStringLiteral("ManagedPackType"),
        QStringLiteral("ManagedPackID"),
        QStringLiteral("ManagedPackName"),
        QStringLiteral("ManagedPackVersionID"),
        QStringLiteral("ManagedPackVersionName"),
        // the game's window
        QStringLiteral("OverrideWindow"),
        QStringLiteral("LaunchMaximized"),
        QStringLiteral("MinecraftWinWidth"),
        QStringLiteral("MinecraftWinHeight"),
        // the memory the pack was set up for
        QStringLiteral("OverrideMemory"),
        QStringLiteral("MinMemAlloc"),
        QStringLiteral("MaxMemAlloc"),
        QStringLiteral("PermGen"),
        // what an old version needs to work at all
        QStringLiteral("OverrideLegacySettings"),
        QStringLiteral("OnlineFixes"),
        // an instance that follows Minecraft's newest version
        QStringLiteral("UseLatestMinecraftVersion"),
        QStringLiteral("UseLatestMinecraftVersionType"),
        // which loaders its mods are for
        QStringLiteral("OverrideModDownloadLoaders"),
        QStringLiteral("ModDownloadLoaders"),
    };
    return keys;
}

const QStringList& told()
{
    static const QStringList names = [] {
        QStringList out;
        for (const Told& one : kTold)
            out.append(QString::fromLatin1(one.name));
        return out;
    }();
    return names;
}

std::optional<QByteArray> forExport(const QByteArray& instanceCfg)
{
    if (instanceCfg.size() > kMostBytes)
        return {};
    INIFile all;
    if (!all.loadFile(instanceCfg))
        return {};
    INIFile kept = onlyCarried(all);
    // INIFile writes through QSettings, which wants a file.
    QTemporaryDir folder;
    if (!folder.isValid())
        return {};
    const QString path = folder.filePath(QStringLiteral("instance.cfg"));
    if (!kept.saveFile(path))
        return {};
    QFile written(path);
    if (!written.open(QIODevice::ReadOnly))
        return {};
    const QByteArray bytes = written.readAll();
    written.close();
    if (bytes.isEmpty())
        return {};
    return bytes;
}

Cleared clearImported(const QString& cfgPath)
{
    Cleared out;
    QFile file(cfgPath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > kMostBytes)
        return out;
    const QByteArray bytes = file.readAll();
    file.close();
    // Read by the same code that reads it when the instance is used, so both see the same keys.
    INIFile all;
    if (!all.loadFile(bytes))
        return out;

    QStringList removed;
    for (const Told& one : kTold) {
        QVariant value = all.value(QString::fromLatin1(one.name));
        if (!value.isValid() && one.old)
            value = all.value(QString::fromLatin1(one.old));
        if (one.isSwitch ? isOn(value) : holdsSomething(value))
            removed.append(QString::fromLatin1(one.name));
    }

    INIFile kept = onlyCarried(all);
    if (!removed.isEmpty())
        kept.insert(ImportRemoved, QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(removed)).toJson(QJsonDocument::Compact)));
    // Written over the unpacked file: nothing that was taken out stays on disk.
    if (!kept.saveFile(cfgPath))
        return out;
    out.ok = true;
    out.removed = removed;
    return out;
}

QStringList removedNames(const QString& stored)
{
    QStringList out;
    const QJsonArray list = QJsonDocument::fromJson(stored.toUtf8()).array();
    for (const QString& name : told()) {
        if (list.contains(name))
            out.append(name);
    }
    return out;
}

QString inWords(const QStringList& names)
{
    QStringList words;
    for (const Told& one : kTold) {
        if (names.contains(QString::fromLatin1(one.name)))
            words.append(QCoreApplication::translate("InstanceCfgRules", one.words));
    }
    return words.join(QStringLiteral(", "));
}

}  // namespace InstanceCfgRules
