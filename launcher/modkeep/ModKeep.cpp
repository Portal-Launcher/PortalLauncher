// SPDX-License-Identifier: GPL-3.0-only
#include "ModKeep.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QSaveFile>
#include <QThread>
#include <QThreadPool>

#include <algorithm>

#include "GZip.h"
#include "RegionEdit.h"
#include "linkcheck/UpdateFit.h"
#include "linkcheck/ZipWalk.h"
#include "worldspace/Nbt.h"
#include "worldspace/PackTighter.h"
#include "worldspace/Region.h"
#include "worldspace/WorldFiles.h"

namespace ModKeep {

using namespace WorldSpace;

namespace {

const QString FILE_NAME = QStringLiteral("portal-kept/kept.dat");
const QString RECORD = QStringLiteral("portal-mod-spaces.json");

struct Words {
    Q_DECLARE_TR_FUNCTIONS(ModKeep)
};

std::optional<Tag> readDat(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const auto bytes = unpackDat(file.readAll());
    return bytes ? readTree(*bytes) : std::nullopt;
}

bool writeDat(const QString& path, const Tag& root)
{
    const QByteArray bytes = writeTree(root);
    QByteArray packed;
    // Read again before it counts: this is somebody's world.
    if (!GZip::zip(bytes, packed) || unpackDat(packed) != bytes)
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(packed) == packed.size() && file.commit();
}

// A world that came as a download has no lock file yet, and there is no holding it without one. The game makes it just so.
void lockable(const QString& world)
{
    QFile file(QDir(world).filePath(QStringLiteral("session.lock")));
    if (!file.exists() && file.open(QIODevice::WriteOnly))
        file.write("\xE2\x98\x83");
}

// From the world folder, so it still holds when the world is moved.
struct Part {
    QString path;
    bool land = false;
};

QList<Part> partsOf(const QString& world)
{
    QList<Part> out;
    const Content content = contentOf(world);
    const QDir root(world);
    for (const Dimension& dimension : content.dimensions) {
        if (dimension.leftBehind)
            continue;
        for (const RegionFile& file : dimension.land)
            out.append({ root.relativeFilePath(file.path), true });
        const QString folder = dimension.folder.isEmpty() ? QStringLiteral("entities") : dimension.folder + QStringLiteral("/entities");
        for (const QFileInfo& info : QDir(root.filePath(folder)).entryInfoList({ QStringLiteral("r.*.mca") }, QDir::Files))
            out.append({ root.relativeFilePath(info.filePath()), false });
    }
    return out;
}

QStringList playersIn(const QString& world)
{
    QStringList out{ QStringLiteral("level.dat") };
    for (const QString& folder : { QStringLiteral("playerdata"), QStringLiteral("players/data") }) {
        for (const QString& name : QDir(world + QLatin1Char('/') + folder).entryList({ QStringLiteral("*.dat") }, QDir::Files))
            out.append(folder + QLatin1Char('/') + name);
    }
    return out;
}

// What an older look found at the same place stays, unless the same mod is in both: then the newer one is right.
void addKept(Tag* to, Tag fresh, const Spaces& away)
{
    for (auto& [name, list] : fresh.fields) {
        if (list.type != Type::List) {
            to->set(name, list);
            continue;
        }
        Tag& there = to->at(name, Type::List);
        there.of = Type::Compound;
        std::erase_if(there.items, [&away](const Tag& item) { return mentions(item, away); });
        there.items.insert(there.items.end(), list.items.begin(), list.items.end());
    }
}

Tag keepRegion(const QString& path, const Spaces& away, Outcome* out)
{
    Tag chunks = Tag::compound();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        out->unread++;
        return chunks;
    }
    const auto head = RegionHead::read(file);
    if (!head || !file.seek(0)) {
        // An empty one is made now and then, and has nothing in it.
        out->unread += file.size() > 0 ? 1 : 0;
        return chunks;
    }
    const QByteArray region = file.readAll();
    for (int i = 0; i < CHUNKS; i++) {
        const RegionHead::Slot& slot = head->table[static_cast<size_t>(i)];
        if (!slot.there())
            continue;
        const Unpacked chunk = unpackChunk(storedChunk(region, slot));
        if (chunk.state != Unpacked::State::Fine) {
            out->unread++;
            continue;
        }
        if (!mentions(chunk.bytes, away))
            continue;
        const auto tree = readTree(chunk.bytes);
        if (!tree) {
            out->unread++;
            continue;
        }
        Tag kept = keepChunk(*tree, away, &out->count);
        if (!isEmpty(kept))
            chunks.set(QByteArray::number(i), std::move(kept));
    }
    return chunks;
}

QStringList namesIn(const Tag& kept, const Spaces& only)
{
    QStringList out;
    if (const Tag* mods = kept.find("mods")) {
        for (const auto& [space, name] : mods->fields) {
            if (only.contains(space))
                out.append(QString::fromUtf8(name.raw));
        }
    }
    out.removeDuplicates();
    out.sort(Qt::CaseInsensitive);
    return out;
}

}  // namespace

