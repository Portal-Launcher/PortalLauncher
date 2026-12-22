// SPDX-License-Identifier: GPL-3.0-only
#include "FrontPlan.h"

#include <QColor>
#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

#include "DiscoverMatch.h"
#include "DiscoverParse.h"

namespace Discovery::Front {

namespace {

constexpr double kDayMs = 24.0 * 60 * 60 * 1000;

const QVariantMap hitOf(const QVariant& entry)
{
    return entry.toMap().value(QStringLiteral("hit")).toMap();
}

QString makerOf(const QVariantMap& hit)
{
    const QString id = hit.value(QStringLiteral("authorId")).toString();
    return hit.value(QStringLiteral("source")).toString() + QLatin1Char('/') + (id.isEmpty() ? hit.value(QStringLiteral("author")).toString().toLower() : id);
}

bool pictured(const QVariantMap& hit)
{
    return !hit.value(QStringLiteral("cover")).toString().isEmpty();
}

}  // namespace

QVariantMap modrinthEntry(const QJsonObject& object, const QString& type)
{
    QVariantMap hit = modrinthHit(object, type);
    if (hit.value(QStringLiteral("group")).toBool() && !object.value(QStringLiteral("organization")).toString().isEmpty())
        hit.insert(QStringLiteral("author"), object.value(QStringLiteral("organization")).toString());
    const QJsonValue color = object.value(QStringLiteral("color"));
    hit.insert(QStringLiteral("ink"), color.isDouble() ? QColor(QRgb(0xff000000u | static_cast<uint>(color.toDouble()))).name() : QString());
    return hit;
}

QVariantMap curseforgeEntry(const QJsonObject& object, const QString& type)
{
    QVariantMap hit = curseforgeHit(object, type);
    hit.insert(QStringLiteral("ink"), QString());
    return hit;
}

bool telling(const QVariantMap& hit)
{
    const QStringList categories = hit.value(QStringLiteral("categories")).toStringList();
    if (categories.contains(QStringLiteral("library")) || categories.contains(QStringLiteral("optimization")))
        return false;
    static const QSet<QString> plain{ QStringLiteral("utility"), QStringLiteral("management"), QStringLiteral("social") };
    return std::any_of(categories.begin(), categories.end(), [](const QString& c) { return !plain.contains(c); });
}

Floors floorsFor(const QString& type)
{
    if (type == QLatin1String("mod"))
        return { 40, 20000, 60000 };
    if (type == QLatin1String("modpack"))
        return { 15, 8000, 60000 };
    return { 10, 4000, 40000 };
}

double ageDays(const QVariantMap& hit, qint64 now)
{
    const double created = hit.value(QStringLiteral("created")).toDouble();
    return created > 0 ? (static_cast<double>(now) - created) / kDayMs : 1e6;
}

bool isLovedNew(const QVariantMap& hit, qint64 now)
{
    const double age = ageDays(hit, now);
    if (age < kNewestDays || age > kNewDays)
        return false;
    const Floors floors = floorsFor(hit.value(QStringLiteral("type")).toString());
    const double follows = hit.value(QStringLiteral("follows")).toDouble();
    // A site that does not count followers says -1.
    return follows < 0 ? hit.value(QStringLiteral("downloads")).toDouble() >= floors.newDownloads : follows >= floors.newFollows;
}

double lovedNewScore(const QVariantMap& hit, qint64 now)
{
    const Floors floors = floorsFor(hit.value(QStringLiteral("type")).toString());
    const double follows = hit.value(QStringLiteral("follows")).toDouble();
    // How many times over its own floor it is, so the two sites can stand in one row.
    const double over = follows < 0 ? hit.value(QStringLiteral("downloads")).toDouble() / floors.newDownloads : follows / floors.newFollows;
    return over / std::sqrt(std::max(1.0, ageDays(hit, now)));
}

bool putAway(const QVariantMap& hit)
{
    static const QRegularExpression said(QStringLiteral("[\\[({]\\s*(archived?|discontinued|abandoned|deprecated|unmaintained|outdated)\\b"
                                                        "|^\\W*(archived|discontinued|deprecated|unmaintained)\\W"
                                                        "|[-:|]\\s*(archived|discontinued|deprecated|unmaintained)\\W*$"),
                                         QRegularExpression::CaseInsensitiveOption);
    return said.match(hit.value(QStringLiteral("title")).toString()).hasMatch();
}

void leaveOutPutAway(QVariantList* entries)
{
    entries->removeIf([](const QVariant& entry) { return putAway(hitOf(entry)); });
}

bool isQuiet(const QVariantMap& hit, qint64 now)
{
    const double downloads = hit.value(QStringLiteral("downloads")).toDouble();
    const double updated = hit.value(QStringLiteral("updated")).toDouble();
    const Floors floors = floorsFor(hit.value(QStringLiteral("type")).toString());
    return downloads >= 1500 && downloads <= floors.quietMost && hit.value(QStringLiteral("follows")).toDouble() >= floors.newFollows
        && ageDays(hit, now) > kNewDays && static_cast<double>(now) - updated < 365 * kDayMs;
}

double quietScore(const QVariantMap& hit)
{
    return hit.value(QStringLiteral("follows")).toDouble() / std::max(1.0, hit.value(QStringLiteral("downloads")).toDouble());
}

QStringList distinctive(const QList<QVariantMap>& mods, const QHash<QString, qint64>& packsWith, int most)
{
    struct Candidate {
        QString key;
        qint64 packs;
    };
    QList<Candidate> found;
    for (const QVariantMap& mod : mods) {
        const QString key = mod.value(QStringLiteral("id")).toString();
        const qint64 packs = packsWith.value(key, -1);
        // Fewer than this and there is nothing to share it with.
        if (packs >= 30 && telling(mod))
            found.append({ key, packs });
    }
    std::stable_sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) { return a.packs < b.packs; });
    QStringList out;
    for (const Candidate& candidate : found.mid(0, most))
        out.append(candidate.key);
    return out;
}

