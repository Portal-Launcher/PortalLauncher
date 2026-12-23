// SPDX-License-Identifier: GPL-3.0-only
#include "YearBackend.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QJsonArray>
#include <QSet>
#include <QTimeZone>
#include <QtConcurrentRun>

#include <algorithm>

#include "Application.h"
#include "EveningsBackend.h"
#include "InstanceItem.h"
#include "PrivateServers.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "StatsBackend.h"
#include "evenings/EveningKeeper.h"
#include "portalaccount/Service.h"

namespace Portal {

using Evenings::EveningKeeper;
using PortalAccount::Reply;
using PortalAccount::Service;

namespace {

constexpr qsizetype kListed = 12;
constexpr qsizetype kAdvancements = 60;

double num(qint64 value)
{
    return static_cast<double>(value);
}

QString me()
{
    return Service::available() && Service::get()->signedIn() ? Service::get()->id() : QString();
}

QString keyOf(const QString& account, int year)
{
    return account + QLatin1Char('/') + QString::number(year);
}

QPair<qint64, qint64> monthOf(int year, int month)
{
    const QDate first(year, month, 1);
    const QTimeZone zone = QTimeZone::systemTimeZone();
    return { first.startOfDay(zone).toMSecsSinceEpoch(), first.addMonths(1).startOfDay(zone).toMSecsSinceEpoch() };
}

// The most first, and no more than are shown.
QVariantList bySeconds(const QHash<QString, qint64>& sums, const char* key)
{
    QList<QPair<qint64, QString>> order;
    for (auto it = sums.cbegin(); it != sums.cend(); ++it)
        order.append({ -it.value(), it.key() });
    std::sort(order.begin(), order.end());
    QVariantList out;
    for (const auto& [seconds, name] : std::as_const(order)) {
        if (out.size() >= kListed)
            break;
        if (-seconds >= 60)
            out.append(QVariantMap{ { QLatin1String(key), name }, { "seconds", num(-seconds) } });
    }
    return out;
}

}  // namespace

YearBackend::YearBackend(Window* window)
    : QObject(window), m_window(window), m_library(window->library()), m_stats(StatsBackend::of(window)), m_book(QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("portal-years.json")))
{
    m_writer.setMaxThreadCount(1);
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, &YearBackend::save);
    m_book.load();
    if (auto* evenings = EveningsBackend::of(window)) {
        connect(evenings, &EveningsBackend::changed, this, [this] {
            m_here.clear();
            bump();
        });
    }
    if (Service::available()) {
        connect(Service::get(), &Service::accountDropped, this, [this](const QString& id) {
            if (m_book.forget(id))
                save();
            bump();
        });
        connect(Service::get(), &PortalAccount::Account::stateChanged, this, &YearBackend::bump);
    }
}

YearBackend::~YearBackend()
{
    m_writer.waitForDone();
}

