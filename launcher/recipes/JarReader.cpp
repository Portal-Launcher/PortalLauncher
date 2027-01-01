// SPDX-License-Identifier: GPL-3.0-only
#include "JarReader.h"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <toml++/toml.h>

#include "linkcheck/ZipWalk.h"

namespace Recipes {

namespace {

constexpr int NESTED = 3;
constexpr qint64 LARGEST = 32 * 1024 * 1024;

class Reading {
   public:
    Reading(bool newLayout, QString language, const std::atomic_bool* stop) : m_new(newLayout), m_language(std::move(language)), m_stop(stop) {}

    void zip(QByteArrayView bytes, const QString& file, const QString& inner, int depth)
    {
        Part part{ file, inner, {} };
        QSet<QByteArray> assets;
        LinkCheck::walkZip(bytes, [&](const LinkCheck::ZipFile& entry) {
            if (stopped())
                return false;
            if (depth < NESTED && entry.name.startsWith("META-INF/") && entry.name.endsWith(".jar")) {
                // A buffer of its own: this one is still in use while the jar inside is read.
                QByteArray inside;
                const QByteArrayView jar = entry.read(&inside);
                if (!jar.isEmpty())
                    zip(jar, file, inner.isEmpty() ? QString::fromUtf8(entry.name) : inner + QLatin1Char('!') + QString::fromUtf8(entry.name), depth + 1);
                return true;
            }
            take(entry.name, entry.size, &assets, [&] { return entry.read(&m_buffer); });
            return true;
        });
        finish(&part, assets);
    }

    void folder(const QString& path)
    {
        QSet<QByteArray> assets;
        QDirIterator files(path, QDir::Files, QDirIterator::Subdirectories);
        while (files.hasNext() && !stopped()) {
            const QString file = files.next();
            take(file.sliced(path.size() + 1).toUtf8(), files.fileInfo().size(), &assets, [&]() -> QByteArrayView {
                QFile from(file);
                m_buffer = from.open(QIODevice::ReadOnly) ? from.readAll() : QByteArray();
                return m_buffer;
            });
        }
        Part part{ path, {}, {} };
        finish(&part, assets);
    }

    JarRead result()
    {
        m_out.names.insert(m_translated);
        return std::move(m_out);
    }

   private:
    bool stopped() const { return m_stop && m_stop->load(std::memory_order_relaxed); }

    void finish(Part* part, const QSet<QByteArray>& assets)
    {
        part->assets = assets.values();
        if (!part->assets.isEmpty())
            m_out.parts.append(*part);
    }

    template <typename Bytes>
    void take(QByteArrayView name, qint64 size, QSet<QByteArray>* assets, const Bytes& bytes)
    {
        if (size > LARGEST || size == 0)
            return;
        const bool data = name.startsWith("data/");
        if (!data && !name.startsWith("assets/")) {
            if (name == "META-INF/neoforge.mods.toml" || name == "META-INF/mods.toml")
                modsToml(bytes());
            else if (name == "fabric.mod.json" || name == "quilt.mod.json")
                modJson(bytes());
            return;
        }
        const qsizetype start = data ? 5 : 7;
        const qsizetype slash = name.indexOf('/', start);
        if (slash < 0)
            return;
        const QByteArrayView space = name.sliced(start, slash - start);
        const QByteArrayView rest = name.sliced(slash + 1);
        if (!data) {
            if (!assets->contains(space.toByteArray()))
                assets->insert(space.toByteArray());
            if (!rest.endsWith(".json"))
                return;
            if (rest.startsWith("lang/")) {
                const QByteArray language = rest.sliced(5, rest.size() - 10).toByteArray();
                if (language == "en_us")
                    readNames(bytes(), &m_out.names);
                else if (language == m_language.toUtf8())
                    readNames(bytes(), &m_translated);
            } else if (rest.startsWith("models/item/")) {
                m_out.items.append(space.toByteArray() + ':' + rest.sliced(12, rest.size() - 17).toByteArray());
            } else if (rest.startsWith("items/")) {
                m_out.items.append(space.toByteArray() + ':' + rest.sliced(6, rest.size() - 11).toByteArray());
            }
            return;
        }
        if (!rest.endsWith(".json"))
            return;
        const QByteArrayView recipes = m_new ? QByteArrayView("recipe/") : QByteArrayView("recipes/");
        const QByteArrayView items = m_new ? QByteArrayView("tags/item/") : QByteArrayView("tags/items/");
        const QByteArrayView fluids = m_new ? QByteArrayView("tags/fluid/") : QByteArrayView("tags/fluids/");
        const auto idFrom = [&](qsizetype from) { return space.toByteArray() + ':' + rest.sliced(from, rest.size() - from - 5).toByteArray(); };
        if (rest.startsWith(recipes)) {
            Found found;
            found.id = idFrom(recipes.size());
            const Read read = readRecipe(bytes().toByteArray(), &found.recipe);
            found.state = read == Read::Recipe ? State::There : read == Read::Nothing ? State::Nothing : State::Unreadable;
            if (found.state != State::There) {
                found.recipe.in.clear();
                found.recipe.out.clear();
            }
            m_out.recipes.append(std::move(found));
        } else if (rest.startsWith(items)) {
            tag("#" + idFrom(items.size()), {}, bytes());
        } else if (rest.startsWith(fluids)) {
            tag("~#" + idFrom(fluids.size()), "~", bytes());
        }
    }

