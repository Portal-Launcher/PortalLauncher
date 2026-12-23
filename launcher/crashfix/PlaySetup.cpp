// SPDX-License-Identifier: GPL-3.0-only
#include "PlaySetup.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <utility>

#include "SafeNames.h"
#include "minecraft/runtime/GpuAdapters.h"

namespace PlaySetup {

namespace {

// A folder with more than this is no longer settings.
constexpr int kMostFiles = 6000;
constexpr qint64 kReadable = 4 * 1024 * 1024;
constexpr qint64 kKeepable = 512 * 1024;
constexpr qint64 kKeptInAll = 20 * 1024 * 1024;

// Where the game and the two shader mods note what is on.
const QList<std::pair<QString, QStringList>>& optionFiles()
{
    static const QList<std::pair<QString, QStringList>> files{
        { QStringLiteral("options.txt"), { QStringLiteral("resourcePacks") } },
        { QStringLiteral("optionsshaders.txt"), { QStringLiteral("shaderPack") } },
        { QStringLiteral("config/iris.properties"), { QStringLiteral("enableShaders"), QStringLiteral("shaderPack") } },
        { QStringLiteral("config/oculus.properties"), { QStringLiteral("enableShaders"), QStringLiteral("shaderPack") } },
    };
    return files;
}

// The value of a line "key:value" or "key=value", and where it stands.
struct Found {
    qsizetype start = -1;
    qsizetype size = 0;
};
Found valueOf(const QByteArray& file, const QByteArray& key)
{
    qsizetype at = 0;
    while (at < file.size()) {
        qsizetype end = file.indexOf('\n', at);
        if (end < 0)
            end = file.size();
        if (file.size() > at + key.size() && file.mid(at, key.size()) == key && (file.at(at + key.size()) == ':' || file.at(at + key.size()) == '=')) {
            const qsizetype start = at + key.size() + 1;
            qsizetype stop = end;
            if (stop > start && file.at(stop - 1) == '\r')
                stop--;
            return { start, std::max<qsizetype>(0, stop - start) };
        }
        at = end + 1;
    }
    return {};
}

QByteArray bytesOf(const QString& path, qint64 most)
{
    QFile file(path);
    return file.size() <= most && file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// ["vanilla","fabric","file/Faithful 32x.zip"] without what is always there.
QStringList packsIn(const QString& value)
{
    QStringList out;
    for (const QJsonValue& one : QJsonDocument::fromJson(value.toUtf8()).array()) {
        QString name = one.toString();
        if (!name.startsWith(QLatin1String("file/")))
            continue;
        out.append(name.mid(5));
    }
    return out;
}

// The shader pack that is on, empty for none.
QString shaderIn(const QMap<QString, QString>& switches)
{
    for (const QString& file : { QStringLiteral("config/iris.properties"), QStringLiteral("config/oculus.properties"), QStringLiteral("optionsshaders.txt") }) {
        const QString pack = switches.value(file + QStringLiteral("|shaderPack")).trimmed();
        if (pack.isEmpty() || pack == QLatin1String("OFF") || pack == QLatin1String("(internal)"))
            continue;
        if (switches.value(file + QStringLiteral("|enableShaders"), QStringLiteral("true")).trimmed() == QLatin1String("false"))
            continue;
        return pack;
    }
    return {};
}

QString memoryWords(int mb)
{
    return mb % 1024 == 0 ? Words::tr("%1 GB").arg(mb / 1024) : Words::tr("%1 MB").arg(mb);
}

}  // namespace

QJsonObject toJson(const Setup& setup)
{
    if (!setup.known)
        return {};
    QJsonObject switches;
    for (auto it = setup.switches.cbegin(); it != setup.switches.cend(); ++it)
        switches.insert(it.key(), it.value());
    QJsonObject files;
    for (auto it = setup.files.cbegin(); it != setup.files.cend(); ++it)
        files.insert(it.key(), QJsonArray{ static_cast<double>(it.value().size), static_cast<double>(it.value().time), it.value().hash });
    QStringList restless(setup.restless.cbegin(), setup.restless.cend());
    restless.sort();
    return { { QStringLiteral("minecraft"), setup.minecraft },
             { QStringLiteral("loader"), setup.loader },
             { QStringLiteral("loaderName"), setup.loaderName },
             { QStringLiteral("loaderVersion"), setup.loaderVersion },
             { QStringLiteral("javaManaged"), setup.javaManaged },
             { QStringLiteral("javaPath"), setup.javaPath },
             { QStringLiteral("javaVersion"), setup.javaVersion },
             { QStringLiteral("memory"), setup.memory },
             { QStringLiteral("args"), setup.args },
             { QStringLiteral("boost"), setup.boost },
             { QStringLiteral("portal"), setup.portal },
             { QStringLiteral("drivers"), QJsonArray::fromStringList(setup.drivers) },
             { QStringLiteral("switches"), switches },
             { QStringLiteral("files"), files },
             { QStringLiteral("restless"), QJsonArray::fromStringList(restless) } };
}

Setup fromJson(const QJsonObject& json)
{
    Setup out;
    if (json.isEmpty())
        return out;
    out.known = true;
    const auto text = [&json](const char* key) { return json.value(QLatin1String(key)).toString(); };
    out.minecraft = text("minecraft");
    out.loader = text("loader");
    out.loaderName = text("loaderName");
    out.loaderVersion = text("loaderVersion");
    out.javaManaged = json.value(QLatin1String("javaManaged")).toBool(true);
    out.javaPath = text("javaPath");
    out.javaVersion = text("javaVersion");
    out.memory = json.value(QLatin1String("memory")).toInt();
    out.args = text("args");
    out.portal = text("portal");
    out.boost = json.value(QLatin1String("boost")).toBool();
    for (const QJsonValue& one : json.value(QLatin1String("drivers")).toArray())
        out.drivers.append(one.toString());
    // Files are put back by these names, so only the ones that are looked at are taken, and only paths within the game.
    const QJsonObject switches = json.value(QLatin1String("switches")).toObject();
    for (const auto& [file, keys] : optionFiles()) {
        for (const QString& key : keys) {
            const QString name = file + QLatin1Char('|') + key;
            if (switches.contains(name))
                out.switches.insert(name, switches.value(name).toString().remove(QLatin1Char('\n')).remove(QLatin1Char('\r')));
        }
    }
    const QJsonObject files = json.value(QLatin1String("files")).toObject();
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        const QJsonArray one = it.value().toArray();
        if (it.key().startsWith(QLatin1String("config/")) && SafeNames::isPlainPath(it.key()))
            out.files.insert(it.key(), { static_cast<qint64>(one.at(0).toDouble()), static_cast<qint64>(one.at(1).toDouble()), one.at(2).toString() });
    }
    for (const QJsonValue& one : json.value(QLatin1String("restless")).toArray())
        out.restless.insert(one.toString());
    return out;
}

QStringList drivers()
{
    QStringList out;
    Runtime::DxgiAdapters list;
    for (const Runtime::GpuAdapter& adapter : list.adapters()) {
        if (Runtime::classifyAdapter(adapter) != Runtime::AdapterKind::Software && !adapter.driver.isEmpty())
            out.append(adapter.name.trimmed() + QLatin1Char('|') + adapter.driver);
    }
    // Two of the same card are one line.
    out.removeDuplicates();
    out.sort();
    return out;
}

void readFiles(const QString& gameRoot, Setup& setup, const Setup& known)
{
    setup.drivers = drivers();
    setup.switches.clear();
    setup.files.clear();
    const QDir game(gameRoot);
    for (const auto& [file, keys] : optionFiles()) {
        const QByteArray bytes = bytesOf(game.filePath(file), kReadable);
        for (const QString& key : keys) {
            if (const Found found = valueOf(bytes, key.toUtf8()); found.start >= 0)
                setup.switches.insert(file + QLatin1Char('|') + key, QString::fromUtf8(bytes.mid(found.start, found.size)));
        }
    }
    int count = 0;
    QDirIterator it(game.filePath(QStringLiteral("config")), QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext() && count < kMostFiles) {
        it.next();
        const QFileInfo info = it.fileInfo();
        const QString path = game.relativeFilePath(info.filePath());
        ConfigFile one{ info.size(), info.lastModified().toMSecsSinceEpoch(), QString() };
        const auto was = known.files.constFind(path);
        if (was != known.files.constEnd() && was->size == one.size && was->time == one.time && !was->hash.isEmpty())
            one.hash = was->hash;
        else if (one.size <= kReadable) {
            QFile file(info.filePath());
            // One that cannot be read now is not known, which is not the same as changed.
            if (!file.open(QIODevice::ReadOnly))
                continue;
            one.hash = QString::fromLatin1(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha1).toHex());
        }
        setup.files.insert(path, one);
        count++;
    }
    setup.known = true;
}