bool hasKept(const QString& world)
{
    return QFileInfo::exists(QDir(world).filePath(FILE_NAME));
}

Outcome keep(const QString& world, const QHash<QByteArray, QString>& away, const std::atomic_bool* stop, const Told& told)
{
    Outcome out;
    const WorldHold hold(world);
    if (!hold.held()) {
        out.busy = true;
        return out;
    }
    const QDir root(world);
    const Spaces spaces(away.keyBegin(), away.keyEnd());
    Tag all = Tag::compound();
    if (hasKept(world)) {
        auto before = readDat(root.filePath(FILE_NAME));
        // It cannot be added to, and writing over it would lose what is in it.
        if (!before) {
            out.failed = true;
            return out;
        }
        all = std::move(*before);
    }
    const QList<Part> parts = partsOf(world);
    std::vector<Tag> found(static_cast<size_t>(parts.size()));
    std::atomic_int next{ 0 };
    std::atomic_int done{ 0 };
    QMutex lock;
    QThreadPool pool;
    const int threads = std::clamp(QThread::idealThreadCount() / 2, 1, 6);
    pool.setMaxThreadCount(threads);
    for (int t = 0; t < threads; t++) {
        pool.start([&] {
            Outcome mine;
            for (int i = next.fetch_add(1); i < parts.size() && !(stop && stop->load()); i = next.fetch_add(1)) {
                found[static_cast<size_t>(i)] = keepRegion(root.filePath(parts.at(i).path), spaces, &mine);
                const int soFar = done.fetch_add(1) + 1;
                if (told)
                    told(static_cast<double>(soFar) / static_cast<double>(parts.size()));
            }
            const QMutexLocker locker(&lock);
            out.count += mine.count;
            out.unread += mine.unread;
        });
    }
    pool.waitForDone();
    if (stop && stop->load()) {
        out.stopped = true;
        return out;
    }
    Tag& regions = all.at("regions", Type::Compound);
    for (qsizetype i = 0; i < parts.size(); i++) {
        for (auto& [index, kept] : found[static_cast<size_t>(i)].fields)
            addKept(&regions.at(parts.at(i).path.toUtf8(), Type::Compound).at(index, Type::Compound), std::move(kept), spaces);
    }
    for (const QString& path : playersIn(world)) {
        if (!QFileInfo::exists(root.filePath(path)))
            continue;
        const auto file = readDat(root.filePath(path));
        if (!file) {
            out.unread++;
            continue;
        }
        Count here;
        Tag kept = keepPlayer(*file, spaces, &here);
        // Whoever plays alone is in level.dat as well as in a file of their own.
        if (path != QLatin1String("level.dat"))
            out.count += here;
        if (!isEmpty(kept))
            addKept(&all.at("players", Type::Compound).at(path.toUtf8(), Type::Compound), std::move(kept), spaces);
    }
    if (regions.fields.empty() && !all.find("players"))
        return out;
    Tag& mods = all.at("mods", Type::Compound);
    for (auto it = away.cbegin(); it != away.cend(); ++it)
        mods.set(it.key(), Tag::text(it.value().toUtf8()));
    out.names = namesIn(all, spaces);
    out.failed = !root.mkpath(QFileInfo(FILE_NAME).path()) || !writeDat(root.filePath(FILE_NAME), all);
    return out;
}

