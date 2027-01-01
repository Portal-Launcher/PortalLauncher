// SPDX-License-Identifier: GPL-3.0-only
#include "RunNotes.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include <algorithm>
#include <cmath>

#include "portalsocial/StallNotes.h"

namespace PortalSocial {

namespace {

// A picture that stands still this long is seen by everybody.
constexpr double PauseMs = 250;
// Longer than this the PC was asleep, not slow.
constexpr double AsleepMs = 30000;
// The world is loading for about this long after the title screen.
constexpr qint64 SettleMs = 60000;
// So does going into another world, and reading the resources anew. Much of it is there by then.
constexpr qint64 WorldMs = 30000;
// A line a second for longer than anybody plays in one go.
constexpr qint64 MostLines = 16 * 1024 * 1024;
// Fewer games than this on one side of a change, or shorter ones, say nothing about it.
constexpr int EnoughGames = 3;
constexpr int EnoughSeconds = 180;
// Names of what changed that are kept with a game.
constexpr int MostNamed = 6;
// Mods a game froze in that are kept with it.
constexpr int MostStood = 40;
// A mod is named for freezes it was in this often at least, and for this share of them: one in so many.
constexpr int StoodTimes = 3;
constexpr int StoodShare = 3;

int held(const QJsonValue& value, int most)
{
    const double n = value.toDouble();
    return std::isfinite(n) ? static_cast<int>(std::clamp(n, 0.0, static_cast<double>(most))) : 0;
}

QString notesPath(const QString& instanceRoot)
{
    return QDir(instanceRoot).filePath(QStringLiteral("portal-runs.json"));
}

}  // namespace

QJsonObject Run::toJson() const
{
    QJsonObject stood;
    for (auto it = stoodIn.cbegin(); it != stoodIn.cend(); ++it)
        stood.insert(it.key(), it.value());
    return { { QStringLiteral("stoodIn"), stood }, { QStringLiteral("at"), static_cast<double>(at) }, { QStringLiteral("measured"), measured }, { QStringLiteral("fps"), fps }, { QStringLiteral("lowFps"), lowFps },
             { QStringLiteral("pauses"), pauses }, { QStringLiteral("memoryPauses"), memoryPauses }, { QStringLiteral("longestMs"), longestMs },
             { QStringLiteral("changed"), QJsonArray::fromStringList(changed) }, { QStringLiteral("changes"), changes } };
}

bool Run::fromJson(const QJsonObject& json, Run& run)
{
    const double at = json.value(QStringLiteral("at")).toDouble();
    // 2020 to 2100: anything else is no time a game was played at.
    if (!(at > 1577836800000.0 && at < 4102444800000.0))
        return false;
    run = Run();
    run.at = static_cast<qint64>(at);
    for (const QJsonValue& one : json.value(QStringLiteral("changed")).toArray()) {
        if (run.changed.size() < MostNamed && !one.toString().isEmpty())
            run.changed.append(one.toString().left(120));
    }
    run.changes = std::max(static_cast<int>(run.changed.size()), held(json.value(QStringLiteral("changes")), 100000));
    run.measured = held(json.value(QStringLiteral("measured")), 7 * 24 * 3600);
    if (run.measured == 0)
        return true;
    run.fps = held(json.value(QStringLiteral("fps")), 10000);
    run.lowFps = held(json.value(QStringLiteral("lowFps")), 10000);
    run.pauses = held(json.value(QStringLiteral("pauses")), 1000000);
    run.memoryPauses = std::min(run.pauses, held(json.value(QStringLiteral("memoryPauses")), 1000000));
    run.longestMs = held(json.value(QStringLiteral("longestMs")), static_cast<int>(AsleepMs));
    const QJsonObject stood = json.value(QStringLiteral("stoodIn")).toObject();
    for (auto it = stood.constBegin(); it != stood.constEnd() && run.stoodIn.size() < MostStood; ++it) {
        if (const int times = std::min(run.pauses, held(it.value(), 1000000)); times > 0 && !it.key().isEmpty())
            run.stoodIn.insert(it.key().left(120), times);
    }
    return true;
}

Run runOf(const QByteArray& frames)
{
    Run run;
    struct Second {
        qint64 at;
        qint64 frames;
        double p99, longest;
        double tidying;  // ms Java stood still for memory in it
        qint64 world;    // when a world was last joined, left or changed; -1 before that
    };
    QList<Second> seconds;
    qint64 title = -1;
    double tidying = 0;
    qint64 world = -1;
    for (const QByteArray& raw : frames.split('\n')) {
        const QList<QByteArray> words = raw.simplified().split(' ');
        static const QByteArray began = "jvm-start-epoch-ms=";
        if (words.size() == 4 && words[0] == "#" && words[1] == "portal-frames" && words[3].startsWith(began)) {
            run.at = words[3].mid(began.size()).toLongLong();
        } else if (words.size() == 4 && words[0] == "#" && words[1] == "marker" && words[2] == "title-screen") {
            title = words[3].toLongLong();
        } else if (words.size() == 3 && words[0] == "#" && words[1] == "world") {
            world = words[2].toLongLong();
        } else if (words.size() == 6 && words[0] == "#" && words[1] == "gc") {
            tidying += std::max(0.0, words[3].toDouble());
        } else if (words.size() == 5 && !words[0].startsWith('#')) {
            bool ok = false;
            const qint64 at = words[0].toLongLong(&ok);
            if (!ok || at < 0)
                continue;
            seconds.append({ at, words[1].toLongLong(), words[3].toDouble(), words[4].toDouble(), tidying, world });
            tidying = 0;
        }
    }
    if (seconds.isEmpty())
        return run;
    const qint64 from = (title >= 0 ? title : seconds.first().at) + SettleMs;

    qint64 all = 0;
    double ms = 0;
    QList<double> slow;
    // A picture that stands still for longer than a second gives lines with no frame in them. The whole gap
    // is in the line of the frame that ends it, so what Java did meanwhile is carried there.
    double carried = 0;
    qint64 previous = -1;
    for (const Second& one : seconds) {
        const double span = previous >= 0 ? std::clamp(static_cast<double>(one.at - previous), 0.0, 2000.0) : 1000.0;
        previous = one.at;
        if (one.at < from || (one.world >= 0 && one.at < one.world + WorldMs)) {
            carried = 0;
            continue;
        }
        ms += span;
        run.measured++;
        all += std::max<qint64>(0, one.frames);
        carried += one.tidying;
        if (one.frames <= 0)
            continue;
        if (one.p99 > 0)
            slow.append(one.p99);
        if (one.longest >= PauseMs && one.longest < AsleepMs) {
            run.pauses++;
            if (carried >= one.longest / 2)
                run.memoryPauses++;
            run.longestMs = std::max(run.longestMs, static_cast<int>(one.longest));
        }
        carried = 0;
    }
    if (run.measured > 0 && ms > 0)
        run.fps = static_cast<int>(std::lround(static_cast<double>(all) * 1000 / ms));
    if (!slow.isEmpty()) {
        std::nth_element(slow.begin(), slow.begin() + slow.size() / 2, slow.end());
        run.lowFps = std::min(run.fps, static_cast<int>(std::lround(1000 / slow[slow.size() / 2])));
    }
    return run;
}

RunNotes::RunNotes(const QString& instanceRoot) : m_root(instanceRoot)
{
    QFile file(notesPath(m_root));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 256 * 1024)
        return;
    const QJsonObject all = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonObject with = all.value(QStringLiteral("with")).toObject();
    for (auto it = with.constBegin(); it != with.constEnd(); ++it)
        m_with.insert(it.key(), it.value().toString());
    for (const QJsonValue& one : all.value(QStringLiteral("runs")).toArray()) {
        Run run;
        if (Run::fromJson(one.toObject(), run))
            m_runs.append(run);
    }
}

