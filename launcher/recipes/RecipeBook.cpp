// SPDX-License-Identifier: GPL-3.0-only
#include "RecipeBook.h"

#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <QThreadPool>

#include <algorithm>
#include <array>
#include <mutex>
#include <optional>

#include "JarReader.h"

namespace Recipes {

namespace {

// Goes up whenever a file is read differently, so what is on the disk is read again.
constexpr quint32 WRITTEN = 1;

// "item.create.shaft" for "create:shaft".
QByteArray keyOf(const char* kind, const QByteArray& thing)
{
    QByteArray path = thing;
    path.replace('/', '.');
    path.replace(':', '.');
    return QByteArray(kind) + '.' + path;
}

// Changes whenever the file does, or anything in the folder.
QByteArray stampOf(const QString& path)
{
    const QFileInfo info(path);
    if (!info.exists())
        return {};
    if (!info.isDir())
        return QByteArray::number(info.size()) + '-' + QByteArray::number(info.lastModified().toMSecsSinceEpoch());
    qint64 size = 0;
    qint64 latest = 0;
    int files = 0;
    const auto add = [&](const QFileInfo& file) {
        size += file.size();
        latest = std::max(latest, file.lastModified().toMSecsSinceEpoch());
        files++;
    };
    QDirIterator all(path, QDir::Files, QDirIterator::Subdirectories);
    while (all.hasNext()) {
        all.next();
        add(all.fileInfo());
    }
    return QByteArray::number(size) + '-' + QByteArray::number(latest) + '-' + QByteArray::number(files);
}

struct Source {
    QString path;
    QByteArray stamp;
    int world = -1;
    bool mod = false;
    std::optional<QByteArray> kept;  // as it is in the cache
    JarRead read;
};

QHash<QString, std::pair<QByteArray, QByteArray>> readCache(const QString& file, const QByteArray& settings)
{
    QHash<QString, std::pair<QByteArray, QByteArray>> out;
    QFile from(file);
    if (!from.open(QIODevice::ReadOnly))
        return out;
    QDataStream in(&from);
    quint32 written = 0;
    quint32 count = 0;
    QByteArray was;
    in >> written >> was >> count;
    if (written != WRITTEN || was != settings)
        return out;
    for (quint32 i = 0; i < count; i++) {
        QString path;
        QByteArray stamp, bytes;
        in >> path >> stamp >> bytes;
        if (in.status() != QDataStream::Ok)
            break;
        out.insert(path, { stamp, bytes });
    }
    return out;
}

}  // namespace

// Turns what the files say into one book with numbers in place of names.
class Book::Builder : public Conditions::Known {
   public:
    Builder(Book* book, bool sure, bool modsOnly) : m_book(book), m_sure(sure), m_modsOnly(modsOnly) {}

    int number(const QByteArray& thing)
    {
        const auto known = m_book->m_numbers.constFind(thing);
        if (known != m_book->m_numbers.cend())
            return *known;
        const int number = static_cast<int>(m_book->m_things.size());
        m_book->m_things.append(thing);
        m_book->m_numbers.insert(thing, number);
        return number;
    }

    // The later one wins, like in the game.
    void learn(Source& source)
    {
        for (auto it = source.read.mods.cbegin(); it != source.read.mods.cend(); ++it)
            m_book->m_mods.insert(it.key(), it.value());
        for (const QByteArray& item : std::as_const(source.read.items))
            m_items.insert(item);
        m_names.insert(source.read.names);
        m_book->m_parts += source.read.parts;
        if (m_modsOnly && source.mod) {
            m_brought += source.read.items;
            for (const Found& found : std::as_const(source.read.recipes))
                m_theirs.insert(found.id);
        }
        for (const Tagged& tag : std::as_const(source.read.tags)) {
            QList<int>& values = m_book->m_tags[number(tag.tag)];
            if (tag.replace)
                values.clear();
            for (const QByteArray& value : tag.values) {
                const int one = number(value);
                if (!values.contains(one))
                    values.append(one);
            }
        }
        for (Found& found : source.read.recipes) {
            // A world's own recipes are beside the others: in the next world those still go.
            const QByteArray key = source.world < 0 ? found.id : QByteArray::number(source.world) + '|' + found.id;
            const auto was = m_places.constFind(key);
            if (was != m_places.cend()) {
                m_found[*was] = { std::move(found), source.world };
            } else {
                m_places.insert(key, static_cast<int>(m_found.size()));
                m_found.append({ std::move(found), source.world });
            }
        }
    }