Outcome give(const QString& world, const Spaces& here, const std::atomic_bool* stop)
{
    Outcome out;
    const QDir root(world);
    const WorldHold hold(world);
    if (!hold.held()) {
        out.busy = true;
        return out;
    }
    auto all = readDat(root.filePath(FILE_NAME));
    if (!all) {
        out.failed = true;
        return out;
    }
    Spaces away;
    Spaces back;
    if (const Tag* mods = all->find("mods")) {
        for (const auto& [space, name] : mods->fields)
            (here.contains(space) ? back : away).insert(space);
    }
    if (back.isEmpty())
        return out;
    out.names = namesIn(*all, back);

    if (Tag* regions = all->find("regions")) {
        for (auto& [path, chunks] : regions->fields) {
            if (stop && stop->load()) {
                out.stopped = true;
                return out;
            }
            const QString file = root.filePath(QString::fromUtf8(path));
            const auto place = regionPlace(QFileInfo(file).fileName());
            // Only where this world keeps its land. The file with what was kept can have come with somebody else's world.
            if (!place || !QDir::isRelativePath(QString::fromUtf8(path)) || path.contains("..") || !QFileInfo(QFileInfo(file).path()).isDir())
                continue;
            const bool land = !path.contains("entities/");
            QFile region(file);
            const QByteArray bytes = region.open(QIODevice::ReadOnly) ? region.readAll() : QByteArray();
            region.close();
            const auto head = RegionHead::from(bytes, bytes.size());
            if (!head && (land || !bytes.isEmpty())) {
                // The land was deleted to be made anew: there is no place for it any more.
                if (bytes.isEmpty())
                    chunks.fields.clear();
                else
                    out.unread++;
                continue;
            }
            QHash<int, QByteArray> changed;
            const Tag before = chunks;
            Count count;
            for (auto& [index, kept] : chunks.fields) {
                const int i = index.toInt();
                if (i < 0 || i >= CHUNKS)
                    continue;
                const RegionHead::Slot slot = head ? head->table[static_cast<size_t>(i)] : RegionHead::Slot();
                QByteArray name;
                std::optional<Tag> chunk;
                if (slot.there()) {
                    const Unpacked unpacked = unpackChunk(storedChunk(bytes, slot));
                    chunk = unpacked.state == Unpacked::State::Fine ? readTree(unpacked.bytes, &name) : std::nullopt;
                } else if (!land) {
                    chunk = emptyEntities(kept, place->x * 32 + i % 32, place->z * 32 + i / 32);
                } else {
                    kept = Tag::compound();
                    continue;
                }
                if (!chunk) {
                    out.unread++;
                    continue;
                }
                if (giveChunk(&*chunk, &kept, away, &count))
                    changed.insert(i, writeTree(*chunk, name));
                else if (!isEmpty(kept) && chunk->numberAt("DataVersion") != kept.numberAt("version"))
                    out.unread++;
            }
            if (!changed.isEmpty() && !putChunks(file, changed)) {
                out.unread += static_cast<int>(changed.size());
                chunks = before;
                continue;
            }
            out.count += count;
            std::erase_if(chunks.fields, [](const auto& chunk) { return isEmpty(chunk.second); });
        }
        std::erase_if(regions->fields, [](const auto& region) { return region.second.fields.empty(); });
    }
    if (Tag* players = all->find("players")) {
        for (auto& [path, kept] : players->fields) {
            const QString file = root.filePath(QString::fromUtf8(path));
            if (!playersIn(world).contains(QString::fromUtf8(path)))
                continue;
            auto tree = readDat(file);
            if (!tree) {
                out.unread++;
                continue;
            }
            const Tag before = kept;
            Count count;
            if (givePlayer(&*tree, &kept, away, &count) && !writeDat(file, *tree)) {
                kept = before;
                out.unread++;
                continue;
            }
            if (path != "level.dat")
                out.count += count;
        }
        std::erase_if(players->fields, [](const auto& player) { return isEmpty(player.second); });
    }
    const Tag* regions = all->find("regions");
    const Tag* players = all->find("players");
    if ((!regions || regions->fields.empty()) && (!players || players->fields.empty())) {
        const QString path = root.filePath(FILE_NAME);
        out.failed = !QFile::remove(path);
        root.rmdir(QFileInfo(FILE_NAME).path());
        return out;
    }
    out.failed = !writeDat(root.filePath(FILE_NAME), *all);
    return out;
}

