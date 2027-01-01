// SPDX-License-Identifier: GPL-3.0-only
#include "RecipeFile.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

namespace Recipes {

namespace {

constexpr int DEEPEST = 8;

bool isId(const QByteArray& id)
{
    const auto fits = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == '/' || c == ':'; };
    return !id.isEmpty() && id.size() < 256 && id.count(':') <= 1 && !id.startsWith(':') && !id.endsWith(':') && std::all_of(id.cbegin(), id.cend(), fits);
}

// "stick" is the game's own.
QByteArray whole(const QString& text)
{
    const QByteArray id = text.toUtf8();
    if (!isId(id))
        return {};
    return id.contains(':') ? id : "minecraft:" + id;
}

QByteArray bare(const QString& type)
{
    return type.contains(QLatin1Char(':')) ? type.toUtf8() : "minecraft:" + type.toUtf8();
}

qint32 amountOf(const QJsonObject& object)
{
    for (const char* key : { "count", "amount", "Count" }) {
        if (const QJsonValue value = object.value(QLatin1String(key)); value.isDouble())
            return static_cast<qint32>(std::clamp(value.toDouble(), 1.0, 2e9));
    }
    return 1;
}

quint8 percentOf(const QJsonObject& object)
{
    const QJsonValue chance = object.value(QLatin1String("chance"));
    // Some write shares of a whole instead, as 120 to 8 to 5. Those say nothing by themselves.
    if (!chance.isDouble() || chance.toDouble() <= 0 || chance.toDouble() >= 1)
        return 0;
    return static_cast<quint8>(std::clamp(chance.toDouble() * 100 + 0.5, 1.0, 99.0));
}

struct Mood {
    bool fluids = false;  // from a field that holds fluids, where an amount means one
    bool items = false;   // from a field that says it holds items
};

// Adds what a value stands for. False when it can't be told.
bool addTo(Slot* slot, const QJsonValue& value, Mood mood, int depth = 0)
{
    if (depth > DEEPEST)
        return false;
    if (value.isString()) {
        const QString text = value.toString();
        const bool tag = text.startsWith(QLatin1Char('#'));
        const QByteArray id = whole(tag ? text.mid(1) : text);
        if (id.isEmpty())
            return false;
        slot->append({ (mood.fluids ? "~" : "") + QByteArray(tag ? "#" : "") + id });
        return true;
    }
    if (value.isArray()) {
        const QJsonArray all = value.toArray();
        return std::all_of(all.begin(), all.end(), [&](const QJsonValue& one) { return addTo(slot, one, mood, depth + 1); });
    }
    if (!value.isObject())
        return false;
    const QJsonObject object = value.toObject();
    const QString type = object.value(QLatin1String("type")).toString(object.value(QLatin1String("fabric:type")).toString());
    const qint32 count = amountOf(object);
    const quint8 percent = percentOf(object);

    Slot inner;
    const auto take = [&](const QByteArray& thing) {
        inner.append({ thing });
        return true;
    };
    bool read = false;
    if (const QJsonValue fluid = object.value(QLatin1String("fluid")); fluid.isString()) {
        const QByteArray id = whole(fluid.toString());
        read = !id.isEmpty() && take("~" + id);
    } else if (const QJsonValue fluidTag = object.value(QLatin1String("fluid_tag")); fluidTag.isString()) {
        const QByteArray id = whole(fluidTag.toString());
        read = !id.isEmpty() && take("~#" + id);
    } else if (const QJsonValue tag = object.value(QLatin1String("tag")); tag.isString()) {
        const QByteArray id = whole(tag.toString());
        // Items come in counts, fluids in amounts.
        const bool liquid = mood.fluids || (!mood.items && object.contains(QLatin1String("amount")));
        read = !id.isEmpty() && take((liquid ? "~#" : "#") + id);
    } else if (const QJsonValue id = object.value(QLatin1String("id")); id.isString()) {
        const QByteArray name = whole(id.toString());
        const bool liquid = mood.fluids || (!mood.items && object.contains(QLatin1String("amount")) && !object.contains(QLatin1String("count")));
        read = !name.isEmpty() && take((liquid ? "~" : "") + name);
    } else if (type.endsWith(QLatin1String(":difference"))) {
        // What is taken out of it is a detail the card has no room for.
        read = addTo(&inner, object.value(QLatin1String("base")), mood, depth + 1);
    } else if (type.endsWith(QLatin1String(":compound")) || type.endsWith(QLatin1String(":any"))) {
        read = addTo(&inner, object.value(QLatin1String(object.contains(QLatin1String("children")) ? "children" : "ingredients")), mood, depth + 1);
    } else {
        for (const char* key : { "item", "items", "stack", "ingredient", "output", "result", "base" }) {
            if (const QJsonValue inside = object.value(QLatin1String(key)); !inside.isUndefined()) {
                read = addTo(&inner, inside, mood, depth + 1);
                break;
            }
        }
    }
    if (!read || inner.isEmpty())
        return false;
    for (Stack& stack : inner) {
        if (count != 1)
            stack.count = count;
        if (percent != 0)
            stack.percent = percent;
    }
    *slot += inner;
    return true;
}

std::optional<Slot> slotOf(const QJsonValue& value, Mood mood = {})
{
    Slot slot;
    if (!addTo(&slot, value, mood) || slot.isEmpty())
        return std::nullopt;
    return slot;
}

// A list of several things, or one thing by itself.
bool addAll(QList<Slot>* to, const QJsonValue& value, Mood mood)
{
    if (value.isNull() || (value.isObject() && value.toObject().isEmpty()) || (value.isString() && value.toString().isEmpty()))
        return true;
    if (!value.isArray()) {
        const auto slot = slotOf(value, mood);
        if (slot)
            to->append(*slot);
        return slot.has_value();
    }
    const QJsonArray all = value.toArray();
    for (const QJsonValue& one : all) {
        if (one.isArray() && one.toArray().isEmpty())
            continue;
        const auto slot = slotOf(one, mood);
        if (!slot)
            return false;
        to->append(*slot);
    }
    return true;
}

// 3x3 and up to what a mod's own table takes.
bool addPattern(const QJsonObject& root, Recipe* out)
{
    const QJsonArray rows = root.value(QLatin1String("pattern")).toArray();
    const QJsonObject key = root.value(QLatin1String("key")).toObject();
    qsizetype width = 0;
    for (const QJsonValue& row : rows)
        width = std::max(width, row.toString().size());
    if (rows.isEmpty() || width == 0 || rows.size() > 9 || width > 9)
        return false;
    for (const QJsonValue& row : rows) {
        const QString line = row.toString().leftJustified(width);
        for (const QChar c : line) {
            if (c == QLatin1Char(' ')) {
                out->in.append(Slot());
                continue;
            }
            const auto slot = slotOf(key.value(QString(c)));
            if (!slot)
                return false;
            out->in.append(*slot);
        }
    }
    out->width = static_cast<quint8>(width);
    out->height = static_cast<quint8>(rows.size());
    return true;
}

enum class Field { Unknown, Beside, In, Out };

// What a field of a mod's own recipe is for, by its name.
Field fieldOf(const QString& key, Mood* mood)
{
    QString name = key.toLower();
    // "ingredient_a", "input2"
    if (name.size() > 2 && name.at(name.size() - 2) == QLatin1Char('_'))
        name.chop(2);
    name.remove(QLatin1Char('_'));
    while (!name.isEmpty() && name.back().isDigit())
        name.chop(1);
    mood->fluids = name.contains(QLatin1String("fluid")) || name.contains(QLatin1String("chemical")) || name.contains(QLatin1String("gas"));
    mood->items = name.contains(QLatin1String("item"));
    // For its looks, or for a recipe viewer.
    for (const char* beside : { "dummy", "egg", "icon", "sound", "particle", "category", "condition", "advancement" }) {
        if (name.contains(QLatin1String(beside)))
            return Field::Beside;
    }
    static const QStringList OUT{ QStringLiteral("result"), QStringLiteral("results"), QStringLiteral("output"), QStringLiteral("outputs"), QStringLiteral("outputitem"), QStringLiteral("outputitems"), QStringLiteral("byproduct"),
                                  QStringLiteral("byproducts"), QStringLiteral("secondary"), QStringLiteral("secondaries"), QStringLiteral("tertiary"), QStringLiteral("drops"), QStringLiteral("slag") };
    static const QStringList IN{ QStringLiteral("ingredient"), QStringLiteral("ingredients"), QStringLiteral("input"), QStringLiteral("inputs"), QStringLiteral("inputitem"), QStringLiteral("inputitems"), QStringLiteral("reagent"),
                                 QStringLiteral("pedestalitems"), QStringLiteral("activationitem"), QStringLiteral("material"), QStringLiteral("materials"), QStringLiteral("additive"), QStringLiteral("additives"),
                                 QStringLiteral("catalyst"), QStringLiteral("catalysts"), QStringLiteral("base"), QStringLiteral("addition"), QStringLiteral("template"), QStringLiteral("cast"), QStringLiteral("mold"),
                                 QStringLiteral("fluid"), QStringLiteral("fluids"), QStringLiteral("container"), QStringLiteral("dye"), QStringLiteral("seed"), QStringLiteral("tool"), QStringLiteral("essences") };
    const auto ends = [&name](const QStringList& words) {
        return std::any_of(words.cbegin(), words.cend(), [&name](const QString& word) { return name.endsWith(word) && (name == word || word.startsWith(QLatin1String("ingredient")) || word.startsWith(QLatin1String("input")) || word.startsWith(QLatin1String("output")) || word.startsWith(QLatin1String("result"))); });
    };
    return ends(OUT) ? Field::Out : ends(IN) ? Field::In : Field::Unknown;
}

// Whether there is an item or the like somewhere in it.
bool holdsThings(const QJsonValue& value, int depth = 0)
{
    if (depth > DEEPEST)
        return true;
    if (value.isArray()) {
        const QJsonArray all = value.toArray();
        return std::any_of(all.begin(), all.end(), [depth](const QJsonValue& one) { return holdsThings(one, depth + 1); });
    }
    const QJsonObject object = value.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
        static const QStringList NAMES{ QStringLiteral("item"), QStringLiteral("items"), QStringLiteral("tag"), QStringLiteral("fluid"), QStringLiteral("id") };
        if ((it->isString() && NAMES.contains(it.key()) && it->toString().contains(QLatin1Char(':'))) || holdsThings(*it, depth + 1))
            return true;
    }
    return false;
}