    void learnNames(const QByteArray& json) { readNames(json, &m_names); }

    void finish()
    {
        for (const auto& [found, world] : std::as_const(m_found)) {
            if (found.state == State::Nothing || !Conditions::mayHold(found.recipe.when, *this))
                continue;
            if (found.state == State::Unreadable) {
                m_book->m_unreadable++;
                continue;
            }
            add(found, world);
        }
        for (auto it = m_book->m_tags.cbegin(); it != m_book->m_tags.cend(); ++it) {
            for (const int one : it.value())
                m_book->m_inTags[one].append(it.key());
        }
        if (m_modsOnly) {
            // Models are also made for parts of a block and for what a machine is doing. Only what has a name is an item.
            m_brought.removeIf([this](const QByteArray& item) { return !m_names.contains(keyOf("item", item)) && !m_names.contains(keyOf("block", item)); });
            for (const QByteArray& item : std::as_const(m_brought))
                number(item);
        }
        names();
        list();
    }

    Conditions::Truth mod(const QByteArray& id) const override { return m_book->m_mods.contains(id) ? Conditions::Truth::Yes : Conditions::Truth::No; }
    Conditions::Truth tag(const QByteArray& id) const override
    {
        // Asked for every recipe there is, and there are far fewer tags than those.
        if (const auto known = m_asked.constFind(id); known != m_asked.cend())
            return *known;
        QList<int> all;
        QSet<int> seen;
        const int tag = m_book->find("#" + id);
        if (tag >= 0)
            m_book->allIn(tag, &all, &seen);
        const bool any = std::any_of(all.cbegin(), all.cend(), [this](int one) { return item(m_book->thing(one)) != Conditions::Truth::No; });
        // Without the game's or the loader's own jar their tags aren't known, and then an empty one says nothing.
        return *m_asked.insert(id, any ? Conditions::Truth::Yes : m_sure ? Conditions::Truth::No : Conditions::Truth::Maybe);
    }
    Conditions::Truth item(const QByteArray& id) const override
    {
        if (m_items.contains(id))
            return Conditions::Truth::Yes;
        return m_book->m_mods.contains(id.first(std::max<qsizetype>(0, id.indexOf(':')))) ? Conditions::Truth::Maybe : Conditions::Truth::No;
    }

   private:
    void add(const Found& found, int world)
    {
        const Recipe& recipe = found.recipe;
        Entry entry;
        // What it makes has to be there, or a mod is missing that the recipe was for.
        for (const Slot& slot : recipe.out) {
            if (std::all_of(slot.cbegin(), slot.cend(), [this](const Stack& stack) { return gone(stack.thing); }))
                return;
        }
        for (const Slot& slot : recipe.in) {
            if (!slot.isEmpty() && std::all_of(slot.cbegin(), slot.cend(), [this](const Stack& stack) { return gone(stack.thing); }))
                return;
        }
        entry.id = number(found.id);
        entry.type = number(recipe.type);
        entry.world = world;
        entry.kind = recipe.kind;
        entry.width = recipe.width;
        entry.height = recipe.height;
        entry.ticks = recipe.ticks;
        entry.experience = recipe.experience;
        entry.from = static_cast<int>(m_book->m_words.size());
        entry.in = static_cast<int>(recipe.in.size());
        entry.out = static_cast<int>(recipe.out.size());
        const int mine = static_cast<int>(m_book->m_recipes.size());
        const bool theirs = m_theirs.contains(found.id);
        m_book->m_ofMods += theirs ? 1 : 0;
        const auto put = [&](const QList<Slot>& places, QHash<int, QList<int>>* to) {
            for (const Slot& slot : places) {
                m_book->m_words.append(static_cast<int>(slot.size()));
                for (const Stack& stack : slot) {
                    const int thing = number(stack.thing);
                    m_book->m_words << thing << stack.count << stack.percent;
                    QList<int>& all = (*to)[thing];
                    if (all.isEmpty() || all.constLast() != mine)
                        all.append(mine);
                }
            }
        };
        put(recipe.in, &m_book->m_used);
        put(recipe.out, &m_book->m_made);
        if (theirs) {
            for (const Slot& slot : recipe.out) {
                for (const Stack& stack : slot)
                    m_madeByThem.insert(number(stack.thing));
            }
        }
        m_book->m_recipes.append(entry);
    }