QHash<QByteArray, Space> spacesIn(const QString& modsFolder)
{
    QHash<QByteArray, Space> out;
    const std::function<void(QByteArrayView, int, QHash<QByteArray, int>*)> look = [&look](QByteArrayView zip, int depth, QHash<QByteArray, int>* counts) {
        LinkCheck::walkZip(zip, [&](const LinkCheck::ZipFile& file) {
            if (depth < 3 && file.name.endsWith(QByteArrayView(".jar"))) {
                QByteArray room;
                if (const QByteArrayView inner = file.read(&room); !inner.isEmpty())
                    look(inner, depth + 1, counts);
                return true;
            }
            if (!file.name.startsWith(QByteArrayView("assets/")) || !file.name.endsWith(QByteArrayView(".json")))
                return true;
            const QByteArrayView rest = file.name.sliced(7);
            const qsizetype slash = rest.indexOf('/');
            if (slash <= 0)
                return true;
            const QByteArrayView kind = rest.sliced(slash + 1);
            if (kind.startsWith(QByteArrayView("blockstates/")) || kind.startsWith(QByteArrayView("items/")) || kind.startsWith(QByteArrayView("models/item/")))
                (*counts)[rest.first(slash).toByteArray()]++;
            return true;
        });
    };
    QHash<QByteArray, int> most;
    for (const QFileInfo& info : QDir(modsFolder).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files, QDir::Name)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly) || file.size() == 0)
            continue;
        const uchar* there = file.map(0, file.size());
        const QByteArray copy = there ? QByteArray() : file.readAll();
        QHash<QByteArray, int> counts;
        look(there ? QByteArrayView(there, file.size()) : QByteArrayView(copy), 0, &counts);
        for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
            Space& space = out[it.key()];
            space.files += *it;
            // Mods bring things for each other. It is the one with the most in it whose space it is.
            if (*it > most.value(it.key())) {
                most.insert(it.key(), *it);
                space.jar = info.filePath();
            }
        }
    }
    out.remove("minecraft");
    return out;
}

