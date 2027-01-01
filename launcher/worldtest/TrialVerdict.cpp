// SPDX-License-Identifier: GPL-3.0-only
#include "TrialVerdict.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QLocale>
#include <QMap>

#include <algorithm>

namespace WorldTest {

namespace {

struct Words {
    Q_DECLARE_TR_FUNCTIONS(WorldTest)
};

QByteArray spaceOf(const QByteArray& id)
{
    return id.left(id.indexOf(':'));
}

QString plain(const QByteArray& id)
{
    QString name = QString::fromUtf8(id.mid(id.indexOf(':') + 1)).section(QLatin1Char('/'), -1).replace(QLatin1Char('_'), QLatin1Char(' '));
    if (!name.isEmpty())
        name[0] = name.at(0).toUpper();
    return name;
}

// "A, B, C and 12 more"
QString some(QStringList names, qsizetype most = 4)
{
    names.removeDuplicates();
    if (names.size() > most) {
        const qsizetype rest = names.size() - most + 1;
        return Words::tr("%1 and %Ln more", "", static_cast<int>(rest)).arg(names.mid(0, most - 1).join(QStringLiteral(", ")));
    }
    if (names.size() < 2)
        return names.join(QString());
    return Words::tr("%1 and %2").arg(names.mid(0, names.size() - 1).join(QStringLiteral(", ")), names.last());
}

struct Loss {
    QList<QPair<int, QByteArray>> blocks;  // the most used first
    QList<QPair<int, QByteArray>> things;
    QList<QPair<int, QByteArray>> creatures;
    QList<QPair<int, QByteArray>> places;
    QList<QPair<int, QByteArray>> carried;
    bool whole = false;  // the mod is not there at all