    // Of a mod that isn't there, or a tag nobody has anything in.
    bool gone(const QByteArray& thing) const
    {
        if (thing.startsWith("~#"))
            return false;
        if (thing.startsWith('#'))
            return tag(thing.sliced(1)) == Conditions::Truth::No;
        return item(thing.startsWith('~') ? thing.sliced(1) : thing) == Conditions::Truth::No;
    }

    void names()
    {
        for (int i = 0; i < m_book->m_things.size(); i++) {
            const QByteArray thing = m_book->m_things.at(i);
            if (thing.contains('#'))
                continue;
            static const QList<const char*> ITEMS{ "item", "block" };
            static const QList<const char*> FLUIDS{ "fluid_type", "fluid", "block" };
            const bool fluid = thing.startsWith('~');
            for (const char* kind : fluid ? FLUIDS : ITEMS) {
                const QString name = m_names.value(keyOf(kind, fluid ? thing.sliced(1) : thing));
                if (!name.isEmpty() && !name.contains(QLatin1Char('%'))) {
                    m_book->m_names.insert(i, plain(name));
                    break;
                }
            }
        }
    }

    // Without the colours some mods write into a name.
    static QString plain(const QString& name)
    {
        QString out;
        for (qsizetype i = 0; i < name.size(); i++) {
            if (name.at(i) == QChar(0xA7))
                i++;
            else
                out.append(name.at(i));
        }
        return out.simplified();
    }

    void list()
    {
        QSet<int> all;
        const auto take = [&](const QHash<int, QList<int>>& from) {
            for (auto it = from.cbegin(); it != from.cend(); ++it) {
                if (!m_book->thing(it.key()).contains('#')) {
                    all.insert(it.key());
                    continue;
                }
                QList<int> things;
                QSet<int> seen;
                m_book->allIn(it.key(), &things, &seen);
                for (const int one : std::as_const(things)) {
                    if (!gone(m_book->thing(one)))
                        all.insert(one);
                }
            }
        };
        take(m_book->m_made);
        take(m_book->m_used);
        for (const QByteArray& item : std::as_const(m_brought))
            all.insert(m_book->find(item));
        m_book->m_here = all;
        if (m_modsOnly) {
            QSet<int> brought;
            for (const QByteArray& item : std::as_const(m_brought))
                brought.insert(m_book->find(item));
            // A mod or data pack without items of its own may still have new ways to make the game's.
            all.intersect(brought.isEmpty() ? m_madeByThem : brought);
        }
        m_book->m_listed = all.values();
        QCollator collator;
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        collator.setNumericMode(true);
        std::vector<std::pair<QCollatorSortKey, int>> keys;
        keys.reserve(static_cast<size_t>(m_book->m_listed.size()));
        for (const int one : std::as_const(m_book->m_listed))
            keys.emplace_back(collator.sortKey(m_book->name(one)), one);
        // A few have a name made of signs, as a joke or a spell. Those aren't what a list should begin with.
        const auto odd = [this](int one) { return !m_book->name(one).isEmpty() && !m_book->name(one).at(0).isLetterOrNumber(); };
        const auto odds = std::stable_partition(keys.begin(), keys.end(), [&odd](const auto& key) { return !odd(key.second); });
        const auto before = [](const auto& a, const auto& b) {
            const int order = a.first.compare(b.first);
            return order != 0 ? order < 0 : a.second < b.second;
        };
        std::sort(keys.begin(), odds, before);
        std::sort(odds, keys.end(), before);
        for (size_t i = 0; i < keys.size(); i++)
            m_book->m_listed[static_cast<qsizetype>(i)] = keys[i].second;
        m_book->m_folded.reserve(m_book->m_listed.size());
        for (const int one : std::as_const(m_book->m_listed))
            m_book->m_folded.append(m_book->name(one).toCaseFolded());
    }

