// SPDX-License-Identifier: GPL-3.0-only
#include "HeldWords.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QLocale>
#include <QStringList>

#include <algorithm>

namespace PortalAccount {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("PortalAccount::HeldWords", text);
}

// "1 friend", "12 friends", or nothing for none. `many` has %1 where the number goes.
QString several(qint64 n, const QString& one, const QString& many)
{
    return n <= 0 ? QString() : n == 1 ? one : many.arg(QLocale().toString(n));
}

QString joined(QStringList parts)
{
    parts.removeAll(QString());
    return parts.join(QStringLiteral(", "));
}

qint64 countOf(const QJsonObject& from, const char* list)
{
    return from.value(QLatin1String(list)).toArray().size();
}

qint64 number(const QJsonObject& from, const char* key)
{
    return static_cast<qint64>(from.value(QLatin1String(key)).toDouble());
}

QString listName(const QString& key)
{
    if (key == QLatin1String("settings"))
        return tr("launcher settings");
    if (key == QLatin1String("look"))
        return tr("the look of Portal");
    if (key == QLatin1String("favorites"))
        return tr("favorites");
    if (key == QLatin1String("people"))
        return tr("notes about friends");
    if (key == QLatin1String("packs"))
        return tr("instances");
    if (key == QLatin1String("options"))
        return tr("keys, sound, language and chat of Minecraft");
    if (key == QLatin1String("servers"))
        return tr("your server list");
    if (key == QLatin1String("wardrobe"))
        return tr("skins");
    if (key == QLatin1String("hosting"))
        return tr("hosting");
    // One a newer Portal keeps: named as the service names it, never left out.
    return key;
}

}  // namespace

QVariantList heldWords(const QJsonObject& me, const QJsonObject& friends, const QJsonObject& sessions, const QJsonObject& sync, const QJsonObject& stats)
{
    QVariantList out;
    const auto add = [&out](const QString& kind, const QString& what) {
        out.append(QVariantMap{ { QStringLiteral("kind"), kind }, { QStringLiteral("what"), what.isEmpty() ? tr("Nothing") : what } });
    };
    const QJsonObject prefs = me.value(QStringLiteral("prefs")).toObject();
    const QJsonObject used = stats.value(QStringLiteral("used")).toObject();

    add(tr("Your Minecraft name and ID"), me.value(QStringLiteral("name")).toString());
    add(tr("Your choices"), tr("The switches on this page"));
    add(tr("People"), joined({ several(countOf(friends, "friends"), tr("1 friend"), tr("%1 friends")),
                               several(countOf(friends, "incoming") + countOf(friends, "outgoing"), tr("1 waiting request"), tr("%1 waiting requests")),
                               several(countOf(friends, "imported"), tr("1 Modrinth friend not on Portal"), tr("%1 Modrinth friends not on Portal")),
                               several(countOf(friends, "blocked"), tr("1 blocked player"), tr("%1 blocked players")),
                               several(countOf(friends, "turnedDown"), tr("1 player you turned down"), tr("%1 players you turned down")) }));
    // Only while there are any. What was said is on the player's PCs.
    if (number(friends, "messagesWaiting") > 0)
        add(tr("Messages"), several(number(friends, "messagesWaiting"), tr("1 message waiting for your PC"), tr("%1 messages waiting for your PC")));
    add(tr("Where you are signed in"), several(countOf(sessions, "sessions"), tr("1 PC or browser"), tr("%1 PCs and browsers")));

    QStringList links;
    for (const auto& link : me.value(QStringLiteral("links")).toArray())
        links.append(tr("Your ID and name there, %1").arg(link.toObject().value(QStringLiteral("name")).toString()));
    add(tr("Modrinth"), joined(links));

    QStringList lists;
    for (const auto& doc : sync.value(QStringLiteral("documents")).toArray())
        lists.append(listName(doc.toObject().value(QStringLiteral("key")).toString()));
    QString kept = joined({ joined(lists), several(number(sync.value(QStringLiteral("files")).toObject(), "files"), tr("1 small file"), tr("%1 small files")) });
    if (!kept.isEmpty())
        kept[0] = kept.at(0).toUpper();
    add(tr("Saved for your other PCs"), kept);

    int first = 0;
    for (const auto& year : stats.value(QStringLiteral("years")).toArray())
        first = first == 0 ? year.toInt() : std::min(first, year.toInt());
    const QString played = joined({ several(number(used, "plays"), tr("1 session"), tr("%1 sessions")), several(number(used, "worlds"), tr("1 world"), tr("%1 worlds")),
                                    several(number(used, "instances"), tr("1 instance"), tr("%1 instances")), first > 0 ? tr("from %1").arg(first) : QString() });
    add(tr("Play statistics"), !played.isEmpty() || prefs.value(QStringLiteral("stats")).toBool(true) ? played : tr("Nothing (turned off)"));

    const bool helps = prefs.value(QStringLiteral("help")).toBool(false);
    const QString helped = joined({ !used.value(QStringLiteral("pc")).toBool() ? QString()
                                        : prefs.value(QStringLiteral("names")).toBool(false) ? tr("what kind of PC you have, with the names of its processor and graphics card, the country you connect from and how far you got")
                                                                                            : tr("what kind of PC you have, the country you connect from and how far you got"),
                                    helps && number(used, "plays") > 0 ? tr("how your sessions ended") : QString(),
                                    several(number(used, "starts"), tr("1 game start"), tr("%1 game starts")),
                                    several(number(used, "uses"), tr("1 day of feature use"), tr("%1 days of feature use")),
                                    several(number(used, "crashes"), tr("1 crash"), tr("%1 crashes")) });
    add(tr("Help make Portal better"), !helped.isEmpty() || helps ? helped : tr("Nothing (not turned on)"));
    return out;
}

}  // namespace PortalAccount