QList<Company> company(const QList<QStringList>& carried, const QSet<QString>& have, int least)
{
    QHash<QString, int> count;
    for (const QStringList& pack : carried) {
        for (const QString& key : QSet<QString>(pack.begin(), pack.end())) {
            if (!have.contains(key))
                count[key]++;
        }
    }
    QList<Company> out;
    for (auto it = count.constBegin(); it != count.constEnd(); ++it) {
        if (it.value() >= least)
            out.append({ it.key(), it.value() });
    }
    std::sort(out.begin(), out.end(), [](const Company& a, const Company& b) { return a.packs != b.packs ? a.packs > b.packs : a.key < b.key; });
    return out;
}

QString sameName(const QVariantMap& hit)
{
    return hit.value(QStringLiteral("type")).toString() + QLatin1Char('/') + normalisedName(hit.value(QStringLiteral("title")).toString());
}

QVariantList settle(const QList<Shelf>& shelves, const std::function<bool(const QVariantMap& hit)>& have)
{
    QVariantList page;
    QSet<QString> used;
    for (const Shelf& shelf : shelves) {
        QVariantList kept;
        QSet<QString> mine;
        QHash<QString, int> makers;
        for (const QVariant& entry : shelf.entries) {
            const QVariantMap hit = hitOf(entry);
            // A collection, or a line that is not about one project, stands as it is.
            if (hit.isEmpty()) {
                kept.append(entry);
                continue;
            }
            const QString name = sameName(hit);
            if (used.contains(name) || mine.contains(name) || (!shelf.owned && have(hit)))
                continue;
            int& times = makers[makerOf(hit)];
            if (times >= shelf.each)
                continue;
            times++;
            mine.insert(name);
            kept.append(entry);
            if (kept.size() >= shelf.most)
                break;
        }
        // Dropped whole, and what it would have shown is free for the sections after it.
        if (kept.size() < shelf.least)
            continue;
        used.unite(mine);
        QString reason = shelf.reason;
        // One reason for all of them is said once, above them, and each has room for what it is.
        const QVariantMap first = kept.isEmpty() ? QVariantMap() : kept.first().toMap();
        const QString same = first.value(QStringLiteral("why")).toString();
        if (kept.size() > 1 && !same.isEmpty() &&
            std::all_of(kept.cbegin(), kept.cend(), [&same](const QVariant& entry) { return !hitOf(entry).isEmpty() && entry.toMap().value(QStringLiteral("why")).toString() == same; })) {
            reason = first.value(QStringLiteral("together"), same).toString();
            for (QVariant& entry : kept) {
                QVariantMap row = entry.toMap();
                row.insert(QStringLiteral("why"), QString());
                entry = row;
            }
        }
        QVariantMap section = shelf.extra;
        section.insert(QStringLiteral("key"), shelf.key);
        section.insert(QStringLiteral("form"), shelf.form);
        section.insert(QStringLiteral("title"), shelf.title);
        section.insert(QStringLiteral("reason"), reason);
        section.insert(QStringLiteral("more"), shelf.more);
        section.insert(QStringLiteral("items"), kept);
        page.append(section);
    }
    return page;
}