    Book* m_book;
    bool m_sure;
    bool m_modsOnly;
    QList<QByteArray> m_brought;
    QSet<QByteArray> m_theirs;  // recipes
    QSet<int> m_madeByThem;
    QSet<QByteArray> m_items;
    mutable QHash<QByteArray, Conditions::Truth> m_asked;
    QHash<QByteArray, QString> m_names;
    QHash<QByteArray, int> m_places;
    QList<std::pair<Found, int>> m_found;
};

std::shared_ptr<Book> Book::open(const Places& places, const QString& cacheFile, const std::atomic_bool* stop, const std::function<void(int, int)>& done)
{
    const auto stopped = [stop] { return stop && stop->load(std::memory_order_relaxed); };
    std::vector<Source> sources;
    const auto want = [&](const QString& path, int world, bool mod = false) {
        if (const QByteArray stamp = path.isEmpty() ? QByteArray() : stampOf(path); !stamp.isEmpty())
            sources.push_back({ path, stamp, world, mod, {}, {} });
    };
    want(places.gameJar, -1);
    want(places.loaderJar, -1);
    for (const QString& mod : places.mods)
        want(mod, -1, true);
    for (const QString& pack : places.packs)
        want(pack, -1);
    const auto book = std::make_shared<Book>();
    for (const auto& [name, packs] : places.worlds) {
        book->m_worlds.append(name);
        for (const QString& pack : packs)
            want(pack, static_cast<int>(book->m_worlds.size()) - 1);
    }

    const QByteArray settings = places.language.toUtf8() + (places.newLayout ? "/new" : "/old");
    const auto cache = readCache(cacheFile, settings);
    std::atomic_int through{ 0 };
    std::atomic_int fresh{ 0 };
    std::mutex telling;
    QThreadPool pool;
    // The disk is the slow part, and the player is still using the PC.
    pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() - 2, 2, 8));
    for (Source& source : sources) {
        pool.start([&] {
            if (stopped())
                return;
            if (const auto kept = cache.constFind(source.path); kept != cache.cend() && kept->first == source.stamp) {
                QDataStream in(kept->second);
                in >> source.read;
                if (in.status() == QDataStream::Ok)
                    source.kept = kept->second;
                else
                    source.read = {};
            }
            if (!source.kept) {
                source.read = readSource(source.path, places.newLayout, places.language, stop);
                fresh++;
                if (!stopped()) {
                    QByteArray bytes;
                    QDataStream out(&bytes, QIODevice::WriteOnly);
                    out << source.read;
                    source.kept = bytes;
                }
            }
            const int now = ++through;
            if (done) {
                const std::lock_guard locked(telling);
                done(now, static_cast<int>(sources.size()));
            }
        });
    }
    pool.waitForDone();
    if (stopped())
        return nullptr;
    book->m_fresh = fresh;
    if (fresh > 0 || cache.size() != static_cast<qsizetype>(sources.size())) {
        QDir().mkpath(QFileInfo(cacheFile).absolutePath());
        if (QSaveFile to(cacheFile); to.open(QIODevice::WriteOnly)) {
            QDataStream out(&to);
            out << WRITTEN << settings << static_cast<quint32>(sources.size());
            for (const Source& source : sources)
                out << source.path << source.stamp << *source.kept;
            to.commit();
        }
    }

    const auto missing = [](const QString& jar) { return !QFileInfo(jar).isFile(); };
    // Other mods would fill some of the tags, so with one mod alone an empty one says nothing either.
    const bool sure = !places.modsOnly && !missing(places.gameJar) && (places.loaderJar.isEmpty() || !missing(places.loaderJar));
    Builder builder(book.get(), sure, places.modsOnly);
    book->m_mods.insert("minecraft", QStringLiteral("Minecraft"));
    if (!places.loader.isEmpty())
        book->m_mods.insert(places.loader.toUtf8(), {});
    for (Source& source : sources) {
        if (stopped())
            return nullptr;
        builder.learn(source);
        source.read = {};
        source.kept.reset();
    }
    if (places.language != QLatin1String("en_us") && !places.assetsIndex.isEmpty()) {
        if (QFile index(places.assetsIndex); index.open(QIODevice::ReadOnly)) {
            const QJsonObject objects = QJsonDocument::fromJson(index.readAll()).object().value(QLatin1String("objects")).toObject();
            const QString hash = objects.value(QStringLiteral("minecraft/lang/%1.json").arg(places.language)).toObject().value(QLatin1String("hash")).toString();
            if (QFile names(QDir(places.assetsObjects).filePath(hash.first(std::min<qsizetype>(2, hash.size())) + QLatin1Char('/') + hash)); !hash.isEmpty() && names.open(QIODevice::ReadOnly))
                builder.learnNames(names.readAll());
        }
    }
    builder.finish();
    return stopped() ? nullptr : book;
}