    int weight() const { return (blocks.isEmpty() ? 0 : blocks.first().first) * 10 + static_cast<int>(things.size() + creatures.size() + places.size() + carried.size()); }
};

QStringList names(QList<QPair<int, QByteArray>> list)
{
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    QStringList out;
    for (const auto& one : list)
        out.append(plain(one.second));
    return out;
}

// "3 kinds of blocks, in 40 chunks or more (Shaft, Cogwheel and Gearbox); in chests: Wrench"
QString whatOf(const Loss& loss)
{
    QStringList parts;
    if (!loss.blocks.isEmpty()) {
        const int most = std::max_element(loss.blocks.cbegin(), loss.blocks.cend())->first;
        const QString chunks = Words::tr("%Ln chunks", "", most);
        parts.append(loss.blocks.size() == 1 ? Words::tr("%1, in %2").arg(plain(loss.blocks.first().second), chunks)
                                             : Words::tr("%Ln kinds of blocks, in %1 or more (%2)", "", static_cast<int>(loss.blocks.size())).arg(chunks, some(names(loss.blocks), 3)));
    }
    if (!loss.things.isEmpty())
        parts.append(Words::tr("in chests: %1").arg(some(names(loss.things), 3)));
    if (!loss.carried.isEmpty())
        parts.append(Words::tr("in your inventory: %1").arg(some(names(loss.carried), 3)));
    if (!loss.creatures.isEmpty())
        parts.append(Words::tr("creatures: %1").arg(some(names(loss.creatures), 3)));
    if (!loss.places.isEmpty())
        parts.append(Words::tr("places: %1").arg(some(names(loss.places), 3)));
    return parts.join(QStringLiteral("; "));
}

int all(const QHash<QByteArray, int>& counted, const QSet<QByteArray>& but)
{
    int sum = 0;
    for (auto it = counted.constBegin(); it != counted.constEnd(); ++it)
        sum += but.contains(spaceOf(it.key())) ? 0 : it.value();
    return sum;
}

}  // namespace

QString spaceName(const QByteArray& space)
{
    QStringList words = QString::fromUtf8(space).split(QLatin1Char('_'), Qt::SkipEmptyParts);
    for (QString& word : words)
        word[0] = word.at(0).toUpper();
    return words.join(QLatin1Char(' '));
}

QList<Line> lossesOf(const WorldSpace::WorldIds& world, const QHash<QByteArray, QString>& away)
{
    QMap<QString, Loss> losses;
    const auto weigh = [&](const QHash<QByteArray, int>& there, auto list) {
        for (auto it = there.constBegin(); it != there.constEnd(); ++it) {
            if (const auto mod = away.constFind(spaceOf(it.key())); mod != away.constEnd())
                (losses[*mod].*list).append({ it.value(), it.key() });
        }
    };
    weigh(world.blocks, &Loss::blocks);
    weigh(world.things, &Loss::things);
    weigh(world.carried, &Loss::carried);
    weigh(world.places, &Loss::places);
    weigh(world.creatures, &Loss::creatures);
    for (Loss& loss : losses) {
        for (auto* list : { &loss.blocks, &loss.things, &loss.carried, &loss.places, &loss.creatures })
            std::sort(list->begin(), list->end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    }
    QStringList order = losses.keys();
    std::stable_sort(order.begin(), order.end(), [&losses](const QString& a, const QString& b) { return losses.value(a).weight() > losses.value(b).weight(); });
    QList<Line> out;
    for (const QString& mod : std::as_const(order))
        out.append({ QStringLiteral("loss"), mod, whatOf(losses.value(mod)), {} });
    return out;
}

Verdict judge(const Facts& facts)
{
    Verdict out;
    const auto ownerIn = [&facts](const WorldSpace::KnownIds& mods, const QByteArray& space) { return facts.titles.value(mods.spaces.value(space)); };
    const auto titleOf = [&](const QByteArray& space) {
        const QString before = ownerIn(facts.had, space);
        const QString title = before.isEmpty() ? ownerIn(facts.has, space) : before;
        return title.isEmpty() ? spaceName(space) : title;
    };
    QSet<QString> gone(facts.without.cbegin(), facts.without.cend());
    QSet<QString> apart;  // mods the player has and that were not in the copy, because only the player can download them
    for (const ByHand& mod : facts.byHand) {
        if (!mod.file.isEmpty())
            apart.insert(mod.title);
    }
    gone.unite(apart);
    // Other mods write into a mod's namespace, so that it is still there does not mean the mod is.
    const auto absent = [&](const QByteArray& space) {
        if (!facts.has.spaces.contains(space))
            return true;
        const QString before = ownerIn(facts.had, space);
        return gone.contains(before) && ownerIn(facts.has, space) != before;
    };
    // What is missing without those says nothing about the version.
    QSet<QByteArray> held;
    for (auto it = facts.had.spaces.constBegin(); it != facts.had.spaces.constEnd(); ++it) {
        if (apart.contains(facts.titles.value(it.value())) && absent(it.key()))
            held.insert(it.key());
    }
    // A mod whose file could not be read may bring anything, and may have brought anything.
    QStringList shut = facts.had.unread + facts.has.unread;
    shut.removeDuplicates();
    const bool certain = shut.isEmpty() && facts.world.whole && facts.world.unread == 0;

    // ---- What the whole world has in it against what the new mods know
    QMap<QByteArray, Loss> losses;
    QMap<QByteArray, Loss> missed;  // the same, of the mods that were not in the copy
    QStringList strangers;
    const auto weigh = [&](const QHash<QByteArray, int>& there, const auto& knows, auto list, bool pictured) {
        for (auto it = there.constBegin(); it != there.constEnd(); ++it) {
            const QByteArray space = spaceOf(it.key());
            if (space == "minecraft" || (pictured && knows(facts.has, it.key())))
                continue;
            if (!absent(space)) {
                // It was known before and is not now. One that had no picture before either is told by nothing.
                if (pictured && knows(facts.had, it.key()))
                    (losses[space].*list).append({ it.value(), it.key() });
            } else if (facts.had.spaces.contains(space)) {
                Loss& loss = held.contains(space) ? missed[space] : losses[space];
                (loss.*list).append({ it.value(), it.key() });
                loss.whole = true;
            } else if (list != &Loss::places) {
                // Places can be a data pack's, and those stay with the world.
                strangers.append(spaceName(space));
            }
        }
    };
    const auto knowsBlock = [](const WorldSpace::KnownIds& known, const QByteArray& id) { return known.blocks.contains(id); };
    const auto knowsThing = [](const WorldSpace::KnownIds& known, const QByteArray& id) { return known.things.contains(id) || known.blocks.contains(id); };
    const auto knowsPlace = [](const WorldSpace::KnownIds& known, const QByteArray& id) { return known.places.contains(id); };
    weigh(facts.world.blocks, knowsBlock, &Loss::blocks, true);
    weigh(facts.world.things, knowsThing, &Loss::things, true);
    weigh(facts.world.carried, knowsThing, &Loss::carried, true);
    weigh(facts.world.places, knowsPlace, &Loss::places, true);
    // Creatures have no picture under their name in a jar: only a mod that is gone altogether says anything about them.
    weigh(facts.world.creatures, knowsThing, &Loss::creatures, false);

    // ---- What only the player can get, with what the world has of it: without that there is no answer
    QSet<QString> wanted;
    for (auto it = missed.constBegin(); it != missed.constEnd(); ++it)
        wanted.insert(titleOf(it.key()));
    for (const ByHand& mod : facts.byHand) {
        QString detail;
        if (mod.file.isEmpty()) {
            detail = Words::tr("Another mod needs it, and it was not in the test.");
        } else if (wanted.contains(mod.title)) {
            QStringList parts;
            for (auto it = missed.constBegin(); it != missed.constEnd(); ++it) {
                if (titleOf(it.key()) == mod.title)
                    parts.append(whatOf(*it));
            }
            detail = Words::tr("Your world has something from it: %1.").arg(parts.join(QStringLiteral("; ")));
        } else {
            detail = certain ? Words::tr("Portal found nothing from it in your world. Without the new version it is switched off.")
                             : Words::tr("Not all of your world could be read, so whether it has something from this mod can't be told. Without the new version it is switched off.");
        }
        out.lines.append({ QStringLiteral("fetch"), mod.title, detail, mod.page });
    }

    QList<QByteArray> order = losses.keys();
    std::sort(order.begin(), order.end(), [&losses](const QByteArray& a, const QByteArray& b) { return losses.value(a).weight() > losses.value(b).weight(); });
    for (const QByteArray& space : std::as_const(order)) {
        const Loss& loss = losses[space];
        const QString title = titleOf(space);
        out.lines.append({ QStringLiteral("loss"),
                           loss.whole ? Words::tr("%1 is not in %2").arg(title, facts.version) : Words::tr("%1 no longer has some of what is in your world").arg(title),
                           !loss.whole            ? whatOf(loss) + QLatin1Char('.')
                           : loss.blocks.isEmpty() ? Words::tr("%1. All of it would be gone.").arg(whatOf(loss))
                                                   : Words::tr("%1. All of it would be gone, and its blocks leave holes.").arg(whatOf(loss)),
                           {} });
    }
    if (order.isEmpty() && missed.isEmpty() && strangers.isEmpty() && certain && facts.world.chunks > 0)
        out.lines.append({ QStringLiteral("good"), Words::tr("Every block has a place in it"),
                           Words::tr("Portal read all %Ln chunks of your world and compared them with the mods for this version.", "", facts.world.chunks), {} });

    // Mods that go although nothing of theirs is in the world: a map, a menu. Worth knowing, no loss to it.
    QStringList alsoGone;
    for (const QString& mod : facts.without) {
        const bool told = std::any_of(order.cbegin(), order.cend(), [&](const QByteArray& space) { return titleOf(space) == mod; });
        if (!told)
            alsoGone.append(mod);
    }
    if (!alsoGone.isEmpty()) {
        const QString title = alsoGone.size() == 1 ? Words::tr("%1 has no version for it").arg(alsoGone.first()) : Words::tr("%Ln mods have no version for it", "", static_cast<int>(alsoGone.size()));
        // Only what was looked at is said to be free of them.
        QString detail = !certain                    ? Words::tr("Not all of your world and mods could be read, so whether something from there is lost can't be told.")
                         : facts.world.placesByNumber ? Words::tr("Portal found nothing from there in the blocks, chests and creatures of your world. Biomes can't be told in a world this old.")
                                                      : Words::tr("Portal found nothing from there in the blocks, chests, creatures and places of your world. What a mod keeps in files of its own, like a map's markers, it did not look at.");
        if (alsoGone.size() > 1)
            detail = some(alsoGone) + QStringLiteral(". ") + detail;
        out.lines.append({ certain ? QStringLiteral("note") : QStringLiteral("unknown"), title, detail, {} });
    }

    // ---- What the game did with the copy
    const bool entered = facts.end == Facts::End::Entered;
    bool lost = !order.isEmpty();
    if (entered) {
        if (!facts.saved)
            out.lines.append({ QStringLiteral("unknown"), Words::tr("The game did not finish saving"), Words::tr("So your inventory and the terrain couldn't be compared.") });
        if (facts.saved) {
            const int before = all(facts.world.carried, held);
            const int after = all(facts.after.carried, held);
            QStringList missing;
            for (auto it = facts.world.carried.constBegin(); it != facts.world.carried.constEnd(); ++it) {
                // Minecraft renames its own things now and then, so for those only the number says something.
                if (spaceOf(it.key()) != "minecraft" && !held.contains(spaceOf(it.key())) && !facts.after.carried.contains(it.key()))
                    missing.append(plain(it.key()));
            }
            missing.sort();
            if (facts.after.unread > 0) {
                out.lines.append({ QStringLiteral("unknown"), Words::tr("Your inventory couldn't be compared"), Words::tr("The game's own file about you could not be read afterwards.") });
            } else if (!missing.isEmpty() || after < before) {
                lost = true;
                out.lines.append({ QStringLiteral("loss"),
                                   before > after ? Words::tr("%Ln stacks are missing from your inventory", "", before - after) : Words::tr("Some items in your inventory are missing"),
                                   missing.isEmpty() ? Words::tr("The game did not say which.") : some(missing, 6) + QLatin1Char('.') });
            } else if (before > 0) {
                out.lines.append({ QStringLiteral("good"), Words::tr("Your inventory is unchanged"), Words::tr("All %Ln stacks, your armor and your ender chest included.", "", before) });
            }
        }
        if (facts.saved && facts.vanished > 0) {
            lost = true;
            out.lines.append({ QStringLiteral("loss"), Words::tr("The game threw %Ln chunks away", "", facts.vanished),
                               Words::tr("They were in the copy before it was opened and not after. Minecraft would build new land there.") });
        } else if (facts.log.badLand() > 0) {
            lost = true;
            out.lines.append({ QStringLiteral("loss"), Words::tr("The game had trouble with some of the land"),
                               Words::tr("It said so %Ln times while the copy was open.", "", facts.log.badLand()) });
        }
        QStringList said;
        for (auto it = facts.log.unknown().constBegin(); it != facts.log.unknown().constEnd(); ++it) {
            if (!losses.contains(spaceOf(it.key())) && !held.contains(spaceOf(it.key())))
                said.append(plain(it.key()));
        }
        said.sort();
        if (!said.isEmpty()) {
            lost = true;
            out.lines.append({ QStringLiteral("loss"), Words::tr("The game did not know some of what it found"), some(said, 6) + QLatin1Char('.') });
        }
    }

    // ---- What nobody can tell
    if (entered && facts.world.chunks > 0) {
        out.lines.append({ QStringLiteral("unknown"),
                           facts.saved && facts.visited > 0 ? Words::tr("The game itself opened %1 of %Ln chunks", "", facts.world.chunks).arg(QLocale().toString(std::min(facts.visited, facts.world.chunks)))
                                                            : Words::tr("The game itself opened only the land around you"),
                           Words::tr("How machines, farms and other mods behave over time only shows when you play there.") });
    }
    if (!strangers.isEmpty()) {
        strangers.removeDuplicates();
        strangers.sort();
        out.lines.append({ QStringLiteral("unknown"), Words::tr("Some of your world belongs to no mod Portal knows"),
                           Words::tr("Its ID is %1. Portal can't tell which mod that is, or whether it stays.").arg(some(strangers)), {} });
    }
    if (!shut.isEmpty())
        out.lines.append({ QStringLiteral("unknown"), Words::tr("Some mod files could not be read"), some(shut) + QLatin1Char('.'), {} });
    if (!facts.unsure.isEmpty())
        out.lines.append({ QStringLiteral("unknown"),
                           facts.unsure.size() == 1 ? Words::tr("It isn't known whether %1 works with this version").arg(facts.unsure.first()) : Words::tr("It isn't known whether %Ln mods work with this version", "", static_cast<int>(facts.unsure.size())),
                           facts.unsure.size() == 1 ? Words::tr("Neither Modrinth nor CurseForge knows the file. It was tried as it is.") : Words::tr("%1. They were tried as they are.").arg(some(facts.unsure)) });
    if (facts.world.unread > 0)
        out.lines.append({ QStringLiteral("unknown"),
                           Words::tr("%Ln chunks or files of your world could not be read", "", facts.world.unread),
                           Words::tr("This result says nothing about what is in them.") });

    // ---- The answer
    switch (facts.end) {
        case Facts::End::Entered:
            if (!wanted.isEmpty())
                break;
            out.outcome = lost ? QStringLiteral("loses") : QStringLiteral("works");
            out.title = lost ? Words::tr("It opens, but not all of it survives") : Words::tr("Your world opens in %1").arg(facts.version);
            out.detail = lost ? Words::tr("The copy opened in %1. This is what would be gone.").arg(facts.version) : Words::tr("Nothing Portal can check is lost.");
            break;
        case Facts::End::Crashed:
            out.outcome = QStringLiteral("fails");
            out.title = facts.log.entered() ? Words::tr("It opens, and then the game stops") : Words::tr("%1 stops before you are in the world").arg(facts.version);
            out.detail = facts.crash.isEmpty() ? Words::tr("The game closed without saying why.") : facts.crashWhy.isEmpty() ? facts.crash : facts.crash + QStringLiteral(". ") + facts.crashWhy;
            break;
        case Facts::End::Asked:
            out.outcome = QStringLiteral("unsure");
            out.title = Words::tr("Minecraft waited for an answer");
            out.detail = Words::tr("It came up, but did not open the copy by itself. It may have asked something in its window.");
            break;
        case Facts::End::Closed:
            out.outcome = QStringLiteral("unsure");
            out.title = Words::tr("The game was closed too early");
            out.detail = Words::tr("It was not in the world yet, so only the comparison with the mods says anything.");
            break;
        case Facts::End::NotAble:
            if (!wanted.isEmpty())
                break;
            out.outcome = lost ? QStringLiteral("loses") : QStringLiteral("unsure");
            out.title = lost ? Words::tr("Not all of it would survive") : Words::tr("Nothing speaks against it so far");
            out.detail = Words::tr("%1 cannot be told to open a world by itself, so Portal compared your world with the mods and did not start the game.").arg(facts.version);
            break;
        case Facts::End::NeverUp:
            out.outcome = QStringLiteral("unsure");
            out.title = Words::tr("It took too long");
            out.detail = Words::tr("The game had not come up when Portal stopped waiting.");
            break;
    }
    // However it went: it was not the world the player would play.
    if (out.outcome.isEmpty()) {
        QStringList mods(wanted.cbegin(), wanted.cend());
        mods.sort();
        out.outcome = QStringLiteral("part");
        out.title = mods.size() == 1 ? Words::tr("%1 has to be in the test").arg(mods.first()) : Words::tr("%Ln mods have to be in the test", "", static_cast<int>(mods.size()));
        out.detail = mods.size() == 1 ? Words::tr("Only you can download it for this version, and your world has something from it. Get it, leave it in your downloads, and try again.")
                                      : Words::tr("Only you can download them for this version, and your world has something from them. Get them, leave them in your downloads, and try again.");
    }
    return out;
}

QJsonObject Verdict::toJson() const
{
    QJsonArray list;
    for (const Line& line : lines)
        list.append(QJsonObject{ { "tone", line.tone }, { "title", line.title }, { "detail", line.detail }, { "page", line.page } });
    return { { "outcome", outcome }, { "title", title }, { "detail", detail }, { "lines", list } };
}

Verdict Verdict::fromJson(const QJsonObject& json)
{
    Verdict out;
    out.outcome = json.value("outcome").toString();
    out.title = json.value("title").toString();
    out.detail = json.value("detail").toString();
    for (const auto& value : json.value("lines").toArray()) {
        const QJsonObject line = value.toObject();
        out.lines.append({ line.value("tone").toString(), line.value("title").toString(), line.value("detail").toString(), line.value("page").toString() });
    }
    return out;
}

}  // namespace WorldTest