Looked lookAfter(const QString& instanceRoot, const QString& gameRoot, const QString& modsFolder, const QString& modsMark, const std::atomic_bool* stop,
                 const std::function<void(const QString& world, double done)>& told)
{
    Looked out;
    const QString path = QDir(instanceRoot).filePath(RECORD);
    QFile file(path);
    const QJsonObject before = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
    file.close();
    if (!before.isEmpty() && before.value(QLatin1String("mark")).toString() == modsMark)
        return out;

    const QHash<QByteArray, Space> now = spacesIn(modsFolder);
    const QJsonObject old = before.value(QLatin1String("spaces")).toObject();
    QHash<QByteArray, QString> gone;
    QJsonObject spaces;
    for (auto it = old.begin(); it != old.end(); ++it) {
        const QJsonObject space = it.value().toObject();
        // An addon that is still here can have a handful of files for the mod it is an addon of.
        if (now.value(it.key().toUtf8()).files * 10 < space.value(QLatin1String("files")).toInt())
            gone.insert(it.key().toUtf8(), space.value(QLatin1String("name")).toString());
    }
    Spaces here;
    for (auto it = now.cbegin(); it != now.cend(); ++it) {
        if (gone.contains(it.key()))
            continue;
        here.insert(it.key());
        // The name is asked for now: once the mod is gone there is nobody to ask.
        const QJsonObject known = old.value(QString::fromUtf8(it.key())).toObject();
        const QString jar = QFileInfo(it->jar).fileName();
        const QString name = known.value(QLatin1String("jar")).toString() == jar ? known.value(QLatin1String("name")).toString() : LinkCheck::titleOf(it->jar);
        spaces.insert(QString::fromUtf8(it.key()), QJsonObject{ { QStringLiteral("files"), it->files }, { QStringLiteral("jar"), jar }, { QStringLiteral("name"), name } });
    }

    bool again = false;
    Count kept;
    Count given;
    QStringList keptOf;
    QStringList givenOf;
    const auto amount = [](const Count& count) {
        QStringList parts;
        if (count.blocks > 0)
            parts.append(Words::tr("%Ln blocks", "", count.blocks));
        if (count.things > 0)
            parts.append(Words::tr("%Ln items", "", count.things));
        if (count.creatures > 0)
            parts.append(Words::tr("%Ln creatures", "", count.creatures));
        return parts.join(QStringLiteral(", "));
    };
    for (const QFileInfo& info : QDir(QDir(gameRoot).filePath(QStringLiteral("saves"))).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString world = info.filePath();
        const QString name = info.fileName();
        if (stop && stop->load())
            return out;
        if (!QFileInfo::exists(world + QStringLiteral("/level.dat")))
            continue;
        if (hasKept(world) || !gone.isEmpty())
            lockable(world);
        if (hasKept(world)) {
            const Outcome done = give(world, here, stop);
            if (done.count.any()) {
                given += done.count;
                givenOf += done.names;
                out.reports.append({ Words::tr("Put back into %1: %2 (%3)").arg(name, amount(done.count), done.names.join(QStringLiteral(", "))) });
            }
            if (done.failed || done.busy || (done.unread > 0 && !done.names.isEmpty()))
                out.reports.append({ Words::tr("Not everything could be put back into %1. What is left stays kept in the world folder.").arg(name), true });
            again = again || done.busy;
        }
        if (gone.isEmpty())
            continue;
        const Outcome done = keep(world, gone, stop, [&told, &name](double share) {
            if (told)
                told(name, share);
        });
        if (done.stopped)
            return out;
        if (done.count.any() && !done.failed) {
            kept += done.count;
            keptOf += done.names;
            out.reports.append({ Words::tr("Kept from %1: %2 (%3)").arg(name, amount(done.count), done.names.join(QStringLiteral(", "))) });
        }
        if (done.failed || done.busy || done.unread > 0)
            out.reports.append({ Words::tr("Not everything in %1 could be kept. Blocks and items of removed mods may be lost there.").arg(name), true });
        again = again || done.busy || done.failed;
    }
    const auto some = [](QStringList names) {
        names.removeDuplicates();
        names.sort(Qt::CaseInsensitive);
        return names.size() > 2 ? Words::tr("%1 and %Ln other mods", "", static_cast<int>(names.size()) - 1).arg(names.first()) : names.join(QStringLiteral(", "));
    };
    if (given.any()) {
        out.headline = Words::tr("%1 is back in your worlds").arg(some(givenOf));
        out.detail = Words::tr("Put back: %1.").arg(amount(given));
    } else if (kept.any()) {
        out.headline = Words::tr("Kept what %1 left in your worlds").arg(some(keptOf));
        out.detail = Words::tr("%1. Add the mod again to get it back.").arg(amount(kept));
    }
    // A world that was in use is looked at with the next start, so this one does not count as seen.
    if (again)
        return out;
    QSaveFile save(path);
    if (save.open(QIODevice::WriteOnly)) {
        save.write(QJsonDocument(QJsonObject{ { QStringLiteral("mark"), modsMark }, { QStringLiteral("spaces"), spaces } }).toJson(QJsonDocument::Compact));
        save.commit();
    }
    return out;
}

}  // namespace ModKeep