// "oak_planks" as words, for what has no name of its own.
QString Book::written(int number) const
{
    QString text = QString::fromUtf8(m_things.value(number));
    text = text.sliced(text.indexOf(QLatin1Char(':')) + 1).section(QLatin1Char('/'), -1);
    text.replace(QLatin1Char('_'), QLatin1Char(' '));
    bool start = true;
    for (QChar& c : text) {
        if (start)
            c = c.toUpper();
        start = c == QLatin1Char(' ');
    }
    return text;
}

QString Book::name(int number) const
{
    const auto known = m_names.constFind(number);
    return known != m_names.cend() ? *known : written(number);
}

QString Book::nameOf(const QByteArray& thing) const
{
    return name(find(thing));
}

QString Book::ownerOf(const QByteArray& thing) const
{
    QByteArray space = thing.first(std::max<qsizetype>(0, thing.indexOf(':')));
    while (space.startsWith('~') || space.startsWith('#'))
        space.remove(0, 1);
    const QString name = m_mods.value(space);
    return name.isEmpty() ? QString::fromUtf8(space) : name;
}

QList<int> Book::search(const QString& text) const
{
    const QString all = text.simplified().toCaseFolded();
    if (all.isEmpty())
        return m_listed;
    QStringList words = all.split(QLatin1Char(' '));
    // "@create shaft": only what that mod has.
    QStringList owners;
    words.removeIf([&owners](const QString& word) {
        if (!word.startsWith(QLatin1Char('@')))
            return false;
        if (word.size() > 1)
            owners.append(word.sliced(1));
        return true;
    });
    const QString wanted = words.join(QLatin1Char(' '));
    std::array<QList<int>, 4> out;
    for (qsizetype i = 0; i < m_listed.size(); i++) {
        const QString& name = m_folded.at(i);
        const int number = m_listed.at(i);
        if (!owners.isEmpty()) {
            const QByteArray& thing = m_things.at(number);
            QString owner = (ownerOf(thing) + QLatin1Char(' ') + QString::fromUtf8(thing.first(std::max<qsizetype>(0, thing.indexOf(':'))))).toCaseFolded();
            const QString close = QString(owner).remove(QLatin1Char(' '));
            if (!std::all_of(owners.cbegin(), owners.cend(), [&](const QString& word) { return owner.contains(word) || close.contains(word); }))
                continue;
        }
        if (words.isEmpty() || name == wanted) {
            out[0].append(number);
            continue;
        }
        if (!std::all_of(words.cbegin(), words.cend(), [&name](const QString& word) { return name.contains(word); })) {
            // By the id as well, which is what guides and commands use.
            if (wanted.size() > 2 && m_things.at(number).contains(QString(wanted).replace(QLatin1Char(' '), QLatin1Char('_')).toUtf8()))
                out[3].append(number);
            continue;
        }
        const bool word = name.startsWith(wanted) || name.contains(QLatin1Char(' ') + wanted);
        out[name.startsWith(wanted) ? 1 : word ? 2 : 3].append(number);
    }
    // A short name is nearer to what was typed: "Oak Planks" before "Oak Planks Vertical Slab".
    std::stable_sort(out[1].begin(), out[1].end(), [this](int a, int b) { return name(a).size() < name(b).size(); });
    return out[0] + out[1] + out[2] + out[3];
}

