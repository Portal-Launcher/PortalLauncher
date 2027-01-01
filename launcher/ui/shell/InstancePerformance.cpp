// SPDX-License-Identifier: GPL-3.0-only
#include "InstancePerformance.h"

#include <QCoreApplication>
#include <QLocale>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>

#include "BaseInstance.h"
#include "CrashWatch.h"
#include "HardwareInfo.h"
#include "InstanceItem.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/runtime/LaunchStore.h"
#include "portalsocial/HelpReport.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

int seconds(qint64 millis)
{
    return millis > 0 ? std::max(1, static_cast<int>(std::lround(static_cast<double>(millis) / 1000.0))) : 0;
}

QString partOf(const QString& phase)
{
    if (phase == QLatin1String("jvm-boot"))
        return InstancePerformance::tr("Most of it while Java was starting");
    if (phase == QLatin1String("loading"))
        return InstancePerformance::tr("Most of it while the mods were loading");
    if (phase == QLatin1String("setup"))
        return InstancePerformance::tr("Most of it before the window opened");
    if (phase == QLatin1String("window") || phase == QLatin1String("title"))
        return InstancePerformance::tr("Most of it on the loading screen");
    return {};
}

// A key of RunWith in words.
QString called(const QString& key)
{
    if (key.startsWith(QLatin1String("mod:")))
        return key.mid(4);
    if (key == QLatin1String("memory"))
        return InstancePerformance::tr("memory");
    if (key == QLatin1String("java"))
        return InstancePerformance::tr("Java");
    if (key == QLatin1String("loader"))
        return InstancePerformance::tr("the mod loader");
    if (key == QLatin1String("minecraft"))
        return InstancePerformance::tr("Minecraft");
    if (key == QLatin1String("boost"))
        return InstancePerformance::tr("Portal's boost");
    if (key == QLatin1String("render"))
        return InstancePerformance::tr("render distance");
    if (key == QLatin1String("simulation"))
        return InstancePerformance::tr("simulation distance");
    if (key == QLatin1String("limit"))
        return InstancePerformance::tr("the frame limit");
    if (key == QLatin1String("shader"))
        return InstancePerformance::tr("shaders");
    return {};
}

QString listed(const QStringList& keys, int all)
{
    // Three say enough; the settings come first, as they decide the most.
    QStringList names;
    for (const bool mods : { false, true }) {
        for (const QString& key : keys) {
            if (key.startsWith(QLatin1String("mod:")) == mods && names.size() < 3 && !called(key).isEmpty())
                names.append(called(key));
        }
    }
    const int more = all - static_cast<int>(names.size());
    const QString said = names.join(QStringLiteral(", "));
    return more > 0 && !names.isEmpty() ? InstancePerformance::tr("%1 and %2 more").arg(said).arg(more) : said;
}

// "since today", "since Tuesday", "since 3 December".
QString sinceDay(qint64 when, const QDateTime& now)
{
    const QDate day = QDateTime::fromMSecsSinceEpoch(when).date();
    const qint64 days = day.daysTo(now.date());
    if (days <= 0)
        return InstancePerformance::tr("today");
    if (days == 1)
        return InstancePerformance::tr("yesterday");
    return days < 7 ? QLocale().dayName(day.dayOfWeek()) : QLocale().toString(day, QStringLiteral("d MMMM"));
}

}  // namespace

InstancePerformance::InstancePerformance(QObject* parent) : QObject(parent)
{
    // The figures of a game are ready a moment after it is over.
    connect(CrashWatch::get(), &CrashWatch::summedUp, this, [this](const QString& instanceId) {
        if (m_item && m_item->instanceId() == instanceId)
            refresh();
    });
}

QObject* InstancePerformance::instance() const
{
    return m_item;
}

InstancePerformance::Facts InstancePerformance::factsFrom(const QList<::Runtime::LaunchRecord>& records)
{
    Facts facts;
    QList<::Runtime::LaunchRecord> complete;
    for (const ::Runtime::LaunchRecord& record : records) {
        if (record.complete && record.totalMillis > 0)
            complete.append(record);
    }
    facts.launchCount = static_cast<int>(complete.size());
    if (complete.isEmpty())
        return facts;
    const ::Runtime::LaunchRecord latest = complete.takeLast();
    facts.measuredAt = static_cast<double>(latest.when.toMSecsSinceEpoch());
    facts.startupSeconds = seconds(latest.totalMillis);
    // The runtime's own comparison: a median, and nothing at all with too little to go by.
    const ::Runtime::LaunchSummary summary = ::Runtime::LaunchStore::summarize(latest, complete);
    facts.usualStartupSeconds = seconds(summary.usualMillis);
    if (summary.verdict == ::Runtime::LaunchSummary::Verdict::Slower)
        facts.startupPart = partOf(summary.biggestPhaseId);
    return facts;
}