QString RunNotes::framesPath(const QString& instanceRoot)
{
    return QDir(instanceRoot).filePath(QStringLiteral("portal-frames.txt"));
}

void RunNotes::forget(const QString& instanceRoot)
{
    (void)QFile::remove(notesPath(instanceRoot));
    (void)QFile::remove(framesPath(instanceRoot));
}

void RunNotes::gather(bool running, const RunWith& with, const QString& mods)
{
    const QString path = framesPath(m_root);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QByteArray lines = file.size() <= MostLines ? file.readAll() : QByteArray();
    file.close();
    Run run = runOf(lines);
    if (run.pauses > 0 && !mods.isEmpty()) {
        if (const QList<Stall> stalls = stallsOf(lines); !stalls.isEmpty())
            run.stoodIn = blame(stalls, CrashTrace::Owners(::Runtime::readModFolder(mods)));
    }
    Run checked;
    const bool counts = run.measured > 0 && Run::fromJson(run.toJson(), checked);
    if (counts && std::none_of(m_runs.cbegin(), m_runs.cend(), [&](const Run& one) { return one.at == checked.at; })) {
        if (!running) {
            if (!with.isEmpty() && !m_with.isEmpty()) {
                QStringList keys = with.keys() + m_with.keys();
                keys.removeDuplicates();
                for (const QString& key : std::as_const(keys)) {
                    if (with.value(key) == m_with.value(key))
                        continue;
                    checked.changes++;
                    if (checked.changed.size() < MostNamed)
                        checked.changed.append(key);
                }
            }
            if (!m_runs.isEmpty() && (with.isEmpty() || m_with.isEmpty()))
                checked.changes = 1;
            m_with = with;
        }
        m_runs.append(checked);
    }
    if (m_runs.size() > Kept)
        m_runs = m_runs.last(Kept);
    if (running)
        return;
    if (counts) {
        QJsonArray list;
        for (const Run& one : std::as_const(m_runs))
            list.append(one.toJson());
        QJsonObject kept;
        for (auto it = m_with.cbegin(); it != m_with.cend(); ++it)
            kept.insert(it.key(), it.value());
        QSaveFile notes(notesPath(m_root));
        const QByteArray bytes = QJsonDocument(QJsonObject{ { QStringLiteral("runs"), list }, { QStringLiteral("with"), kept } }).toJson(QJsonDocument::Compact);
        // Not written down: the lines stay for the next time.
        if (!notes.open(QIODevice::WriteOnly) || notes.write(bytes) != bytes.size() || !notes.commit())
            return;
    }
    (void)QFile::remove(path);
}