void Book::allIn(int tag, QList<int>* to, QSet<int>* seen) const
{
    if (seen->contains(tag))
        return;
    seen->insert(tag);
    const auto values = m_tags.constFind(tag);
    if (values == m_tags.cend())
        return;
    for (const int one : *values) {
        if (m_things.at(one).contains('#')) {
            allIn(one, to, seen);
        } else if (!seen->contains(one)) {
            seen->insert(one);
            to->append(one);
        }
    }
}

QList<QByteArray> Book::inTag(const QByteArray& tag) const
{
    QList<int> all;
    QSet<int> seen;
    allIn(find(tag), &all, &seen);
    QList<QByteArray> out;
    for (const int one : std::as_const(all)) {
        if (m_here.contains(one))
            out.append(m_things.at(one));
    }
    return out;
}

QList<QByteArray> Book::choices(const Slot& slot) const
{
    QList<QByteArray> out;
    for (const Stack& stack : slot) {
        const QList<QByteArray> all = stack.thing.contains('#') ? inTag(stack.thing) : QList<QByteArray>{ stack.thing };
        for (const QByteArray& one : all) {
            if (!out.contains(one))
                out.append(one);
        }
    }
    return out;
}

namespace {

// The recipes of a thing and of every tag it is in, each once.
QList<int> through(int number, const QHash<int, QList<int>>& recipes, const QHash<int, QList<int>>& tags)
{
    QSet<int> seen{ number };
    QList<int> open{ number };
    QSet<int> all;
    while (!open.isEmpty()) {
        const int one = open.takeLast();
        const QList<int> found = recipes.value(one);
        all.unite(QSet<int>(found.cbegin(), found.cend()));
        for (const int tag : tags.value(one)) {
            if (!seen.contains(tag)) {
                seen.insert(tag);
                open.append(tag);
            }
        }
    }
    return all.values();
}

}  // namespace

QList<int> Book::madeBy(int number) const
{
    // A mod may say that it gives whatever has a tag.
    QList<int> out = through(number, m_made, m_inTags);
    std::sort(out.begin(), out.end(), [this](int a, int b) { return std::pair(m_recipes.at(a).kind, a) < std::pair(m_recipes.at(b).kind, b); });
    return out;
}

QList<int> Book::usedIn(int number) const
{
    QList<int> out = through(number, m_used, m_inTags);
    std::sort(out.begin(), out.end(), [this](int a, int b) { return std::pair(m_recipes.at(a).kind, a) < std::pair(m_recipes.at(b).kind, b); });
    return out;
}

Card Book::card(int recipe) const
{
    if (recipe < 0 || recipe >= m_recipes.size())
        return {};
    const Entry& entry = m_recipes.at(recipe);
    Card out{ entry.kind, m_things.value(entry.id), m_things.value(entry.type), entry.width, entry.height, entry.ticks, entry.experience, m_worlds.value(entry.world), {}, {} };
    qsizetype at = entry.from;
    for (int i = 0; i < entry.in + entry.out; i++) {
        Slot slot;
        const int size = m_words.at(at++);
        for (int j = 0; j < size; j++, at += 3)
            slot.append({ m_things.at(m_words.at(at)), m_words.at(at + 1), static_cast<quint8>(m_words.at(at + 2)) });
        (i < entry.in ? out.in : out.out).append(slot);
    }
    return out;
}

}  // namespace Recipes