void InstancePerformance::addRuns(Facts& facts, const QList<PortalSocial::Run>& runs, const PortalSocial::RunWith& with, int given, int system, const QDateTime& now)
{
    const PortalSocial::RunSum sum = PortalSocial::lastRuns(runs);
    if (sum.minutes <= 0 || sum.fps <= 0)
        return;
    facts.games = static_cast<int>(std::min<qsizetype>(runs.size(), PortalSocial::kTogether));
    facts.fps = sum.fps;
    facts.lowFps = sum.lowFps;
    facts.freezes = sum.pauses;
    if (const auto stood = PortalSocial::stoodIn(runs)) {
        //: Of the freezes of the last games: "7 of them were in the code of Create."
        facts.stoodIn = tr("%1 of them were in the code of %2.").arg(stood->times).arg(stood->mod);
    }
    if (const auto shift = PortalSocial::shiftIn(runs)) {
        // The one came with the other. That it came of it nobody knows.
        const QString text = shift->after < shift->before ? tr("Slower since %1, %2 before. Changed then: %3.") : tr("Faster since %1, %2 before. Changed then: %3.");
        facts.shift = text.arg(sinceDay(shift->since, now)).arg(shift->before).arg(listed(shift->changed, shift->changes));
    }
    // The same reasoning as for a friend who asks for help, with only what this PC measured. A game that already had
    // another amount of memory says nothing about the amount it has now.
    if (given > 0 && with.value(QStringLiteral("memory")).toInt() == given) {
        PortalSocial::HelpReport mine;
        mine.given = given;
        mine.memory = system;
        mine.played = sum.minutes;
        mine.fps = sum.fps;
        mine.low = sum.lowFps;
        mine.pauses = sum.pauses;
        mine.collecting = sum.memoryPauses;
        mine.longest = sum.longestMs;
        for (const PortalSocial::HelpCause& cause : PortalSocial::helpCauses(mine, {}, [](const QString&) { return QString(); })) {
            const auto fix = std::find_if(cause.fixes.cbegin(), cause.fixes.cend(), [](const PortalSocial::HelpFix& one) { return one.what == QLatin1String("memory"); });
            if (fix == cause.fixes.cend() || (cause.key != QLatin1String("tidying") && cause.key != QLatin1String("much")))
                continue;
            facts.advice = { { QStringLiteral("text"), cause.key == QLatin1String("tidying") ? tr("Java's memory cleanup caused most freezes.") : tr("The game may take almost all of this PC's memory, and other programs need some too.") },
                             { QStringLiteral("from"), given },
                             { QStringLiteral("to"), fix->to.toInt() } };
            break;
        }
    }
    for (const PortalSocial::Run& run : runs) {
        const QString changed = run.changes > 0 ? listed(run.changed, run.changes) : QString();
        facts.runs.append(QVariantMap{ { QStringLiteral("at"), static_cast<double>(run.at) }, { QStringLiteral("fps"), run.fps }, { QStringLiteral("lowFps"), run.lowFps }, { QStringLiteral("freezes"), run.pauses },
                                       { QStringLiteral("minutes"), std::max(1, run.measured / 60) }, { QStringLiteral("changed"), changed } });
    }
}

void InstancePerformance::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    m_item = item;
    emit instanceChanged();
    if (m_item) {
        // A game that just closed may have left a new launch behind.
        connect(m_item, &InstanceItem::activityChanged, this, [this] {
            if (m_item && !m_item->running() && !m_item->launching())
                refresh();
        });
    }
    if (m_facts != Facts()) {
        m_facts = Facts();
        emit changed();
    }
    refresh();
}

void InstancePerformance::refresh()
{
    const int generation = ++m_generation;
    if (!m_item)
        return;
    const QString id = m_item->instanceId();
    const QString dir = RuntimeLaunch::dataDir(QStringLiteral("launches"));
    QPointer<InstancePerformance> self(this);
    BaseInstance* base = m_item->instance();
    const QString root = base ? base->instanceRoot() : QString();
    const int given = base ? base->settings()->get(QStringLiteral("MaxMemAlloc")).toInt() : 0;
    (void)QtConcurrent::run([self, id, dir, root, given, generation] {
        Facts facts = factsFrom(::Runtime::LaunchStore(dir).recent(id));
        if (!root.isEmpty()) {
            const PortalSocial::RunNotes notes(root);
            addRuns(facts, notes.runs(), notes.with(), given, static_cast<int>(HardwareInfo::totalRamMiB()), QDateTime::currentDateTime());
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, facts, generation] {
                if (!self || generation != self->m_generation || facts == self->m_facts)
                    return;
                self->m_facts = facts;
                emit self->changed();
            },
            Qt::QueuedConnection);
    });
}

}  // namespace Portal