namespace {

bool differ(const ConfigFile& a, const ConfigFile& b)
{
    return a.hash.isEmpty() || b.hash.isEmpty() ? a.size != b.size : a.hash != b.hash;
}

}  // namespace

void learnRestless(Setup& now, const Setup& before, double launched)
{
    for (const QString& path : before.restless) {
        if (now.files.contains(path))
            now.restless.insert(path);
    }
    if (launched <= 0)
        return;
    for (auto it = now.files.cbegin(); it != now.files.cend(); ++it) {
        const auto was = before.files.constFind(it.key());
        if (was != before.files.constEnd() && differ(*was, it.value()) && static_cast<double>(it.value().time) >= launched)
            now.restless.insert(it.key());
    }
}

QList<Line> since(const Setup& then, const Setup& now, const QSet<QString>& kept)
{
    QList<Line> out;
    if (!then.known || !now.known)
        return out;
    const auto add = [&out](const char* key, const QString& name, const QString& from, const QString& to, bool back = true) {
        out.append({ QLatin1String(key), name, from, to, {}, back });
    };
    if (then.minecraft != now.minecraft && !then.minecraft.isEmpty())
        add("minecraft", QStringLiteral("Minecraft"), then.minecraft, now.minecraft);
    if (then.loader != now.loader)
        // Another loader means other mods; that is a change of the instance and not one line of it.
        add("loader", Words::tr("Mod loader"), then.loaderName.isEmpty() ? Words::tr("none") : then.loaderName, now.loaderName.isEmpty() ? Words::tr("none") : now.loaderName, false);
    else if (then.loaderVersion != now.loaderVersion && !then.loaderVersion.isEmpty())
        add("loader", then.loaderName, then.loaderVersion, now.loaderVersion);
    if (!then.javaVersion.isEmpty() && !now.javaVersion.isEmpty() && then.javaVersion != now.javaVersion)
        add("java", QStringLiteral("Java"), then.javaVersion, now.javaVersion, QFileInfo::exists(then.javaPath));
    if (then.memory != now.memory && then.memory > 0)
        add("memory", Words::tr("Memory"), memoryWords(then.memory), memoryWords(now.memory));
    if (then.args != now.args)
        add("args", Words::tr("Java arguments"), then.args.isEmpty() ? Words::tr("none") : QString(), now.args.isEmpty() ? Words::tr("none") : QString());
    if (then.boost != now.boost)
        add("boost", Words::tr("Portal's boost"), then.boost ? Words::tr("on") : Words::tr("off"), now.boost ? Words::tr("on") : Words::tr("off"));

    const QString packs = QStringLiteral("options.txt|resourcePacks");
    const QStringList packsThen = packsIn(then.switches.value(packs));
    const QStringList packsNow = packsIn(now.switches.value(packs));
    if (then.switches.contains(packs) && packsThen != packsNow) {
        const auto words = [](const QStringList& list) { return list.isEmpty() ? Words::tr("none") : list.size() == 1 ? list.first() : Words::tr("%1 on").arg(list.size()); };
        const bool same = words(packsThen) == words(packsNow);
        add("packs", Words::tr("Resource packs"), same ? QString() : words(packsThen), same ? QString() : words(packsNow));
    }
    const QString shaderThen = shaderIn(then.switches);
    const QString shaderNow = shaderIn(now.switches);
    if (shaderThen != shaderNow)
        // Only what stood in a file then can be written there again.
        add("shaders", Words::tr("Shaders"), shaderThen.isEmpty() ? Words::tr("off") : shaderThen, shaderNow.isEmpty() ? Words::tr("off") : shaderNow,
            std::any_of(then.switches.keyBegin(), then.switches.keyEnd(), [](const QString& key) { return key.endsWith(QLatin1String("|shaderPack")) || key.endsWith(QLatin1String("|enableShaders")); }));

    Line files{ QStringLiteral("files"), QString(), QString(), QString(), {}, false };
    for (auto it = then.files.cbegin(); it != then.files.cend(); ++it) {
        // Which shaders are on has its own line. What is new since belongs to what is new since.
        if (then.restless.contains(it.key()) || now.restless.contains(it.key()) || it.key() == QLatin1String("config/iris.properties") || it.key() == QLatin1String("config/oculus.properties"))
            continue;
        const auto is = now.files.constFind(it.key());
        if (is != now.files.constEnd() && !differ(it.value(), *is))
            continue;
        files.files.append(it.key());
        files.back |= kept.contains(it.key());
    }
    if (!files.files.isEmpty()) {
        files.name = files.files.size() == 1 ? files.files.first().section(QLatin1Char('/'), -1) : Words::tr("%Ln settings files", nullptr, static_cast<int>(files.files.size()));
        out.append(files);
    }

    // Only a card that was there then; a cable in another screen is not a new driver.
    for (const QString& was : then.drivers) {
        const QString card = was.section(QLatin1Char('|'), 0, 0);
        for (const QString& is : now.drivers) {
            if (is.section(QLatin1Char('|'), 0, 0) == card && is != was) {
                add("driver", Words::tr("Graphics driver"), was.section(QLatin1Char('|'), 1), is.section(QLatin1Char('|'), 1), false);
                break;
            }
        }
    }
    return out;
}

