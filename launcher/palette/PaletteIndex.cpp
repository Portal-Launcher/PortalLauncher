// SPDX-License-Identifier: GPL-3.0-only
#include "PaletteIndex.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>
#include <utility>

#include "home/HomeScan.h"
#include "minecraft/World.h"

namespace Portal::Palette {

namespace {

qint64 changedAt(const QFileInfo& info)
{
    return info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0;
}

// A TOML string value: "basic" with backslash escapes, or 'literal' taken as it is.
QString tomlValue(const QString& text, const QString& key)
{
    static const QRegularExpression line(QStringLiteral("^\\s*([A-Za-z0-9_-]+)\\s*=\\s*(?:\"((?:[^\"\\\\]|\\\\.)*)\"|'([^']*)')"),
                                         QRegularExpression::MultilineOption);
    auto it = line.globalMatch(text);
    while (it.hasNext()) {
        const auto match = it.next();
        if (match.captured(1) != key)
            continue;
        if (match.hasCaptured(3))
            return match.captured(3);
        QString value = match.captured(2);
        value.replace(QStringLiteral("\\\""), QStringLiteral("\""));
        value.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
        return value;
    }
    return {};
}

void addItem(QList<Item>& items, Item item, const QString& extra = QString())
{
    item.hay = (item.name + QLatin1Char(' ') + extra).toLower().simplified();
    items.append(item);
}

}  // namespace

QString modFileTitle(const QString& fileName, bool* off)
{
    QString name = fileName;
    const bool disabled = name.endsWith(QLatin1String(".disabled"), Qt::CaseInsensitive);
    if (disabled)
        name.chop(9);
    if (name.endsWith(QLatin1String(".jar"), Qt::CaseInsensitive) || name.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive))
        name.chop(4);
    if (off)
        *off = disabled;
    return name;
}

QString withoutVersion(const QString& title)
{
    // From the first part that begins like a version: "-0.6.0+mc1.21", " v3", "_1.21.1", "-mc1.20".
    static const QRegularExpression version(QStringLiteral("[-_+ .\\[(]+(?:v|mc)?\\d.*$"), QRegularExpression::CaseInsensitiveOption);
    QString name = title.toLower();
    if (const auto at = version.match(name); at.hasMatch() && at.capturedStart() > 0)
        name.truncate(at.capturedStart());
    return name.replace(QLatin1Char('-'), QLatin1Char(' ')).replace(QLatin1Char('_'), QLatin1Char(' ')).simplified();
}

IndexEntry parseIndexFile(const QString& text)
{
    // Only what stands before the first table: [download] and [update] have keys of their own.
    const qsizetype table = text.indexOf(QRegularExpression(QStringLiteral("^\\s*\\["), QRegularExpression::MultilineOption));
    const QString head = table < 0 ? text : text.left(table);
    return { tomlValue(head, QStringLiteral("name")), tomlValue(head, QStringLiteral("filename")) };
}