YearBackend* YearBackend::of(Window* window)
{
    if (!window || !window->library())
        return nullptr;
    if (auto* there = window->findChild<YearBackend*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new YearBackend(window);
}

void YearBackend::forget(const QString& account)
{
    YearBackend* year = of(Window::active());
    if (year && year->m_book.forget(account)) {
        year->save();
        year->bump();
    }
}

void YearBackend::bump()
{
    m_revision++;
    emit changed();
}

void YearBackend::want(int year)
{
    const QString account = me();
    if (!account.isEmpty() && !m_state.contains(keyOf(account, year)) && m_book.due(account, year, QDateTime::currentMSecsSinceEpoch(), QTimeZone::systemTimeZone()))
        ask(year);
}

void YearBackend::again(int year)
{
    if (!me().isEmpty() && m_state.value(keyOf(me(), year)) != QLatin1String("loading"))
        ask(year);
}

void YearBackend::ask(int year)
{
    const QString account = me();
    const QString key = keyOf(account, year);
    m_state.insert(key, QStringLiteral("loading"));
    bump();
    Service::get()->call(this, "GET", QStringLiteral("/stats/%1").arg(year), {}, [this, account, key, year](const Reply& reply) {
        if (reply.ok && reply.body.contains(QLatin1String("months"))) {
            m_state.remove(key);
            m_book.put(account, year, { QDateTime::currentMSecsSinceEpoch(), Evenings::YearBook::slim(reply.body) });
            save();
        } else {
            m_state.insert(key, reply.status == 0 ? QStringLiteral("offline") : QStringLiteral("failed"));
        }
        bump();
    });
}

void YearBackend::save()
{
    m_again.stop();
    if (m_book.later())
        return;
    if (!m_book.ready()) {
        if (!m_book.later())
            m_again.start(20 * 1000);
        return;
    }
    m_book.written();
    (void)QtConcurrent::run(&m_writer, [path = m_book.path(), data = m_book.toBytes()] {
        // It is a copy: what is not written now is fetched again another day.
        if (const QString why = KeptFile::save(path, data); !why.isEmpty())
            qWarning().noquote() << "The copy of the year could not be written to" << path << ":" << why;
    });
}

QVariantMap YearBackend::year(int year, bool account) const
{
    const QString who = account ? me() : QString();
    if (who.isEmpty())
        return fromHere(year);
    const auto copy = m_book.copy(who, year);
    const QString state = m_state.value(keyOf(who, year), copy.at > 0 ? QStringLiteral("ready") : QStringLiteral("loading"));
    // Without an answer from the account, this PC tells what it knows; the page says which of the two it is.
    QVariantMap out = copy.at > 0 ? fromAccount(year, copy.body) : fromHere(year);
    out.insert(QStringLiteral("state"), state);
    out.insert(QStringLiteral("at"), num(copy.at));
    return out;
}

QVariantMap YearBackend::fromAccount(int year, const QJsonObject& body) const
{
    QVariantList months;
    const QJsonArray byMonth = body.value(QLatin1String("months")).toArray();
    for (int month = 1; month <= 12 && month <= byMonth.size(); ++month) {
        const auto [from, to] = monthOf(year, month);
        months.append(QVariantMap{ { "from", num(from) }, { "to", num(to) }, { "seconds", byMonth.at(month - 1).toObject().value(QLatin1String("seconds")).toDouble() } });
    }
    // A pack from a site is one instance here when exactly one was made from it.
    const auto instanceOf = [this](const QString& site, const QString& project, const QString& name) {
        QString found;
        for (const InstanceItem* item : m_library ? m_library->instances() : QList<InstanceItem*>()) {
            const bool same = project.isEmpty() ? item->name() == name : item->packProject() == project && (item->packType() == QLatin1String("modrinth")) == (site == QLatin1String("modrinth"));
            if (same && !found.isEmpty())
                return QString();
            if (same)
                found = item->instanceId();
        }
        return found;
    };
    QVariantList packs;
    for (const QJsonValue& value : body.value(QLatin1String("sources")).toArray()) {
        const QJsonObject one = value.toObject();
        const QString name = one.value(QLatin1String("name")).toString();
        packs.append(QVariantMap{ { "name", name }, { "seconds", one.value(QLatin1String("seconds")).toDouble() },
                                  { "instanceId", instanceOf(one.value(QLatin1String("site")).toString(), one.value(QLatin1String("project")).toString(), name) } });
    }
    QVariantList people;
    for (const QJsonValue& value : body.value(QLatin1String("friends")).toArray()) {
        const QJsonObject one = value.toObject();
        const QString id = one.value(QLatin1String("account")).toString();
        const auto& known = Service::get()->people();
        if (std::any_of(known.blocked().cbegin(), known.blocked().cend(), [&id](const PortalAccount::Request& blocked) { return blocked.id == id; }))
            continue;
        // The hours in the answer are those of the whole session, however short they were there, so they are not said.
        people.append(QVariantMap{ { "id", id }, { "name", one.value(QLatin1String("name")).toString() }, { "plays", one.value(QLatin1String("plays")).toInt() }, { "evenings", 0 } });
    }
    QVariantList servers;
    for (const QJsonValue& value : body.value(QLatin1String("hosts")).toArray()) {
        const QJsonObject one = value.toObject();
        const QString host = one.value(QLatin1String("host")).toString();
        // Made private since.
        if (!host.isEmpty() && one.value(QLatin1String("seconds")).toDouble() >= 60 && !PrivateServers::Store::get().hidesHost(host))
            servers.append(QVariantMap{ { "name", host }, { "seconds", one.value(QLatin1String("seconds")).toDouble() } });
    }
    QVariantList mods;
    for (const QJsonValue& value : body.value(QLatin1String("mods")).toArray()) {
        const QJsonObject one = value.toObject();
        // Without a name there is only a number of the site's.
        if (one.value(QLatin1String("name")).toString() != one.value(QLatin1String("project")).toString())
            mods.append(one.toVariantMap());
    }
    QVariantList advancements;
    for (const QJsonValue& value : body.value(QLatin1String("advancements")).toArray()) {
        const QJsonObject one = value.toObject();
        const QString id = one.value(QLatin1String("id")).toString();
        advancements.append(QVariantMap{ { "id", id }, { "name", m_stats ? m_stats->nameOf(id) : id }, { "at", one.value(QLatin1String("at")).toDouble() } });
    }
    return { { "state", QStringLiteral("ready") }, { "source", QStringLiteral("account") }, { "at", 0.0 }, { "year", year },
             { "seconds", body.value(QLatin1String("seconds")).toDouble() }, { "plays", body.value(QLatin1String("plays")).toInt() },
             { "daysPlayed", body.value(QLatin1String("daysPlayed")).toInt() }, { "longest", body.value(QLatin1String("longest")).toDouble() },
             { "first", body.value(QLatin1String("first")).toObject().toVariantMap() }, { "firstEver", body.value(QLatin1String("firstEver")).toBool() },
             { "previous", body.value(QLatin1String("previous")).toObject().toVariantMap() }, { "months", months }, { "packs", packs }, { "people", people },
             { "servers", servers }, { "mods", mods }, { "advancements", advancements }, { "advancementCount", body.value(QLatin1String("advancementCount")).toInt() } };
}

QVariantMap YearBackend::fromHere(int year) const
{
    if (const auto memo = m_here.constFind(year); memo != m_here.constEnd())
        return memo.value();
    const QTimeZone zone = QTimeZone::systemTimeZone();
    const qint64 from = monthOf(year, 1).first;
    const qint64 to = monthOf(year, 12).second;
    const qint64 before = monthOf(year - 1, 1).first;

    qint64 seconds = 0;
    qint64 lastYear = 0;
    qint64 longest = 0;
    int plays = 0;
    int playsBefore = 0;
    QSet<QDate> days;
    QList<qint64> byMonth(12, 0);
    QHash<QString, qint64> packs;
    QHash<QString, qint64> servers;
    QList<Evenings::Evening> evenings;
    qint64 firstAt = 0;
    QString firstIn;
    bool earlier = false;
    // The mark of each month, to share out a session that goes over the end of one.
    QList<QPair<qint64, qint64>> marks;
    for (int month = 1; month <= 12; ++month)
        marks.append(monthOf(year, month));
    for (const Evenings::Played& one : EveningKeeper::get()->played()) {
        const qint64 end = one.start + one.seconds * 1000;
        earlier |= one.start < from;
        if (const qint64 share = std::min(end, from) - std::max(one.start, before); share > 0)
            lastYear += share / 1000;
        if (one.start >= before && one.start < from)
            playsBefore++;
        const qint64 lo = std::max(one.start, from);
        const qint64 hi = std::min(end, to);
        if (hi <= lo)
            continue;
        seconds += (hi - lo) / 1000;
        packs[one.instance] += (hi - lo) / 1000;
        for (int month = 0; month < 12; ++month) {
            if (const qint64 share = std::min(hi, marks.at(month).second) - std::max(lo, marks.at(month).first); share > 0)
                byMonth[month] += share / 1000;
        }
        for (QDate day = QDateTime::fromMSecsSinceEpoch(lo, zone).date(); day <= QDateTime::fromMSecsSinceEpoch(hi - 1, zone).date(); day = day.addDays(1))
            days.insert(day);
        if (one.start < from)
            continue;
        plays++;
        longest = std::max(longest, one.seconds);
        if (firstAt == 0 || one.start < firstAt) {
            firstAt = one.start;
            firstIn = one.instance;
        }
        if (one.record) {
            evenings.append(*one.record);
            for (const Evenings::Place& place : one.record->places) {
                if (place.kind == Evenings::Place::Kind::Server && !place.name.isEmpty())
                    servers[place.name] += place.seconds;
            }
        }
    }

    auto* names = EveningsBackend::of(m_window);
    QVariantList months;
    for (int month = 0; month < 12; ++month)
        months.append(QVariantMap{ { "from", num(marks.at(month).first) }, { "to", num(marks.at(month).second) }, { "seconds", num(byMonth.at(month)) } });
    const auto nameOf = [names](const QString& id) { return names ? names->instanceName(id) : id; };
    QVariantList played = bySeconds(packs, "instanceId");
    for (QVariant& value : played) {
        QVariantMap one = value.toMap();
        const QString id = one.value(QStringLiteral("instanceId")).toString();
        one.insert(QStringLiteral("name"), nameOf(id));
        if (!m_library || !m_library->itemFor(id))
            one.insert(QStringLiteral("instanceId"), QString());
        value = one;
    }

    QList<QPair<QString, int>> met;
    const auto with = Evenings::togetherWith(evenings, {}, zone);
    for (auto it = with.cbegin(); it != with.cend(); ++it)
        met.append({ it.key(), it->evenings });
    std::sort(met.begin(), met.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
    QVariantList people;
    for (const auto& [id, count] : std::as_const(met)) {
        if (people.size() >= kListed || !names)
            break;
        // Once in the same game is somebody passing by.
        QVariantMap one = names->person(id);
        if (one.isEmpty() || (count < 2 && !one.value(QStringLiteral("friend")).toBool()))
            continue;
        one.insert(QStringLiteral("evenings"), count);
        one.insert(QStringLiteral("plays"), 0);
        people.append(one);
    }

    QVariantList advancements;
    QSet<QString> seen;
    QVariantList earned;
    for (const InstanceItem* item : m_library ? m_library->instances() : QList<InstanceItem*>())
        earned += m_stats ? m_stats->earnedIn(item->instanceId(), from, to) : QVariantList();
    std::stable_sort(earned.begin(), earned.end(), [](const QVariant& a, const QVariant& b) { return a.toMap().value(QStringLiteral("at")).toDouble() < b.toMap().value(QStringLiteral("at")).toDouble(); });
    for (const QVariant& value : std::as_const(earned)) {
        const QString id = value.toMap().value(QStringLiteral("id")).toString();
        if (seen.contains(id))
            continue;
        seen.insert(id);
        if (advancements.size() < kAdvancements)
            advancements.append(value);
    }

    QVariantMap previous;
    if (lastYear >= 60)
        previous = { { "seconds", num(lastYear) }, { "plays", playsBefore } };
    QVariantMap first;
    if (firstAt > 0)
        first = { { "start", num(firstAt) }, { "pack", nameOf(firstIn) } };
    const QVariantMap out{ { "state", QStringLiteral("ready") }, { "source", QStringLiteral("here") }, { "at", 0.0 }, { "year", year }, { "seconds", num(seconds) }, { "plays", plays },
                           { "daysPlayed", static_cast<int>(days.size()) }, { "longest", num(longest) }, { "first", first }, { "firstEver", !earlier && seconds > 0 }, { "previous", previous },
                           { "months", months }, { "packs", played }, { "people", people }, { "servers", bySeconds(servers, "name") }, { "mods", QVariantList() },
                           { "advancements", advancements }, { "advancementCount", static_cast<int>(seen.size()) } };
    m_here.insert(year, out);
    return out;
}

}  // namespace Portal
