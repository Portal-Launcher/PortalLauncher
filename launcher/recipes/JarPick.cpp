// SPDX-License-Identifier: GPL-3.0-only
#include "JarPick.h"

#include <algorithm>
#include <array>

namespace Recipes {

namespace {

// A picture of an item is a few hundred bytes. What is this big is something else.
constexpr qint64 LARGEST_PICTURE = 256 * 1024;

enum class What { Other, About, Recipe, Item };

template <size_t N>
bool startsWithAny(QByteArrayView path, const std::array<QByteArrayView, N>& starts)
{
    return std::any_of(starts.cbegin(), starts.cend(), [path](QByteArrayView start) { return path.startsWith(start); });
}

What whatIs(const PackPieces::Entry& entry, const QByteArray& language)
{
    const QByteArrayView name(entry.name);
    static constexpr std::array<QByteArrayView, 4> ABOUT{ "META-INF/neoforge.mods.toml", "META-INF/mods.toml", "fabric.mod.json", "quilt.mod.json" };
    if (std::find(ABOUT.cbegin(), ABOUT.cend(), name) != ABOUT.cend())
        return What::About;
    const bool data = name.startsWith("data/");
    if (!data && !name.startsWith("assets/"))
        return What::Other;
    const qsizetype slash = name.indexOf('/', data ? 5 : 7);
    if (slash < 0)
        return What::Other;
    const QByteArrayView rest = name.sliced(slash + 1);
    if (data) {
        // Folders had other names before Minecraft 1.21, and some mods carry both.
        static constexpr std::array<QByteArrayView, 2> RECIPES{ "recipe/", "recipes/" };
        static constexpr std::array<QByteArrayView, 4> TAGS{ "tags/item/", "tags/items/", "tags/fluid/", "tags/fluids/" };
        if (!rest.endsWith(".json"))
            return What::Other;
        return startsWithAny(rest, RECIPES) ? What::Recipe : startsWithAny(rest, TAGS) ? What::About : What::Other;
    }
    if (rest == "lang/en_us.json" || rest == QByteArrayView("lang/" + language + ".json"))
        return What::About;
    if (rest.endsWith(".json"))
        return rest.startsWith("models/item/") || rest.startsWith("items/") ? What::Item : rest.startsWith("models/") ? What::About : What::Other;
    static constexpr std::array<QByteArrayView, 5> PICTURES{ "textures/item/", "textures/items/", "textures/block/", "textures/blocks/", "textures/fluid/" };
    return rest.endsWith(".png") && entry.size <= LARGEST_PICTURE && startsWithAny(rest, PICTURES) ? What::About : What::Other;
}

}  // namespace

QList<PackPieces::Entry> aboutItems(const QList<PackPieces::Entry>& jar, const QString& language)
{
    const QByteArray spoken = language.toUtf8();
    QList<PackPieces::Entry> out;
    bool any = false;
    for (const PackPieces::Entry& entry : jar) {
        const What what = whatIs(entry, spoken);
        any = any || what == What::Recipe || what == What::Item;
        if (what != What::Other)
            out.append(entry);
    }
    if (any)
        return out;
    // Some are only a wrapper around the mods inside. Beside items of its own those are libraries, and not worth the wait.
    for (const PackPieces::Entry& entry : jar) {
        if (entry.name.startsWith("META-INF/") && entry.name.endsWith(".jar"))
            out.append(entry);
    }
    std::sort(out.begin(), out.end(), [](const PackPieces::Entry& a, const PackPieces::Entry& b) { return a.offset < b.offset; });
    return out;
}

}  // namespace Recipes