void keepFiles(const QString& gameRoot, const QString& folder, const Setup& setup, const Setup& before)
{
    const QDir game(gameRoot);
    const QDir store(folder);
    QSet<QString> there = keptFiles(folder);
    qint64 room = kKeptInAll;
    for (auto it = setup.files.cbegin(); it != setup.files.cend(); ++it) {
        if (it.value().size > kKeepable || it.value().size > room || setup.restless.contains(it.key()))
            continue;
        room -= it.value().size;
        const QString target = store.filePath(it.key());
        if (there.remove(it.key())) {
            const auto was = before.files.constFind(it.key());
            if (was != before.files.constEnd() && !was->hash.isEmpty() && was->hash == it.value().hash)
                continue;
            QFile::remove(target);
        }
        if (QDir().mkpath(QFileInfo(target).path()))
            QFile::copy(game.filePath(it.key()), target);
    }
    for (const QString& over : std::as_const(there))
        QFile::remove(store.filePath(over));
}

QSet<QString> keptFiles(const QString& folder)
{
    QSet<QString> out;
    const QDir store(folder);
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext())
        out.insert(store.relativeFilePath(it.next()));
    return out;
}

QByteArray withValue(const QByteArray& file, const QString& key, const QString& value)
{
    const Found found = valueOf(file, key.toUtf8());
    if (found.start < 0)
        return file;
    QByteArray out = file;
    out.replace(found.start, found.size, value.toUtf8());
    return out;
}

}  // namespace PlaySetup
