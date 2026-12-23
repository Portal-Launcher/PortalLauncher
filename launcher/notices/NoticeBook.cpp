// SPDX-License-Identifier: GPL-3.0-only
#include "NoticeBook.h"

#include <QJsonArray>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <array>

namespace Notices {

namespace {

constexpr int FOLD_ABOVE = 3;
constexpr qint64 DAY = 24LL * 3600 * 1000;
// A key nobody has mentioned for this long is forgotten.
constexpr qint64 FORGET_AFTER = 90 * DAY;
constexpr qsizetype MOST_PAST = 2000;
constexpr qsizetype MOST_TOLD = 200;

constexpr std::array ACTS{ Act::Answer, Act::Fix, Act::Update, Act::See };

QString nameOf(Act act)
{
    switch (act) {
        case Act::Answer:
            return QStringLiteral("answer");
        case Act::Fix:
            return QStringLiteral("fix");
        case Act::Update:
            return QStringLiteral("update");
        case Act::See:
            break;
    }
    return QStringLiteral("see");
}

Act actFrom(const QString& name)
{
    for (const Act act : ACTS) {
        if (nameOf(act) == name)
            return act;
    }
    return Act::See;
}

QString nameOf(Weight weight)
{
    return weight == Weight::Now ? QStringLiteral("now") : weight == Weight::Quiet ? QStringLiteral("quiet") : QStringLiteral("soon");
}

Weight weightFrom(const QString& name)
{
    return name == QLatin1String("now") ? Weight::Now : name == QLatin1String("quiet") ? Weight::Quiet : Weight::Soon;
}

}  // namespace

QVariantMap Notice::toMap() const
{
    return { { "key", key },       { "stamp", stamp },         { "act", nameOf(act) },         { "weight", nameOf(weight) },
             { "title", title },   { "detail", detail },       { "person", person },           { "image", image },
             { "icon", icon },     { "button", button },       { "page", page },               { "args", args },
             { "action", action }, { "fold", fold },           { "folded", folded },           { "foldedPage", foldedPage },
             { "foldedArgs", foldedArgs }, { "ownCard", ownCard }, { "ownRow", ownRow },       { "at", at },
             { "until", until },   { "counts", counts } };
}

Notice Notice::fromMap(const QVariantMap& map)
{
    const auto text = [&map](const char* name) { return map.value(QLatin1String(name)).toString(); };
    Notice n;
    n.key = text("key");
    n.stamp = text("stamp");
    n.counts = map.value(QStringLiteral("counts")).toBool();
    n.act = actFrom(text("act"));
    n.weight = weightFrom(text("weight"));
    n.title = text("title");
    n.detail = text("detail");
    n.person = text("person");
    n.image = text("image");
    n.icon = text("icon");
    n.button = text("button");
    n.page = text("page");
    n.args = map.value(QStringLiteral("args")).toMap();
    n.action = text("action");
    n.fold = text("fold");
    n.folded = text("folded");
    n.foldedPage = text("foldedPage");
    n.foldedArgs = map.value(QStringLiteral("foldedArgs")).toMap();
    n.ownCard = map.value(QStringLiteral("ownCard")).toBool();
    n.ownRow = map.value(QStringLiteral("ownRow")).toBool();
    n.at = static_cast<qint64>(map.value(QStringLiteral("at")).toDouble());
    n.until = static_cast<qint64>(map.value(QStringLiteral("until")).toDouble());
    return n;
}

QJsonObject Notice::toJson() const
{
    return QJsonObject::fromVariantMap(toMap());
}

Notice Notice::fromJson(const QJsonObject& json)
{
    return fromMap(json.toVariantMap());
}

QString Book::heading(Act act)
{
    switch (act) {
        case Act::Answer:
            return tr("Waiting for your answer");
        case Act::Fix:
            return tr("Needs a look");
        case Act::Update:
            return tr("Updates");
        case Act::See:
            break;
    }
    return tr("Good to know");
}

bool Book::put(const Notice& notice, const QString& source, qint64 now)
{
    if (notice.key.isEmpty() || notice.title.isEmpty())
        return false;
    Notice n = notice;
    Past& past = m_past[n.key];
    if (n.counts && past.stamp.toLongLong() > n.stamp.toLongLong())
        n.stamp = past.stamp;
    const auto known = m_entries.constFind(n.key);
    if (n.at <= 0)
        n.at = known != m_entries.constEnd() && known->notice.stamp == n.stamp ? known->notice.at : now;

    const bool news = past.last == 0 || past.stamp != n.stamp;
    if (news)
        past = Past{ n.stamp, false, false, false, now };
    past.last = now;

    if (known != m_entries.constEnd() && known->notice == n && known->source == source)
        return false;
    const bool whilePlaying = news ? m_playing : (known != m_entries.constEnd() ? known->whilePlaying : m_playing && !past.said);
    m_entries.insert(n.key, Entry{ n, source, whilePlaying });
    return true;
}

bool Book::publish(const QString& source, const QList<Notice>& all, qint64 now)
{
    bool changed = false;
    QSet<QString> there;
    for (const Notice& notice : all) {
        there.insert(notice.key);
        changed |= put(notice, source, now);
    }
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (it->source == source && !there.contains(it.key())) {
            it = m_entries.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    forgetOld(now);
    return changed;
}

bool Book::tell(const Notice& notice, qint64 now)
{
    if (!put(notice, {}, now))
        return false;
    // Somebody who never opens the bell must not end up with a file that only grows: the oldest goes.
    QList<const Entry*> told;
    for (const Entry& entry : std::as_const(m_entries)) {
        if (entry.source.isEmpty())
            told.append(&entry);
    }
    if (told.size() > MOST_TOLD) {
        const auto oldest = std::min_element(told.cbegin(), told.cend(), [](const Entry* a, const Entry* b) { return a->notice.at < b->notice.at; });
        const QString key = (*oldest)->notice.key;
        m_entries.remove(key);
    }
    forgetOld(now);
    return true;
}

bool Book::settle(const QString& key)
{
    return m_entries.remove(key) > 0;
}

bool Book::settleAll(const QString& prefix)
{
    if (prefix.isEmpty())
        return false;
    return m_entries.removeIf([&prefix](const QMap<QString, Entry>::iterator it) { return it.key().startsWith(prefix); }) > 0;
}

bool Book::putAway(const QString& key)
{
    const auto it = m_entries.constFind(key);
    if (it == m_entries.constEnd())
        return false;
    Past& past = m_past[key];
    past.away = past.seen = past.said = true;
    if (it->source.isEmpty())
        m_entries.erase(it);
    return true;
}

bool Book::shown(const Entry& entry) const
{
    return !m_past.value(entry.notice.key).away;
}

bool Book::see()
{
    bool changed = false;
    for (const Entry& entry : std::as_const(m_entries)) {
        Past& past = m_past[entry.notice.key];
        if (past.seen && past.said)
            continue;
        // Read in the list is as good as said.
        past.seen = past.said = true;
        changed = true;
    }
    return changed;
}

bool Book::tidy(qint64 now)
{
    return m_entries.removeIf([now](const QMap<QString, Entry>::iterator it) {
        return it->notice.until > 0 && it->notice.until <= now;
    }) > 0;
}

qint64 Book::nextEnd() const
{
    qint64 next = 0;
    for (const Entry& entry : m_entries) {
        if (entry.notice.until > 0 && (next == 0 || entry.notice.until < next))
            next = entry.notice.until;
    }
    return next;
}

void Book::setPlaying(bool playing)
{
    m_playing = playing;
}

std::optional<Saying> Book::say(qint64 now)
{
    if (m_playing)
        return {};
    tidy(now);
    QList<const Entry*> fresh;
    bool played = false;
    for (const Entry* entry : inOrder()) {
        Past& past = m_past[entry->notice.key];
        if (past.said || entry->notice.weight != Weight::Now)
            continue;
        past.said = true;
        // It was read in the list before there was a moment to say it.
        if (past.seen)
            continue;
        // Its own card came up when it happened. During a game no card does.
        if (entry->notice.ownCard && !entry->whilePlaying)
            continue;
        played |= entry->whilePlaying;
        fresh.append(entry);
    }
    if (fresh.isEmpty())
        return {};

    const auto kindOf = [](Act act) { return act == Act::Fix ? QStringLiteral("warning") : QStringLiteral("info"); };
    if (fresh.size() == 1) {
        const Notice& n = fresh.first()->notice;
        return Saying{ kindOf(n.act), n.title, n.detail, n.button, n.key, 1 };
    }

    // By what there is to do, the way the list is.
    QStringList parts;
    bool fix = false;
    for (const Act act : ACTS) {
        const int many = static_cast<int>(std::count_if(fresh.cbegin(), fresh.cend(), [act](const Entry* e) { return e->notice.act == act; }));
        if (many == 0)
            continue;
        fix |= act == Act::Fix;
        switch (act) {
            case Act::Answer:
                parts.append(tr("%Ln wait for your answer", "", many));
                break;
            case Act::Fix:
                parts.append(tr("%Ln need a look", "", many));
                break;
            case Act::Update:
                parts.append(tr("%Ln updates", "", many));
                break;
            case Act::See:
                parts.append(tr("%Ln things to know", "", many));
                break;
        }
    }
    const int count = static_cast<int>(fresh.size());
    return Saying{ kindOf(fix ? Act::Fix : Act::See), played ? tr("While you played") : tr("%Ln things came in", "", count),
                   parts.join(QStringLiteral(", ")), tr("Show"), {}, count };
}

int Book::unseen() const
{
    return static_cast<int>(std::count_if(m_entries.cbegin(), m_entries.cend(), [this](const Entry& entry) {
        return entry.notice.weight != Weight::Quiet && !m_past.value(entry.notice.key).seen;
    }));
}

int Book::count() const
{
    return static_cast<int>(std::count_if(m_entries.cbegin(), m_entries.cend(), [this](const Entry& entry) { return !entry.notice.ownRow && shown(entry); }));
}

std::optional<Notice> Book::find(const QString& key) const
{
    const auto it = m_entries.constFind(key);
    if (it == m_entries.constEnd())
        return {};
    return it->notice;
}

QList<const Book::Entry*> Book::inOrder() const
{
    QList<const Entry*> all;
    for (const Entry& entry : m_entries) {
        if (shown(entry))
            all.append(&entry);
    }
    std::stable_sort(all.begin(), all.end(), [](const Entry* a, const Entry* b) {
        if (a->notice.act != b->notice.act)
            return a->notice.act < b->notice.act;
        return a->notice.at > b->notice.at;
    });
    return all;
}

QVariantList Book::rows(const QStringList& open) const
{
    QList<const Entry*> all = inOrder();
    all.removeIf([](const Entry* entry) { return entry->notice.ownRow; });

    QHash<QString, int> alike;
    QSet<Act> acts;
    for (const Entry* entry : std::as_const(all)) {
        acts.insert(entry->notice.act);
        if (!entry->notice.fold.isEmpty())
            alike[entry->notice.fold]++;
    }

    QVariantList out;
    QSet<QString> folded;
    const auto fresh = [this](const Notice* one) { return !m_past.value(one->key).seen; };
    const auto add = [&out, &fresh](const Notice& one, bool inside) {
        QVariantMap row = one.toMap();
        row.insert(QStringLiteral("type"), QStringLiteral("row"));
        row.insert(QStringLiteral("inside"), inside);
        row.insert(QStringLiteral("fresh"), fresh(&one));
        out.append(row);
    };
    std::optional<Act> under;
    for (const Entry* entry : std::as_const(all)) {
        const Notice& n = entry->notice;
        // One kind of thing needs no headings.
        if (acts.size() > 1 && under != n.act)
            out.append(QVariantMap{ { "type", "head" }, { "key", "head." + nameOf(n.act) }, { "title", heading(n.act) } });
        under = n.act;

        const int many = n.fold.isEmpty() || n.folded.isEmpty() ? 0 : alike.value(n.fold);
        if (many <= FOLD_ABOVE) {
            add(n, false);
            continue;
        }
        if (folded.contains(n.fold))
            continue;
        folded.insert(n.fold);
        QList<const Notice*> inside;
        for (const Entry* other : std::as_const(all)) {
            if (other->notice.fold == n.fold)
                inside.append(&other->notice);
        }
        QStringList names;
        for (const Notice* one : inside.first(FOLD_ABOVE))
            names.append(one->title);
        QVariantMap row = n.toMap();
        row.insert(QStringLiteral("type"), QStringLiteral("fold"));
        row.insert(QStringLiteral("key"), QString(QStringLiteral("fold.") + n.fold));
        row.insert(QStringLiteral("title"), n.folded.arg(many));
        row.insert(QStringLiteral("detail"), tr("%1 and %Ln more", "", static_cast<int>(many - names.size())).arg(names.join(QStringLiteral(", "))));
        row.insert(QStringLiteral("many"), many);
        row.insert(QStringLiteral("open"), open.contains(n.fold));
        row.insert(QStringLiteral("fresh"), std::any_of(inside.cbegin(), inside.cend(), fresh));
        row.insert(QStringLiteral("person"), QString());
        row.insert(QStringLiteral("image"), QString());
        out.append(row);
        if (open.contains(n.fold)) {
            for (const Notice* one : std::as_const(inside))
                add(*one, true);
        }
    }
    return out;
}

void Book::forgetOld(qint64 now)
{
    m_past.removeIf([this, now](const QHash<QString, Past>::iterator it) { return now - it->last > FORGET_AFTER && !m_entries.contains(it.key()); });
    if (m_past.size() <= MOST_PAST)
        return;
    QList<std::pair<qint64, QString>> old;
    for (auto it = m_past.cbegin(); it != m_past.cend(); ++it) {
        if (!m_entries.contains(it.key()))
            old.append({ it->last, it.key() });
    }
    std::sort(old.begin(), old.end());
    const qsizetype spare = std::min(old.size(), m_past.size() - MOST_PAST);
    for (qsizetype i = 0; i < spare; i++)
        m_past.remove(old.at(i).second);
}

QJsonObject Book::toJson() const
{
    QJsonObject past;
    for (auto it = m_past.cbegin(); it != m_past.cend(); ++it) {
        past.insert(it.key(), QJsonObject{ { "stamp", it->stamp },
                                           { "seen", it->seen },
                                           { "said", it->said },
                                           { "away", it->away },
                                           { "last", static_cast<double>(it->last) } });
    }
    QJsonArray told;
    for (const Entry& entry : m_entries) {
        if (entry.source.isEmpty())
            told.append(entry.notice.toJson());
    }
    return { { "version", 1 }, { "past", past }, { "told", told } };
}

bool Book::fromJson(const QJsonObject& json)
{
    if (json.value(QStringLiteral("version")).toInt() != 1)
        return false;
    const QJsonObject past = json.value(QStringLiteral("past")).toObject();
    for (auto it = past.constBegin(); it != past.constEnd(); ++it) {
        const QJsonObject one = it->toObject();
        const Past kept{ one.value(QStringLiteral("stamp")).toString(), one.value(QStringLiteral("seen")).toBool(),
                         one.value(QStringLiteral("said")).toBool(), one.value(QStringLiteral("away")).toBool(),
                         static_cast<qint64>(one.value(QStringLiteral("last")).toDouble()) };
        const auto known = m_past.find(it.key());
        if (known == m_past.end()) {
            m_past.insert(it.key(), kept);
            continue;
        }
        const auto entry = m_entries.find(it.key());
        if (entry != m_entries.end() && entry->notice.counts && kept.stamp.toLongLong() > known->stamp.toLongLong())
            known->stamp = entry->notice.stamp = kept.stamp;
        if (known->stamp == kept.stamp) {
            // Heard again before the file could be read: it is the same news.
            known->seen |= kept.seen;
            known->said |= kept.said;
            known->away |= kept.away;
        }
    }
    for (const QJsonValue value : json.value(QStringLiteral("told")).toArray()) {
        const Notice notice = Notice::fromJson(value.toObject());
        if (!notice.key.isEmpty() && !notice.title.isEmpty() && !m_entries.contains(notice.key))
            m_entries.insert(notice.key, Entry{ notice, {}, false });
    }
    return true;
}

}  // namespace Notices