    void tag(const QByteArray& name, const QByteArray& mark, QByteArrayView json)
    {
        const QJsonObject root = QJsonDocument::fromJson(json.toByteArray()).object();
        Tagged out{ name, root.value(QLatin1String("replace")).toBool(), {} };
        const QJsonArray values = root.value(QLatin1String("values")).toArray();
        for (const QJsonValue& value : values) {
            QByteArray id = (value.isObject() ? value.toObject().value(QLatin1String("id")) : value).toString().toUtf8();
            const bool nested = id.startsWith('#');
            if (nested)
                id.remove(0, 1);
            if (id.isEmpty())
                continue;
            out.values.append(mark + (nested ? "#" : "") + (id.contains(':') ? id : "minecraft:" + id));
        }
        m_out.tags.append(out);
    }

    void modsToml(QByteArrayView bytes)
    {
        toml::table root;
#if TOML_EXCEPTIONS
        try {
            root = toml::parse(std::string_view(bytes.data(), static_cast<size_t>(bytes.size())));
        } catch (const toml::parse_error&) {
            return;
        }
#else
        auto parsed = toml::parse(std::string_view(bytes.data(), static_cast<size_t>(bytes.size())));
        if (!parsed)
            return;
        root = std::move(parsed.table());
#endif
        const toml::array* mods = root["mods"].as_array();
        if (!mods)
            return;
        for (const toml::node& node : *mods) {
            const toml::table* mod = node.as_table();
            if (!mod)
                continue;
            const QByteArray id = QByteArray::fromStdString((*mod)["modId"].value_or(std::string()));
            if (!id.isEmpty())
                m_out.mods.insert(id, QString::fromStdString((*mod)["displayName"].value_or(std::string())));
        }
    }

    void modJson(QByteArrayView bytes)
    {
        QJsonObject root = QJsonDocument::fromJson(bytes.toByteArray()).object();
        QString name = root.value(QLatin1String("name")).toString();
        if (const QJsonObject quilt = root.value(QLatin1String("quilt_loader")).toObject(); !quilt.isEmpty()) {
            root = quilt;
            name = quilt.value(QLatin1String("metadata")).toObject().value(QLatin1String("name")).toString();
        }
        const QByteArray id = root.value(QLatin1String("id")).toString().toUtf8();
        if (!id.isEmpty())
            m_out.mods.insert(id, name);
        const QJsonArray provides = root.value(QLatin1String("provides")).toArray();
        for (const QJsonValue& other : provides)
            m_out.mods.insert((other.isObject() ? other.toObject().value(QLatin1String("id")) : other).toString().toUtf8(), name);
    }

    bool m_new;
    QString m_language;
    const std::atomic_bool* m_stop;
    QByteArray m_buffer;
    JarRead m_out;
    QHash<QByteArray, QString> m_translated;
};

}  // namespace

void readNames(QByteArrayView json, QHash<QByteArray, QString>* to)
{
    QByteArray bytes = json.toByteArray();
    if (bytes.startsWith("\xEF\xBB\xBF"))
        bytes.remove(0, 3);
    const QJsonObject root = QJsonDocument::fromJson(bytes).object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QString key = it.key();
        const qsizetype dot = key.indexOf(QLatin1Char('.'));
        if (dot < 0 || !it->isString())
            continue;
        const QStringView kind = QStringView(key).first(dot);
        if (kind == QLatin1String("item") || kind == QLatin1String("block") || kind == QLatin1String("fluid") || kind == QLatin1String("fluid_type"))
            to->insert(key.toUtf8(), it->toString());
    }
}

JarRead readSource(const QString& path, bool newLayout, const QString& language, const std::atomic_bool* stop)
{
    Reading reading(newLayout, language, stop);
    if (QFileInfo(path).isDir()) {
        reading.folder(path);
        return reading.result();
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() == 0)
        return {};
    if (uchar* bytes = file.map(0, file.size())) {
        reading.zip(QByteArrayView(bytes, file.size()), path, {}, 0);
        file.unmap(bytes);
    }
    return reading.result();
}