RunSum lastRuns(const QList<Run>& runs)
{
    RunSum sum;
    double seconds = 0, fps = 0, low = 0;
    for (const Run& run : runs.mid(std::max<qsizetype>(0, runs.size() - kTogether))) {
        seconds += run.measured;
        fps += static_cast<double>(run.fps) * run.measured;
        low += static_cast<double>(run.lowFps) * run.measured;
        sum.pauses += run.pauses;
        sum.memoryPauses += run.memoryPauses;
        sum.longestMs = std::max(sum.longestMs, run.longestMs);
    }
    if (seconds <= 0)
        return {};
    sum.minutes = std::max(1, static_cast<int>(std::lround(seconds / 60)));
    sum.fps = static_cast<int>(std::lround(fps / seconds));
    sum.lowFps = static_cast<int>(std::lround(low / seconds));
    return sum;
}

std::optional<RunStood> stoodIn(const QList<Run>& runs)
{
    RunStood most;
    QMap<QString, int> times;
    for (const Run& run : runs.mid(std::max<qsizetype>(0, runs.size() - kTogether))) {
        most.pauses += run.pauses;
        for (auto it = run.stoodIn.cbegin(); it != run.stoodIn.cend(); ++it)
            times[it.key()] += it.value();
    }
    for (auto it = times.cbegin(); it != times.cend(); ++it) {
        if (it.value() > most.times) {
            most.mod = it.key();
            most.times = it.value();
        }
    }
    if (most.times < StoodTimes || most.times * StoodShare < most.pauses)
        return std::nullopt;
    return most;
}

std::optional<RunShift> shiftIn(const QList<Run>& runs)
{
    QList<Run> games;
    // A change of a game too short to count still happened: it goes to the next one that does.
    QStringList names;
    int changes = 0;
    for (const Run& run : runs) {
        for (const QString& name : run.changed) {
            if (!names.contains(name) && names.size() < MostNamed)
                names.append(name);
        }
        changes += run.changes;
        if (run.measured < EnoughSeconds)
            continue;
        Run one = run;
        one.changed = names;
        one.changes = changes;
        names.clear();
        changes = 0;
        games.append(one);
    }
    // Something was changed in a short game after all of them: nothing is known about how it runs since.
    if (changes > 0)
        return std::nullopt;
    qsizetype at = games.size() - 1;
    while (at > 0 && games.at(at).changes == 0)
        at--;
    qsizetype from = at - 1;
    while (from > 0 && games.at(from).changes == 0)
        from--;
    if (at <= 0 || games.at(at).changed.isEmpty() || games.size() - at < EnoughGames || at - from < EnoughGames)
        return std::nullopt;
    const int before = lastRuns(games.mid(from, at - from)).fps;
    const int after = lastRuns(games.mid(at)).fps;
    // A fifth, and enough of them to be seen.
    if (before <= 0 || after <= 0 || std::abs(after - before) * 5 < std::max(before, after) || std::abs(after - before) < 10)
        return std::nullopt;
    return RunShift{ games.at(at).at, before, after, games.at(at).changed, games.at(at).changes };
}

}  // namespace PortalSocial