Shelf again(const QVariantMap& section, Shelf shelf)
{
    shelf.extra = section;
    const auto take = [&shelf](const char* key) { return shelf.extra.take(QLatin1String(key)); };
    shelf.key = take("key").toString();
    shelf.form = take("form").toString();
    shelf.title = take("title").toString();
    shelf.reason = take("reason").toString();
    shelf.more = take("more").toBool();
    shelf.entries = take("items").toList();
    return shelf;
}

bool samePage(const QVariantList& one, const QVariantList& other)
{
    const auto said = [](const QVariantList& page) {
        QList<QStringList> out;
        for (const QVariant& value : page) {
            const QVariantMap section = value.toMap();
            QStringList row{ section.value(QStringLiteral("key")).toString(), section.value(QStringLiteral("instanceId")).toString() };
            for (const QVariant& item : section.value(QStringLiteral("items")).toList()) {
                const QVariantMap map = item.toMap();
                const QVariantMap hit = hitOf(item);
                // A collection, a creator and a kind have an ID or a key of their own.
                row.append(!hit.isEmpty() ? hit.value(QStringLiteral("id")).toString() : map.contains(QStringLiteral("id")) ? map.value(QStringLiteral("id")).toString() : map.value(QStringLiteral("key")).toString());
            }
            out.append(row);
        }
        return out;
    };
    return said(one) == said(other);
}

QVariantList without(const QVariantList& sections, const QSet<QString>& people)
{
    QVariantList out;
    for (const QVariant& value : sections) {
        QVariantMap section = value.toMap();
        const QVariantList items = section.value(QStringLiteral("items")).toList();
        QVariantList left;
        for (const QVariant& item : items) {
            const QVariantList because = item.toMap().value(QStringLiteral("people")).toList();
            if (std::none_of(because.cbegin(), because.cend(), [&people](const QVariant& one) { return people.contains(one.toMap().value(QStringLiteral("id")).toString()); }))
                left.append(item);
        }
        if (left.isEmpty() && !items.isEmpty())
            continue;
        if (left.size() < items.size())
            section.insert(QStringLiteral("items"), left);
        out.append(section);
    }
    return out;
}

QVariantList lead(const QVariantList& picked, const QList<Shelf>& from, const std::function<bool(const QVariantMap& hit)>& have, int most)
{
    QVariantList out;
    QSet<QString> used;
    QSet<QString> makers;
    // Everything up here says why it is here. What its own shelf left unsaid, the shelf says.
    const auto take = [&](const QVariant& entry, const Shelf& shelf) {
        const QVariantMap hit = hitOf(entry);
        if (out.size() >= most || hit.isEmpty() || !pictured(hit) || used.contains(sameName(hit)) || makers.contains(makerOf(hit)) || have(hit))
            return false;
        used.insert(sameName(hit));
        makers.insert(makerOf(hit));
        QVariantMap row = entry.toMap();
        if (row.value(QStringLiteral("why")).toString().isEmpty())
            row.insert(QStringLiteral("why"), shelf.reason);
        // Whose mods it goes with, and which version it was found for.
        for (const QString& key : { QStringLiteral("instanceId"), QStringLiteral("version"), QStringLiteral("loader") }) {
            if (const QString said = shelf.extra.value(key).toString(); !said.isEmpty())
                row.insert(key, said);
        }
        out.append(row);
        return true;
    };
    for (const QVariant& entry : picked)
        take(entry, {});
    // One from each shelf in turn, so the five are not five of the same.
    QList<qsizetype> at(from.size(), 0);
    bool moved = true;
    while (out.size() < most && moved) {
        moved = false;
        for (qsizetype i = 0; i < from.size() && out.size() < most; i++) {
            while (at[i] < from.at(i).entries.size()) {
                if (take(from.at(i).entries.at(at[i]++), from.at(i))) {
                    moved = true;
                    break;
                }
            }
        }
    }
    return out;
}

}  // namespace Discovery::Front
