// SPDX-License-Identifier: GPL-3.0-only
#include "HelpIndex.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

#include "SettingsRank.h"

namespace PortalSettings {

namespace {

constexpr int kVersion = 1;
constexpr int kMostGuides = 400;

bool plainName(const QString& text)
{
    static const QRegularExpression shape(QStringLiteral("^[a-z0-9][a-z0-9-]{0,79}$"));
    return shape.match(text).hasMatch();
}

// A heading's id may hold letters of any language.
bool plainId(const QString& text)
{
    static const QRegularExpression shape(QStringLiteral("^[\\p{L}\\p{N}\\p{M}_-]{1,160}$"), QRegularExpression::UseUnicodePropertiesOption);
    return shape.match(text).hasMatch();
}

// Chinese, Japanese and Korean words have no spaces to go by, so what was typed is looked for as it is.
bool unspaced(const QString& text)
{
    return std::any_of(text.cbegin(), text.cend(), [](QChar c) { return c.unicode() >= 0x3040 && c.unicode() <= 0xD7FF; });
}

double scoreOf(const RankFields& fields, const RankQuery& query, const QString& typed, bool whole)
{
    const double ranked = rankScore(fields, query, false);
    if (!whole || ranked > 0)
        return ranked;
    if (fields.label.contains(typed, Qt::CaseInsensitive))
        return 60;
    if (fields.keywords.contains(typed, Qt::CaseInsensitive))
        return 45;
    return fields.description.contains(typed, Qt::CaseInsensitive) ? 25 : 0;
}

}  // namespace

const Guide* HelpIndex::guide(const QString& slug) const
{
    const auto it = std::find_if(guides.cbegin(), guides.cend(), [&slug](const Guide& one) { return one.slug == slug; });
    return it == guides.cend() ? nullptr : &*it;
}

QList<GuideHit> HelpIndex::find(const QString& typed, int most) const
{
    QList<GuideHit> hits;
    const QString asked = typed.trimmed();
    const RankQuery query = rankQuery(asked);
    const bool whole = asked.size() > 1 && unspaced(asked);
    if (query.isEmpty() && !whole)
        return hits;
    for (int i = 0; i < guides.size(); ++i) {
        const Guide& one = guides.at(i);
        GuideHit hit;
        hit.index = i;
        hit.score = scoreOf({ {}, one.title, one.words, {}, one.answer }, query, asked, whole);
        for (const Guide::Heading& heading : one.headings) {
            // The guide's own name goes with each part: "back up a world" is in the guide about worlds.
            const double score = 0.92 * scoreOf({ {}, heading.title, {}, one.title, {} }, query, asked, whole);
            if (score > hit.score) {
                hit.score = score;
                hit.part = heading.title;
                hit.at = heading.id;
            }
        }
        if (hit.score > 0)
            hits.append(hit);
    }
    std::stable_sort(hits.begin(), hits.end(), [](const GuideHit& a, const GuideHit& b) { return a.score > b.score; });
    if (hits.size() > most)
        hits.resize(std::max(0, most));
    return hits;
}

HelpIndex readHelpIndex(const QByteArray& json)
{
    HelpIndex out;
    const QJsonObject all = QJsonDocument::fromJson(json).object();
    if (all.value(QLatin1String("v")).toInt() != kVersion)
        return out;
    out.version = all.value(QLatin1String("version")).toString();
    const QJsonArray list = all.value(QLatin1String("articles")).toArray();
    for (const QJsonValue& value : list) {
        const QJsonObject one = value.toObject();
        Guide guide;
        guide.slug = one.value(QLatin1String("slug")).toString();
        guide.title = one.value(QLatin1String("title")).toString().simplified();
        guide.answer = one.value(QLatin1String("answer")).toString().simplified();
        guide.words = one.value(QLatin1String("words")).toString();
        guide.english = one.contains(QLatin1String("l"));
        if (!plainName(guide.slug) || guide.title.isEmpty())
            continue;
        const QJsonArray heads = one.value(QLatin1String("heads")).toArray();
        for (const QJsonValue& head : heads) {
            const QJsonArray pair = head.toArray();
            const Guide::Heading heading{ pair.at(0).toString().simplified(), pair.at(1).toString() };
            if (!heading.title.isEmpty() && plainId(heading.id))
                guide.headings.append(heading);
        }
        out.guides.append(guide);
        if (out.guides.size() == kMostGuides)
            break;
    }
    return out;
}

QString guideUrl(const QString& page, const QString& languagePath, const QString& slug, const QString& version, const QString& system, const QString& at)
{
    QString url = page.arg(slug);
    if (!languagePath.isEmpty()) {
        const qsizetype host = url.indexOf(QLatin1String("://"));
        const qsizetype path = url.indexOf(QLatin1Char('/'), host < 0 ? 0 : host + 3);
        if (path > 0)
            url.insert(path, QLatin1Char('/') + languagePath);
    }
    QStringList said;
    if (!version.isEmpty())
        said << QStringLiteral("v=") + version;
    if (!system.isEmpty())
        said << QStringLiteral("os=") + system;
    if (!at.isEmpty())
        said << QStringLiteral("at=") + at;
    return said.isEmpty() ? url : url + QLatin1Char('#') + said.join(QLatin1Char('&'));
}

}  // namespace PortalSettings