// Strings come again and again in here, so each is written once and then meant by its number.
namespace {

class Words {
   public:
    int number(const QByteArray& word)
    {
        const auto known = m_numbers.constFind(word);
        if (known != m_numbers.cend())
            return *known;
        m_numbers.insert(word, static_cast<int>(m_words.size()));
        m_words.append(word);
        return static_cast<int>(m_words.size()) - 1;
    }
    QList<QByteArray> m_words;

   private:
    QHash<QByteArray, int> m_numbers;
};

void writeSlots(QDataStream& out, Words* words, const QList<Slot>& places)
{
    out << static_cast<quint32>(places.size());
    for (const Slot& slot : places) {
        out << static_cast<quint32>(slot.size());
        for (const Stack& stack : slot)
            out << words->number(stack.thing) << stack.count << stack.percent;
    }
}

// Says when a number in the file can't be right, before anything is made that big.
quint32 many(QDataStream& in)
{
    quint32 count = 0;
    in >> count;
    if (count > 4'000'000)
        in.setStatus(QDataStream::ReadCorruptData);
    return in.status() == QDataStream::Ok ? count : 0;
}

void readSlots(QDataStream& in, const QList<QByteArray>& words, QList<Slot>* places)
{
    const quint32 count = many(in);
    for (quint32 i = 0; i < count && in.status() == QDataStream::Ok; i++) {
        Slot slot;
        const quint32 size = many(in);
        for (quint32 j = 0; j < size && in.status() == QDataStream::Ok; j++) {
            int word = 0;
            Stack stack;
            in >> word >> stack.count >> stack.percent;
            stack.thing = words.value(word);
            slot.append(stack);
        }
        places->append(slot);
    }
}

}  // namespace

QDataStream& operator<<(QDataStream& out, const JarRead& jar)
{
    Words words;
    QByteArray body;
    QDataStream to(&body, QIODevice::WriteOnly);
    to << static_cast<quint32>(jar.recipes.size());
    for (const Found& found : jar.recipes) {
        const Recipe& recipe = found.recipe;
        to << words.number(found.id) << static_cast<quint8>(found.state) << words.number(recipe.type) << words.number(recipe.when) << static_cast<quint8>(recipe.kind) << recipe.width << recipe.height << recipe.ticks
           << recipe.experience;
        writeSlots(to, &words, recipe.in);
        writeSlots(to, &words, recipe.out);
    }
    to << static_cast<quint32>(jar.tags.size());
    for (const Tagged& tag : jar.tags) {
        to << words.number(tag.tag) << tag.replace << static_cast<quint32>(tag.values.size());
        for (const QByteArray& value : tag.values)
            to << words.number(value);
    }
    out << words.m_words << body << jar.mods << jar.names << jar.items << static_cast<quint32>(jar.parts.size());
    for (const Part& part : jar.parts)
        out << part.file << part.inner << part.assets;
    return out;
}

QDataStream& operator>>(QDataStream& in, JarRead& jar)
{
    QList<QByteArray> words;
    QByteArray body;
    in >> words >> body >> jar.mods >> jar.names >> jar.items;
    const quint32 parts = many(in);
    for (quint32 i = 0; i < parts && in.status() == QDataStream::Ok; i++) {
        Part part;
        in >> part.file >> part.inner >> part.assets;
        jar.parts.append(part);
    }
    QDataStream from(body);
    const quint32 recipes = many(from);
    jar.recipes.reserve(recipes);
    for (quint32 i = 0; i < recipes && from.status() == QDataStream::Ok; i++) {
        Found found;
        int id = 0, type = 0, when = 0;
        quint8 state = 0, kind = 0;
        from >> id >> state >> type >> when >> kind >> found.recipe.width >> found.recipe.height >> found.recipe.ticks >> found.recipe.experience;
        found.id = words.value(id);
        found.state = static_cast<State>(std::min<quint8>(state, 2));
        found.recipe.type = words.value(type);
        found.recipe.when = words.value(when);
        found.recipe.kind = static_cast<Kind>(std::min<quint8>(kind, static_cast<quint8>(Kind::Other)));
        readSlots(from, words, &found.recipe.in);
        readSlots(from, words, &found.recipe.out);
        jar.recipes.append(std::move(found));
    }
    const quint32 tags = many(from);
    for (quint32 i = 0; i < tags && from.status() == QDataStream::Ok; i++) {
        Tagged tag;
        int word = 0;
        from >> word >> tag.replace;
        tag.tag = words.value(word);
        const quint32 values = many(from);
        for (quint32 j = 0; j < values && from.status() == QDataStream::Ok; j++) {
            from >> word;
            tag.values.append(words.value(word));
        }
        jar.tags.append(tag);
    }
    if (from.status() != QDataStream::Ok)
        in.setStatus(QDataStream::ReadCorruptData);
    return in;
}

}  // namespace Recipes