// Create's line of machines: one thing goes through every step, as often as it says, and each step adds something.
// How likely each of the results is, is written as shares.
Read readSequence(const QJsonObject& root, Recipe* out)
{
    const int loops = std::clamp(root.value(QLatin1String("loops")).toInt(5), 1, 999);
    const auto single = slotOf(root.value(QLatin1String("ingredient")));
    const auto passing = slotOf(root.value(QLatin1String(root.contains(QLatin1String("transitional_item")) ? "transitional_item" : "transitionalItem")));
    if (!single || !passing)
        return Read::Unreadable;
    out->in.append(*single);
    const QJsonArray steps = root.value(QLatin1String("sequence")).toArray();
    for (const QJsonValue& step : steps) {
        QList<Slot> added;
        if (!addAll(&added, step.toObject().value(QLatin1String("ingredients")), {}))
            return Read::Unreadable;
        for (Slot& slot : added) {
            if (slot.constFirst().thing == passing->constFirst().thing)
                continue;
            for (Stack& stack : slot)
                stack.count = static_cast<qint32>(std::min<qint64>(static_cast<qint64>(stack.count) * loops, 2'000'000'000));
            out->in.append(slot);
        }
    }
    const QJsonArray results = root.value(QLatin1String("results")).toArray();
    double shares = 0;
    for (const QJsonValue& result : results)
        shares += result.toObject().value(QLatin1String("chance")).toDouble(1);
    for (const QJsonValue& result : results) {
        auto slot = slotOf(result);
        if (!slot)
            return Read::Unreadable;
        if (results.size() > 1 && shares > 0)
            (*slot)[0].percent = static_cast<quint8>(std::clamp(result.toObject().value(QLatin1String("chance")).toDouble(1) / shares * 100 + 0.5, 1.0, 99.0));
        out->out.append(*slot);
    }
    return out->out.isEmpty() ? Read::Unreadable : Read::Recipe;
}

Read readOther(const QJsonObject& root, Recipe* out)
{
    if (out->type == "create:sequenced_assembly")
        return readSequence(root, out);
    const bool pattern = root.value(QLatin1String("pattern")).isArray() && root.value(QLatin1String("key")).isObject();
    if (pattern && !addPattern(root, out))
        return Read::Unreadable;
    for (auto it = root.begin(); it != root.end(); ++it) {
        Mood mood;
        if (it->isBool() || it->isDouble() || (pattern && (it.key() == QLatin1String("pattern") || it.key() == QLatin1String("key"))))
            continue;
        const Field field = fieldOf(it.key(), &mood);
        if (field == Field::Beside)
            continue;
        if (field == Field::Unknown) {
            // Something that is needed or comes out of it, and leaving that out quietly would be wrong.
            if (holdsThings(*it))
                return Read::Unreadable;
            continue;
        }
        QList<Slot> more;
        if (!addAll(&more, *it, mood)) {
            // "Anything that chops": it isn't used up, so the recipe is right without it.
            if (it.key() == QLatin1String("tool"))
                continue;
            return Read::Unreadable;
        }
        if (pattern && field == Field::In && !more.isEmpty()) {
            // There is no place beside a pattern, so all of it becomes a list.
            out->width = out->height = 0;
            out->in.removeIf([](const Slot& slot) { return slot.isEmpty(); });
        }
        (field == Field::In ? out->in : out->out) += more;
    }
    if (out->in.isEmpty() && out->out.isEmpty())
        return Read::Nothing;
    return out->in.isEmpty() || out->out.isEmpty() ? Read::Unreadable : Read::Recipe;
}

const QJsonValue conditionsOf(const QJsonObject& root)
{
    for (const char* key : { "neoforge:conditions", "conditions", "forge:conditions", "fabric:load_conditions" }) {
        if (const QJsonValue value = root.value(QLatin1String(key)); value.isArray())
            return value;
    }
    return {};
}

}  // namespace

Read readRecipe(const QByteArray& json, Recipe* out)
{
    const QJsonDocument document = QJsonDocument::fromJson(json.startsWith("\xEF\xBB\xBF") ? json.sliced(3) : json);
    if (!document.isObject())
        return Read::Unreadable;
    QJsonObject root = document.object();
    *out = {};
    out->type = bare(root.value(QLatin1String("type")).toString());
    // Forge's way to have one of several recipes, by what is there.
    if (const QJsonArray choices = root.value(QLatin1String("recipes")).toArray(); !choices.isEmpty() && out->type.endsWith(":conditional"))
        return Read::Unreadable;
    out->when = Conditions::read(conditionsOf(root));

    const auto single = [&](Kind kind) {
        out->kind = kind;
        const auto in = slotOf(root.value(QLatin1String("ingredient")));
        const auto result = slotOf(root.value(QLatin1String("result")));
        if (!in || !result)
            return Read::Unreadable;
        out->in.append(*in);
        out->out.append(*result);
        // Before 1.20.5 how many come out stands beside the result.
        if (const QJsonValue count = root.value(QLatin1String("count")); count.isDouble())
            out->out[0][0].count = std::clamp(count.toInt(), 1, 9999);
        out->ticks = std::max(0, root.value(QLatin1String("cookingtime")).toInt());
        out->experience = static_cast<float>(root.value(QLatin1String("experience")).toDouble());
        return Read::Recipe;
    };

    static const std::array<std::pair<const char*, Kind>, 5> SINGLE{ { { "minecraft:smelting", Kind::Smelting },
                                                                      { "minecraft:blasting", Kind::Blasting },
                                                                      { "minecraft:smoking", Kind::Smoking },
                                                                      { "minecraft:campfire_cooking", Kind::Campfire },
                                                                      { "minecraft:stonecutting", Kind::Stonecutting } } };
    for (const auto& [type, kind] : SINGLE) {
        if (out->type == type)
            return single(kind);
    }
    if (out->type == "minecraft:crafting_shaped" || out->type == "minecraft:crafting_shapeless") {
        const bool shaped = out->type.endsWith("_shaped");
        out->kind = shaped ? Kind::Shaped : Kind::Shapeless;
        const auto result = slotOf(root.value(QLatin1String("result")));
        if (!result || (shaped ? !addPattern(root, out) : !addAll(&out->in, root.value(QLatin1String("ingredients")), {})) || out->in.isEmpty())
            return Read::Unreadable;
        out->out.append(*result);
        return Read::Recipe;
    }
    if (out->type == "minecraft:crafting_transmute") {
        out->kind = Kind::Shapeless;
        const auto input = slotOf(root.value(QLatin1String("input")));
        const auto material = slotOf(root.value(QLatin1String("material")));
        const auto result = slotOf(root.value(QLatin1String("result")));
        if (!input || !material || !result)
            return Read::Unreadable;
        out->in = { *input, *material };
        out->out = { *result };
        return Read::Recipe;
    }
    if (out->type == "minecraft:smithing_transform" || out->type == "minecraft:smithing") {
        out->kind = Kind::Smithing;
        const auto result = slotOf(root.value(QLatin1String("result")));
        const auto base = slotOf(root.value(QLatin1String("base")));
        if (!result || !base)
            return Read::Unreadable;
        // A mod can leave the template or the other thing out.
        out->in = { slotOf(root.value(QLatin1String("template"))).value_or(Slot()), *base, slotOf(root.value(QLatin1String("addition"))).value_or(Slot()) };
        out->out.append(*result);
        return Read::Recipe;
    }
    // Dyeing, maps, fireworks, trims: the game has rules for those and the file only names them.
    if (out->type.startsWith("minecraft:"))
        return Read::Nothing;
    return readOther(root, out);
}

namespace Conditions {

namespace {

QByteArray joined(char how, const QList<QByteArray>& parts)
{
    if (parts.isEmpty())
        return "?";
    return parts.size() == 1 ? parts.first() : QByteArray(1, how) + '(' + parts.join(',') + ')';
}

QByteArray named(const QJsonValue& value, const char* kind, char how)
{
    QList<QByteArray> parts;
    const QJsonArray all = value.isArray() ? value.toArray() : QJsonArray{ value };
    for (const QJsonValue& one : all) {
        const QByteArray id = *kind == 'm' ? one.toString().toUtf8() : whole(one.toString());
        parts.append(isId(id) ? kind + id : QByteArray("?"));
    }
    return joined(how, parts);
}

QByteArray one(const QJsonObject& object, int depth)
{
    if (depth > DEEPEST)
        return "?";
    const QString type = object.value(QLatin1String("type")).toString(object.value(QLatin1String("condition")).toString()).section(QLatin1Char(':'), -1);
    const auto inner = [&](const QJsonValue& value) { return value.isObject() ? one(value.toObject(), depth + 1) : QByteArray("?"); };
    const auto all = [&](const QJsonValue& value, char how) {
        QList<QByteArray> parts;
        const QJsonArray list = value.toArray();
        for (const QJsonValue& entry : list)
            parts.append(inner(entry));
        return joined(how, parts);
    };
    const auto first = [&](std::initializer_list<const char*> keys) {
        for (const char* key : keys) {
            if (object.contains(QLatin1String(key)))
                return object.value(QLatin1String(key));
        }
        return QJsonValue();
    };
    if (type == QLatin1String("mod_loaded"))
        return named(first({ "modid", "mod" }), "m:", '&');
    if (type == QLatin1String("all_mods_loaded"))
        return named(first({ "values", "mods" }), "m:", '&');
    if (type == QLatin1String("any_mod_loaded") || type == QLatin1String("any_mods_loaded"))
        return named(first({ "values", "mods" }), "m:", '|');
    if (type == QLatin1String("item_exists"))
        return named(first({ "item" }), "i:", '&');
    if (type == QLatin1String("tag_empty"))
        return "!(" + named(first({ "tag" }), "t:", '&') + ")";
    if (type == QLatin1String("not"))
        return "!(" + inner(first({ "value" })) + ")";
    if (type == QLatin1String("and") || type == QLatin1String("all_of"))
        return all(first({ "values", "conditions" }), '&');
    if (type == QLatin1String("or") || type == QLatin1String("any_of"))
        return all(first({ "values", "conditions" }), '|');
    if (type == QLatin1String("false"))
        return "!(&())";
    return "?";
}

Truth ask(const QByteArray& when, qsizetype* at, const Known& known)
{
    const char c = *at < when.size() ? when.at(*at) : '?';
    if (c == '!' || c == '&' || c == '|') {
        *at += 2;
        Truth out = c == '|' ? Truth::No : Truth::Yes;
        while (*at < when.size() && when.at(*at) != ')') {
            const Truth next = ask(when, at, known);
            out = c == '|' ? std::max(out, next) : std::min(out, next);
            if (*at < when.size() && when.at(*at) == ',')
                ++*at;
        }
        ++*at;
        return c != '!' ? out : out == Truth::Yes ? Truth::No : out == Truth::No ? Truth::Yes : Truth::Maybe;
    }
    const qsizetype from = *at;
    while (*at < when.size() && when.at(*at) != ',' && when.at(*at) != ')')
        ++*at;
    const QByteArray id = when.sliced(std::min(from + 2, *at), std::max<qsizetype>(0, *at - from - 2));
    if (c == 'm')
        return known.mod(id);
    if (c == 't')
        return known.tag(id);
    if (c == 'i')
        return known.item(id);
    return Truth::Maybe;
}

}  // namespace

QByteArray read(const QJsonValue& conditions)
{
    const QJsonArray all = conditions.toArray();
    QList<QByteArray> parts;
    for (const QJsonValue& value : all)
        parts.append(one(value.toObject(), 0));
    const QByteArray out = parts.isEmpty() ? QByteArray() : joined('&', parts);
    return out.count('?') > 0 && !out.contains(':') ? QByteArray() : out;
}

bool mayHold(const QByteArray& when, const Known& known)
{
    qsizetype at = 0;
    return when.isEmpty() || ask(when, &at, known) != Truth::No;
}

}  // namespace Conditions

}  // namespace Recipes