InstanceScan scanInstance(const QString& gameRoot, const InstanceScan* cached)
{
    struct Save {
        QFileInfo dir;
        qint64 changed;
    };
    QList<Save> saves;
    QString stamp;

    const QDir savesDir(gameRoot + QStringLiteral("/saves"));
    const QFileInfoList folders = savesDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name);
    for (const QFileInfo& dir : folders) {
        const QFileInfo level(dir.filePath() + QStringLiteral("/level.dat"));
        if (!level.exists())
            continue;
        const qint64 changed = level.lastModified().toMSecsSinceEpoch();
        saves.append({ dir, changed });
        stamp += dir.fileName() + QLatin1Char('|') + QString::number(changed) + QLatin1Char(';');
    }

    const QFileInfo serversFile(gameRoot + QStringLiteral("/servers.dat"));
    static const struct {
        Item::Kind kind;
        const char* folder;
        const char* ending;
        int most;
        bool folders;  // one that was unpacked is a pack as well
    } files[] = { { Item::Mod, "mods", "*.jar", modsPerInstance, false },
                  { Item::ResourcePack, "resourcepacks", "*.zip", packsPerInstance, true },
                  { Item::ShaderPack, "shaderpacks", "*.zip", packsPerInstance, true } };
    // A folder's own time moves when something is added to it, removed from it or renamed in it.
    stamp += QStringLiteral("servers|%1").arg(changedAt(serversFile));
    for (const auto& kind : files) {
        const QString folder = gameRoot + QLatin1Char('/') + QLatin1String(kind.folder);
        stamp += QStringLiteral(";%1|%2|%3").arg(QLatin1String(kind.folder)).arg(changedAt(QFileInfo(folder))).arg(changedAt(QFileInfo(folder + QStringLiteral("/.index"))));
    }

    if (cached && cached->stamp == stamp)
        return *cached;

    InstanceScan out;
    out.stamp = stamp;

    std::stable_sort(saves.begin(), saves.end(), [](const Save& a, const Save& b) { return a.changed > b.changed; });
    QList<Item> worlds;
    for (int i = 0; i < saves.size() && i < worldsPerInstance; i++) {
        World world(saves[i].dir);
        world.loadMetadata();
        if (!world.isValid())
            continue;
        Item item;
        item.kind = Item::World;
        item.name = world.name();
        item.key = world.folderName();
        item.when = world.lastPlayed().isValid() ? world.lastPlayed().toMSecsSinceEpoch() : saves[i].changed;
        // The folder is searched too: it is what people see in a file manager.
        addItem(worlds, item, item.key == item.name ? QString() : item.key);
    }
    std::stable_sort(worlds.begin(), worlds.end(), [](const Item& a, const Item& b) { return a.when > b.when; });
    out.items += worlds;

    if (serversFile.exists()) {
        for (const Home::ServerEntry& server : Home::readServers(serversFile.filePath())) {
            Item item;
            item.kind = Item::Server;
            item.name = server.name;
            item.key = server.address;
            addItem(out.items, item, server.address == server.name ? QString() : server.address);
        }
    }

    for (const auto& kind : files) {
        const QDir folder(gameRoot + QLatin1Char('/') + QLatin1String(kind.folder));
        if (!folder.exists())
            continue;
        // The index says what a file is called as a mod; without one the file name is all there is.
        QHash<QString, QString> names;
        const QDir index(folder.filePath(QStringLiteral(".index")));
        const QStringList indexFiles = index.entryList({ QStringLiteral("*.pw.toml") }, QDir::Files, QDir::Name);
        for (const QString& name : indexFiles) {
            QFile file(index.filePath(name));
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const IndexEntry entry = parseIndexFile(QString::fromUtf8(file.read(64 * 1024)));
            if (!entry.name.isEmpty() && !entry.fileName.isEmpty())
                names.insert(entry.fileName, entry.name);
        }

        const QString ending = QLatin1String(kind.ending);
        QStringList there = folder.entryList({ ending, ending + QStringLiteral(".disabled") }, QDir::Files, QDir::Name | QDir::IgnoreCase);
        if (kind.folders)
            there += folder.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase).filter(QRegularExpression(QStringLiteral("^[^.]")));
        int taken = 0;
        for (const QString& fileName : std::as_const(there)) {
            if (taken++ >= kind.most)
                break;
            Item item;
            item.kind = kind.kind;
            item.key = fileName;
            const QString title = modFileTitle(fileName, &item.off);
            const QString jar = item.off ? fileName.left(fileName.size() - 9) : fileName;
            item.name = names.value(jar, title);
            item.same = names.contains(jar) ? item.name.toLower().simplified() : withoutVersion(title);
            addItem(out.items, item, item.name == title ? QString() : title);
        }
    }
    return out;
}

QStringList words(const QString& text)
{
    return text.toLower().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
}

int score(const QString& hay, const QStringList& words)
{
    int total = 0;
    for (const QString& word : words) {
        const qsizetype at = hay.indexOf(word);
        if (at < 0)
            return -1;
        total += at == 0 ? 3 : hay.at(at - 1) == QLatin1Char(' ') ? 2 : 1;
    }
    return total;
}

QList<Hit> find(const QStringList& order, const QHash<QString, InstanceScan>& scans, Item::Kind kind, const QStringList& words, int limit)
{
    QList<Hit> best;
    if (limit <= 0 || words.isEmpty())
        return best;
    // The same mod in many instances is one answer: the instance played last has it, and the rest are counted.
    QHash<QString, Hit> once;
    QHash<QString, QString> lastIn;
    QStringList met;
    for (const QString& id : order) {
        const auto scan = scans.constFind(id);
        if (scan == scans.cend())
            continue;
        for (int i = 0; i < scan->items.size(); i++) {
            const Item& item = scan->items.at(i);
            if (item.kind != kind)
                continue;
            const int s = score(item.hay, words);
            if (s < 0)
                continue;
            if (!item.same.isEmpty()) {
                const auto known = once.find(item.same);
                if (known == once.end()) {
                    once.insert(item.same, Hit{ id, i, s });
                    met.append(item.same);
                } else {
                    known->instances += lastIn.value(item.same) == id ? 0 : 1;
                    known->score = std::max(known->score, s);
                }
                lastIn.insert(item.same, id);
                continue;
            }
            if (best.size() == limit && s <= best.last().score)
                continue;
            // Behind everything that is at least as good: what was found first stays in front.
            qsizetype place = best.size();
            while (place > 0 && best.at(place - 1).score < s)
                place--;
            best.insert(place, Hit{ id, i, s });
            if (best.size() > limit)
                best.removeLast();
        }
    }
    for (const QString& name : std::as_const(met))
        best.append(once.value(name));
    std::stable_sort(best.begin(), best.end(), [](const Hit& a, const Hit& b) { return a.score > b.score; });
    return best.mid(0, limit);
}

}  // namespace Portal::Palette
