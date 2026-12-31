// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceLog.h"

#include <algorithm>

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QSet>
#include <QTime>
#include <QtConcurrentRun>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "CrashWatch.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "FreezeWatch.h"
#include "GZip.h"
#include "InstanceItem.h"
#include "InstanceLogText.h"
#include "InstanceLogUpload.h"
#include "ShellLibrary.h"
#include "ShellStore.h"
#include "ShellNotice.h"
#include "launch/LaunchTask.h"
#include "java/ThreadDump.h"
#include "launch/LogModel.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/runtime/ModCheck.h"

namespace Portal {

namespace {

LogUpload::Link linkFor(InstanceItem* item, const QString& log)
{
    if (!item || !item->instance())
        return {};
    return LogUpload::linkOf(item->instanceId(), log, item->instance()->getLaunchTask());
}

}  // namespace

QVariant LogLines::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_text.size())
        return {};
    if (role == TextRole)
        return m_text.at(index.row());
    if (role == LevelRole)
        return m_level.at(index.row());
    return {};
}

QHash<int, QByteArray> LogLines::roleNames() const
{
    return { { TextRole, "text" }, { LevelRole, "level" } };
}

void LogLines::counted(int i, int delta)
{
    const int level = m_level.at(i);
    if (m_head.at(i) && (level == 1 || level == 2))
        m_heads[static_cast<size_t>(level)] += delta;
}

void LogLines::append(const QStringList& lines, const QList<int>& levels, const QList<bool>& heads)
{
    if (lines.isEmpty())
        return;
    const int first = static_cast<int>(m_text.size());
    beginInsertRows({}, first, first + static_cast<int>(lines.size()) - 1);
    m_text.append(lines);
    m_level.append(levels);
    m_head.append(heads);
    // Every line has a level and a head, also if a caller gave fewer.
    m_level.resize(m_text.size());
    m_head.resize(m_text.size());
    for (const QString& line : lines)
        m_chars += line.size();
    for (int i = first; i < m_text.size(); i++)
        counted(i, 1);
    endInsertRows();
    emit countChanged();
}

void LogLines::clear()
{
    beginResetModel();
    m_text.clear();
    m_level.clear();
    m_head.clear();
    m_heads = {};
    m_chars = 0;
    endResetModel();
    emit countChanged();
}

void LogLines::trimFront(int n)
{
    n = std::min(n, static_cast<int>(m_text.size()));
    if (n <= 0)
        return;
    beginRemoveRows({}, 0, n - 1);
    for (int i = 0; i < n; i++) {
        m_chars -= m_text.at(i).size();
        counted(i, -1);
    }
    m_text.remove(0, n);
    m_level.remove(0, n);
    m_head.remove(0, n);
    if (!m_head.isEmpty() && !m_head.first() && m_level.first() > 0) {
        m_head.first() = true;
        counted(0, 1);
    }
    endRemoveRows();
    emit countChanged();
}

InstanceLog::InstanceLog(QObject* parent) : QObject(parent), m_lines(new LogLines(this))
{
    // The game can say a lot in a moment; the list is told once every few frames.
    m_flush.setSingleShot(true);
    m_flush.setInterval(50);
    connect(&m_flush, &QTimer::timeout, this, &InstanceLog::flushPending);
    m_causesSoon.setSingleShot(true);
    m_causesSoon.setInterval(300);
    connect(&m_causesSoon, &QTimer::timeout, this, &InstanceLog::findCauses);
    // The game writes its last lines and its crash report after it is gone.
    m_logsSoon.setSingleShot(true);
    m_logsSoon.setInterval(1500);
    connect(&m_logsSoon, &QTimer::timeout, this, &InstanceLog::refreshLogs);
}

QObject* InstanceLog::instance() const
{
    return m_item;
}

bool InstanceLog::live() const
{
    return m_selectedLog.isEmpty() && m_item && (m_item->running() || m_item->launching());
}

int InstanceLog::levelOf(const QString& line, int previous)
{
    static const QRegularExpression warn(QStringLiteral("/WARN(?:ING)?\\]|\\[WARN(?:ING)?\\]|\\bWARN\\b"));
    static const QRegularExpression error(QStringLiteral("/(?:ERROR|FATAL)\\]|\\[(?:ERROR|FATAL)\\]|\\bFATAL\\b|\\bERROR\\b"));
    static const QRegularExpression trace(QStringLiteral("^\\s+at |^\\s*\\.\\.\\. \\d+ more|^Caused by: |^\\s*Suppressed: |^[\\w$.]+(?:Exception|Error)\\b"));
    if (error.match(line).hasMatch())
        return 2;
    if (warn.match(line).hasMatch())
        return 1;
    if (previous >= 1 && trace.match(line).hasMatch())
        return previous;
    return 0;
}

int InstanceLog::crashStart(const QList<int>& levels, const QStringList& lines)
{
    // The process exit line and a few launcher notes come after the errors.
    int end = static_cast<int>(levels.size()) - 1;
    int skipped = 0;
    while (end >= 0 && levels.at(end) != 2 && skipped < 6) {
        end--;
        skipped++;
    }
    if (end < 0 || levels.at(end) != 2) {
        for (int i = static_cast<int>(lines.size()) - 1; i >= 0; i--) {
            if (lines.at(i).contains(QLatin1String("---- Minecraft Crash Report ----")))
                return i;
        }
        return -1;
    }
    int start = end;
    while (start > 0 && levels.at(start - 1) == 2)
        start--;
    return start;
}

void InstanceLog::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    for (const auto& link : std::as_const(m_links))
        disconnect(link);
    m_links.clear();
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    m_source = nullptr;
    m_item = item;
    m_selectedLog.clear();
    resetUpload();
    // The files are read once somebody looks at them.
    m_logsSoon.stop();
    m_runs.clear();
    ++m_runsRound;
    nameLogs();
    emit selectedLogChanged();
    ++m_generation;
    emit instanceChanged();
    emit liveChanged();
    clear();
    if (!m_item || !m_item->instance())
        return;

    BaseInstance* base = m_item->instance();
    connect(base, &BaseInstance::launchTaskChanged, this, [this](LaunchTask* task) {
        resetUpload();
        // What was read from disk is of the run before.
        m_readAfter = false;
        if (m_active && m_selectedLog.isEmpty())
            follow(task);
    });
    connect(m_item, &InstanceItem::activityChanged, this, [this] {
        emit liveChanged();
        if (m_active && !live())
            m_causesSoon.start();
        if (m_active)
            m_logsSoon.start();
        // The first moment of a launch starts a fresh console.
        if (m_active && m_selectedLog.isEmpty() && m_item && m_item->launching() && !m_source)
            clear();
        findCrash();
    });
    if (m_active)
        start();
}

namespace {

// Games older than these go by the name of their file until somebody opens one. Reading a log takes a moment.
constexpr int kNamedRuns = 20;

double changedAt(const QFileInfo& file)
{
    return static_cast<double>(file.lastModified().toMSecsSinceEpoch());
}

LogRuns::Run readRun(const QString& path, double changed)
{
    LogRuns::Reader reader;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    if (path.endsWith(QLatin1String(".gz"))) {
        const QString error = GZip::readGzFileByBlocks(&file, [&reader](const QByteArray& block) {
            reader.feed(block);
            return true;
        });
        if (!error.isEmpty())
            return {};
    } else {
        while (!file.atEnd()) {
            const QByteArray block = file.read(1024 * 1024);
            if (block.isEmpty())
                break;
            reader.feed(block);
        }
    }
    return reader.finish(QFileInfo(path).fileName(), changed);
}

}  // namespace

void InstanceLog::refreshLogs()
{
    nameLogs();
    if (!m_item || !m_item->instance())
        return;
    // Then the ones nobody has read yet, off this thread.
    const QString root = m_item->instance()->gameRoot();
    const bool playing = m_item->running() || m_item->launching();
    const int round = ++m_runsRound;
    QPointer<InstanceLog> self(this);
    (void)QtConcurrent::run([self, root, round, playing, known = m_runs] {
        const QDir dir(FS::PathCombine(root, QStringLiteral("logs")));
        QHash<QString, QPair<double, LogRuns::Run>> runs;
        for (const QFileInfo& file : dir.entryInfoList({ QStringLiteral("*.log"), QStringLiteral("*.log.gz") }, QDir::Files, QDir::Time)) {
            if (file.isSymLink() || !LogRuns::isGameLog(file.fileName()) || (playing && file.fileName() == QLatin1String("latest.log")))
                continue;
            if (runs.size() >= kNamedRuns)
                break;
            const QString id = QStringLiteral("logs/") + file.fileName();
            const double changed = changedAt(file);
            const auto was = known.constFind(id);
            runs.insert(id, was != known.constEnd() && was->first == changed ? *was : qMakePair(changed, readRun(file.absoluteFilePath(), changed)));
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, runs, round] {
                if (!self || round != self->m_runsRound || runs == self->m_runs)
                    return;
                self->m_runs = runs;
                self->nameLogs();
            },
            Qt::QueuedConnection);
    });
}

void InstanceLog::nameLogs()
{
    const bool playing = m_item && (m_item->running() || m_item->launching());
    QVariantList logs{ QVariantMap{ { "id", QString() }, { "name", tr("Current console / latest.log") }, { "end", QString() } } };
    if (m_item && m_item->instance()) {
        const QString root = m_item->instance()->gameRoot();
        const QDateTime now = QDateTime::currentDateTime();
        const auto filesIn = [&root](const QString& folder) {
            const QDir dir(FS::PathCombine(root, folder));
            QFileInfoList files = dir.entryInfoList({ QStringLiteral("*.log"), QStringLiteral("*.log.gz"), QStringLiteral("*.txt") }, QDir::Files, QDir::Time);
            files.removeIf([](const QFileInfo& file) { return file.isSymLink(); });
            return files;
        };
        QFileInfoList reports = filesIn(QStringLiteral("crash-reports"));
        struct Named {
            QString id;
            LogRuns::Run run;
            QStringList reports;
        };
        QList<Named> games;
        QVariantList rest;
        for (const QFileInfo& file : filesIn(QStringLiteral("logs"))) {
            const QString id = QStringLiteral("logs/") + file.fileName();
            const auto known = m_runs.constFind(id);
            if (known == m_runs.constEnd() || known->first != changedAt(file) || known->second.start <= 0) {
                rest.append(QVariantMap{ { "id", id }, { "name", id }, { "end", QString() } });
                continue;
            }
            Named game{ id, known->second, {} };
            for (const QFileInfo& report : std::as_const(reports)) {
                if (LogRuns::within(game.run, LogRuns::timeOfReport(report.fileName(), changedAt(report))))
                    game.reports.append(report.fileName());
            }
            if (!game.reports.isEmpty())
                game.run.end = LogRuns::End::Crashed;
            reports.removeIf([&game](const QFileInfo& report) { return game.reports.contains(report.fileName()); });
            games.append(game);
        }
        std::stable_sort(games.begin(), games.end(), [](const Named& a, const Named& b) { return a.run.start > b.run.start; });
        for (const Named& game : std::as_const(games)) {
            const QString end = game.run.end == LogRuns::End::Crashed ? QStringLiteral("crashed") : game.run.end == LogRuns::End::Fine ? QStringLiteral("fine") : QString();
            // The first row reads this very file.
            if (game.id == QLatin1String("logs/latest.log") && !playing) {
                QVariantMap first = logs.first().toMap();
                first.insert(QStringLiteral("name"), LogRuns::nameOf(game.run, now));
                first.insert(QStringLiteral("end"), end);
                first.insert(QStringLiteral("start"), game.run.start);
                logs.first() = first;
            } else {
                logs.append(QVariantMap{ { "id", game.id }, { "name", LogRuns::nameOf(game.run, now) }, { "end", end }, { "start", game.run.start } });
            }
            for (const QString& report : game.reports) {
                const double when = LogRuns::timeOfReport(report, game.run.start);
                logs.append(QVariantMap{ { "id", QStringLiteral("crash-reports/") + report }, { "name", tr("Crash report from %1").arg(LogRuns::whenOf(when, now, false)) }, { "end", QString() } });
            }
        }
        logs += rest;
        for (const QFileInfo& report : std::as_const(reports))
            logs.append(QVariantMap{ { "id", QStringLiteral("crash-reports/") + report.fileName() }, { "name", QStringLiteral("crash-reports/") + report.fileName() }, { "end", QString() } });
    }
    if (logs == m_logs)
        return;
    m_logs = logs;
    emit logsChanged();
}

QString InstanceLog::goodBefore() const
{
    if (live())
        return {};
    double before = 0;
    for (const QVariant& one : m_logs) {
        const QVariantMap log = one.toMap();
        if (log.value(QStringLiteral("id")).toString() != m_selectedLog)
            continue;
        // A game that went well has nothing to explain, and one without a time has no before.
        if (log.value(QStringLiteral("end")).toString() == QLatin1String("fine"))
            return {};
        before = log.value(QStringLiteral("start")).toDouble();
    }
    // The newest comes first.
    for (const QVariant& one : m_logs) {
        const QVariantMap log = one.toMap();
        if (log.value(QStringLiteral("end")).toString() == QLatin1String("fine") && log.value(QStringLiteral("start")).toDouble() < before)
            return log.value(QStringLiteral("id")).toString();
    }
    return {};
}

void InstanceLog::compare()
{
    const QString good = goodBefore();
    if (m_comparing || good.isEmpty() || !m_item || !m_item->instance())
        return;
    m_comparing = true;
    emit newsChanged();
    double when = 0;
    for (const QVariant& one : std::as_const(m_logs)) {
        if (one.toMap().value(QStringLiteral("id")).toString() == good)
            when = one.toMap().value(QStringLiteral("start")).toDouble();
    }
    QList<int> marked;
    for (int i = 0; i < m_lines->count(); i++) {
        if (m_lines->headAt(i) && m_lines->levelAt(i) > 0)
            marked.append(i);
    }
    const QString path = FS::PathCombine(m_item->instance()->gameRoot(), good);
    QPointer<InstanceLog> self(this);
    (void)QtConcurrent::run([self, path, marked, when, lines = m_lines->all(), generation = m_generation, trims = m_trimRound, asked = ++m_newsRound, known = LogUpload::known()] {
        const LogText::Chunk before = LogText::readTail(path, known);
        QSet<QString> kinds;
        for (qsizetype i = 0; i < before.text.size(); i++) {
            if (before.heads.at(i) && before.levels.at(i) > 0)
                kinds.insert(LogRuns::kindOf(before.text.at(i)));
        }
        QVariantList found;
        for (const int line : LogRuns::newKinds(lines, marked, kinds))
            found.append(line);
        QMetaObject::invokeMethod(
            qApp,
            [self, found, when, generation, trims, asked, readable = !before.text.isEmpty()] {
                if (!self || asked != self->m_newsRound)
                    return;
                self->m_comparing = false;
                if (readable && generation == self->m_generation && trims == self->m_trimRound)
                    self->m_news = QVariantMap{ { "lines", found }, { "than", LogRuns::whenOf(when, QDateTime::currentDateTime(), false) } };
                emit self->newsChanged();
            },
            Qt::QueuedConnection);
    });
}

void InstanceLog::dropNews()
{
    if (m_news.isNull() && !m_comparing)
        return;
    m_news = {};
    m_comparing = false;
    ++m_newsRound;
    emit newsChanged();
}

void InstanceLog::setSelectedLog(const QString& id)
{
    if (id == m_selectedLog)
        return;
    bool known = false;
    for (const auto& entry : std::as_const(m_logs))
        known |= entry.toMap().value("id").toString() == id;
    if (!known)
        return;
    for (const auto& link : std::as_const(m_links))
        disconnect(link);
    m_links.clear();
    m_source = nullptr;
    m_flush.stop();
    ++m_generation;
    clear();
    m_selectedLog = id;
    resetUpload();
    emit selectedLogChanged();
    emit liveChanged();
    if (m_active)
        start();
}

void InstanceLog::start()
{
    if (!m_item || !m_item->instance())
        return;
    refreshLogs();
    clear();
    m_cleared = 0;
    if (LaunchTask* task = m_item->instance()->getLaunchTask(); task && m_selectedLog.isEmpty())
        follow(task);
    else
        loadFromDisk();
}

void InstanceLog::setActive(bool on)
{
    if (on == m_active)
        return;
    m_active = on;
    emit activeChanged();
    if (on) {
        refreshLogs();
        start();
    } else {
        // A long log is a lot of strings; nobody is looking at it.
        for (const auto& link : std::as_const(m_links))
            disconnect(link);
        m_links.clear();
        m_source = nullptr;
        ++m_generation;
        clear();
    }
}

void InstanceLog::follow(LaunchTask* task)
{
    for (const auto& link : std::as_const(m_links))
        disconnect(link);
    m_links.clear();
    m_source = nullptr;
    if (!task)
        return;
    clear();
    m_cleared = 0;
    ++m_generation;
    auto model = task->getLogModel();
    if (!model)
        return;
    m_source = model.get();
    const auto read = [this](int first, int last) {
        QStringList lines;
        QList<int> floors;
        lines.reserve(last - first + 1);
        floors.reserve(last - first + 1);
        for (int i = first; i <= last; i++) {
            const QModelIndex index = m_source->index(i);
            const int level = m_source->data(index, LogModel::LevelRole).toInt();
            lines.append(m_source->data(index, Qt::DisplayRole).toString());
            floors.append(level >= 9 ? 2 : level == 8 ? 1 : 0);
        }
        take(lines, floors);
    };
    // Lines the task already wrote, as far back as the console goes.
    const int rows = m_source->rowCount();
    const int from = std::max(0, rows - LogText::kMaxLines);
    setDropped(m_source->droppedLines() + from);
    if (rows > 0) {
        read(from, rows - 1);
        flushPending();
    }
    m_links << connect(m_source, &QAbstractItemModel::rowsInserted, this,
                       [read](const QModelIndex&, int first, int last) { read(first, last); });
    m_links << connect(m_source, &QAbstractItemModel::modelReset, this, [this] { clear(); });
}

void InstanceLog::take(const QStringList& lines, const QList<int>& floors)
{
    m_pendingText.append(lines);
    m_pendingLevel.append(floors);
    for (const QString& line : lines)
        m_pendingChars += line.size();
    // What piles up while a batch is prepared would be trimmed again as soon as it is shown.
    if (const int drop = LogText::toDrop(m_pendingText, m_pendingChars); drop > 0) {
        for (int i = 0; i < drop; i++)
            m_pendingChars -= m_pendingText.at(i).size();
        m_pendingText.remove(0, drop);
        m_pendingLevel.remove(0, drop);
        setDropped(m_dropped < 0 ? -1 : m_dropped + drop);
    }
    if (!m_flush.isActive())
        m_flush.start();
}

void InstanceLog::flushPending()
{
    if (m_pendingText.isEmpty() || m_preparing)
        return;
    const QStringList text = std::exchange(m_pendingText, {});
    const QList<int> floors = std::exchange(m_pendingLevel, {});
    m_pendingChars = 0;
    m_preparing = true;
    m_inWork = text.size();
    const int generation = m_generation;
    QPointer<InstanceLog> self(this);
    (void)QtConcurrent::run([self, text, floors, generation, previous = m_previous, afterFrame = m_previousFrame, known = LogUpload::known()] {
        const LogText::Chunk chunk = LogText::prepare(text, floors, previous, known, afterFrame);
        QMetaObject::invokeMethod(
            qApp,
            [self, chunk, generation] {
                if (!self)
                    return;
                self->m_preparing = false;
                self->m_inWork = 0;
                if (generation == self->m_generation) {
                    self->m_previous = chunk.last;
                    self->m_previousFrame = chunk.lastFrame;
                    self->push(chunk.text, chunk.levels, chunk.heads);
                }
                if (!self->m_pendingText.isEmpty() && !self->m_flush.isActive())
                    self->m_flush.start();
            },
            Qt::QueuedConnection);
    });
}

void InstanceLog::push(const QStringList& lines, const QList<int>& levels, const QList<bool>& heads)
{
    const int before = m_lines->count();
    m_lines->append(lines, levels, heads);
    if (!m_query.isEmpty() && !m_searching)
        lookFrom(before);
    recompute();
    if (const int cut = LogText::toDrop(m_lines->all(), m_lines->chars()); cut > 0) {
        // The numbers of the lines that stay must be right by the time the list draws them.
        setDropped(m_dropped < 0 ? -1 : m_dropped + cut);
        m_lines->trimFront(cut);
        m_trimRound++;
        if (!m_hits.isEmpty()) {
            const auto kept = std::lower_bound(m_hits.begin(), m_hits.end(), cut);
            const int gone = static_cast<int>(kept - m_hits.begin());
            m_hits.erase(m_hits.begin(), kept);
            for (int& hit : m_hits)
                hit -= cut;
            emit hitsShifted(gone);
            emit hitsChanged();
        }
        if (m_crashLine >= 0) {
            m_crashLine = m_crashLine >= cut ? m_crashLine - cut : -1;
            emit crashLineChanged();
        }
        emit trimmed(cut);
        recompute();
        setCauses({});
        dropNews();
    }
    // While it runs there is nothing to explain yet; what comes after the end is waited for.
    if (!live())
        m_causesSoon.start();
    if (!m_dumpMark.isEmpty()) {
        const int at = static_cast<int>(m_lines->all().lastIndexOf(m_dumpMark));
        if (at >= 0) {
            const int last = std::min(at + m_dumpLines, m_lines->count()) - 1;
            m_dumpMark.clear();
            emit dumped(at, last);
        }
    }
    findCrash();
    checkUpload();
}

// A log from disk comes with this. The lines of a run come one batch after the other, the last of them after the game
// has ended, so it is looked for when the run ends and again with every batch from then on.
void InstanceLog::findCrash()
{
    if (!m_source || live() || m_preparing || !m_pendingText.isEmpty())
        return;
    const int at = crashStart(m_lines->allLevels(), m_lines->all());
    if (at == m_crashLine)
        return;
    m_crashLine = at;
    emit crashLineChanged();
}

bool InstanceLog::hasEnd() const
{
    if (!m_source)
        return m_readAfter;
    return !live() && !m_preparing && m_pendingText.isEmpty();
}

qint64 InstanceLog::seenLines() const
{
    return m_cleared + std::max<qint64>(m_dropped, 0) + m_lines->count();
}

void InstanceLog::checkUpload()
{
    const LogUpload::Link link = linkFor(m_item, m_selectedLog);
    const bool behind = !link.address.isEmpty() && seenLines() > link.lines;
    if (behind == m_uploadBehind)
        return;
    m_uploadBehind = behind;
    emit uploadChanged();
}

void InstanceLog::resetUpload()
{
    m_uploadError.clear();
    m_uploadBehind = false;
    emit uploadChanged();
}

void InstanceLog::setDropped(qint64 lines)
{
    if (lines == m_dropped)
        return;
    m_dropped = lines;
    emit droppedLinesChanged();
}

int InstanceLog::maxLines() const
{
    return LogText::kMaxLines;
}

// The lines keep the count as they come and go; this only passes it on when it moved.
void InstanceLog::recompute()
{
    const int warnings = m_lines->heads(1);
    const int errors = m_lines->heads(2);
    if (warnings == m_warnings && errors == m_errors)
        return;
    m_warnings = warnings;
    m_errors = errors;
    emit countsChanged();
}

void InstanceLog::loadFromDisk()
{
    if (!m_item || !m_item->instance())
        return;
    const int generation = ++m_generation;
    m_readAfter = !m_item->running() && !m_item->launching();
    setReading(true);
    const QString relative = m_selectedLog.isEmpty() ? QStringLiteral("logs/latest.log") : m_selectedLog;
    const QString path = FS::PathCombine(m_item->instance()->gameRoot(), relative);
    QPointer<InstanceLog> self(this);
    (void)QtConcurrent::run([self, path, generation, known = LogUpload::known()] {
        const LogText::Chunk chunk = LogText::readTail(path, known);
        QMetaObject::invokeMethod(
            qApp,
            [self, chunk, generation] {
                if (!self || generation != self->m_generation)
                    return;
                self->setReading(false);
                self->setDropped(chunk.skipped);
                self->m_crashLine = chunk.crash;
                self->m_previous = chunk.last;
                self->m_previousFrame = chunk.lastFrame;
                self->push(chunk.text, chunk.levels, chunk.heads);
                emit self->crashLineChanged();
            },
            Qt::QueuedConnection);
    });
}

void InstanceLog::findCauses()
{
    if (!m_item || !m_item->instance() || live() || m_lines->count() == 0)
        return;
    // The list is shared, not copied.
    const QStringList lines = m_lines->all();
    const QString mods = m_item->instance()->modsRoot();
    QPointer<InstanceLog> self(this);
    (void)QtConcurrent::run([self, lines, mods, generation = m_generation, trims = m_trimRound] {
        QList<LogText::Cause> found = LogText::causesIn(lines, {});
        // Whose code a line is from is asked of the jars, and only when there is something to ask.
        if (!found.isEmpty())
            found = LogText::causesIn(lines, ::Runtime::readModFolder(mods));
        QVariantList causes;
        for (const LogText::Cause& one : std::as_const(found))
            causes.append(QVariantMap{ { "line", one.line }, { "title", one.title } });
        QMetaObject::invokeMethod(
            qApp,
            [self, causes, generation, trims] {
                if (self && generation == self->m_generation && trims == self->m_trimRound)
                    self->setCauses(causes);
            },
            Qt::QueuedConnection);
    });
}

void InstanceLog::setCauses(const QVariantList& causes)
{
    if (causes != m_causes) {
        m_causes = causes;
        emit causesChanged();
    }
    // The line that says it is a better place to look than the start of the last errors.
    const int line = causes.isEmpty() ? m_crashLine : causes.first().toMap().value(QStringLiteral("line")).toInt();
    if (line != m_crashLine) {
        m_crashLine = line;
        emit crashLineChanged();
    }
}

void InstanceLog::clear()
{
    m_causesSoon.stop();
    dropNews();
    if (!m_causes.isEmpty()) {
        m_causes.clear();
        emit causesChanged();
    }
    // A read from disk that is still on its way belongs to what was shown before: it must not land in the empty log.
    ++m_generation;
    setReading(false);
    // The lines go from the screen, not from the log: an upload from before is still behind by all that came since.
    m_cleared = seenLines() + m_pendingText.size() + std::exchange(m_inWork, 0);
    m_lines->clear();
    m_trimRound++;
    if (!m_hits.isEmpty()) {
        m_hits.clear();
        emit hitsChanged();
    }
    m_pendingText.clear();
    m_pendingLevel.clear();
    m_pendingChars = 0;
    setDropped(0);
    m_previous = 0;
    m_previousFrame = false;
    m_warnings = 0;
    m_errors = 0;
    emit countsChanged();
    if (m_crashLine != -1) {
        m_crashLine = -1;
        emit crashLineChanged();
    }
}

void InstanceLog::setReading(bool on)
{
    if (m_reading == on)
        return;
    m_reading = on;
    emit readingChanged();
}

void InstanceLog::search(const QString& query)
{
    const int round = ++m_searchRound;
    m_query = query;
    m_searching = !query.isEmpty();
    if (query.isEmpty()) {
        if (!m_hits.isEmpty()) {
            m_hits.clear();
            emit hitsChanged();
        }
        emit searched();
        return;
    }
    // The list is shared, not copied: a full console is 16 MB of text.
    const QStringList lines = m_lines->all();
    const int trims = m_trimRound;
    QPointer<InstanceLog> self(this);
    (void)QtConcurrent::run([self, lines, query, round, trims] {
        QList<int> hits;
        for (int i = 0; i < lines.size(); i++) {
            if (lines.at(i).contains(query, Qt::CaseInsensitive))
                hits.append(i);
        }
        const int seen = static_cast<int>(lines.size());
        QMetaObject::invokeMethod(
            qApp,
            [self, hits, query, round, trims, seen] {
                if (!self || round != self->m_searchRound)
                    return;
                // Lines left the front meanwhile: every number is off, so it is looked through again.
                if (trims != self->m_trimRound) {
                    self->search(query);
                    return;
                }
                self->m_searching = false;
                self->m_hits = hits;
                emit self->hitsChanged();
                self->lookFrom(seen);
                emit self->searched();
            },
            Qt::QueuedConnection);
    });
}

// The lines from here on, which the search has not seen yet.
void InstanceLog::lookFrom(int from)
{
    bool more = false;
    for (int i = std::max(0, from); i < m_lines->count(); i++) {
        if (m_lines->textAt(i).contains(m_query, Qt::CaseInsensitive)) {
            m_hits.append(i);
            more = true;
        }
    }
    if (more)
        emit hitsChanged();
}

int InstanceLog::hitAt(int i) const
{
    return i >= 0 && i < m_hits.size() ? m_hits.at(i) : -1;
}

bool InstanceLog::isHit(int line) const
{
    return std::binary_search(m_hits.begin(), m_hits.end(), line);
}

QVariantList InstanceLog::atLevel(int level) const
{
    QVariantList out;
    out.reserve(m_lines->heads(level));
    for (int i = 0; i < m_lines->count(); i++) {
        if (m_lines->headAt(i) && m_lines->levelAt(i) == level)
            out.append(i);
    }
    return out;
}

int InstanceLog::firstAt(int level) const
{
    if (m_lines->heads(level) == 0)
        return -1;
    for (int i = 0; i < m_lines->count(); i++) {
        if (m_lines->headAt(i) && m_lines->levelAt(i) == level)
            return i;
    }
    return -1;
}

QString InstanceLog::whole() const
{
    const QString text = m_lines->all().join(QLatin1Char('\n'));
    if (m_dropped == 0)
        return text;
    const QString note = m_dropped < 0 ? tr("[Older lines are not included here]")
                                       : tr("[%n older line(s) are not included here]", nullptr, m_dropped);
    return note + QLatin1Char('\n') + text;
}

void InstanceLog::copyAll()
{
    QGuiApplication::clipboard()->setText(whole());
    say(QStringLiteral("success"), tr("Log copied"), tr("%n line(s) are on your clipboard.", nullptr, m_lines->count()));
}

QString InstanceLog::uploadLink() const
{
    return linkFor(m_item, m_selectedLog).address;
}

bool InstanceLog::uploading() const
{
    return m_upload && m_upload->busy();
}

QString InstanceLog::uploadHost() const
{
    return LogUpload::host();
}

bool InstanceLog::uploadAgreed() const
{
    return m_item && m_item->library() && m_item->library()->store()->value(QStringLiteral("logUploadAgreed:") + LogUpload::host()).toBool();
}

void InstanceLog::upload(bool agree)
{
    if (!m_item || uploading() || m_lines->count() == 0)
        return;
    // The yes is kept per service: a new place to send logs is asked about again.
    if (agree && m_item->library())
        m_item->library()->store()->setValue(QStringLiteral("logUploadAgreed:") + LogUpload::host(), true);
    if (!uploadAgreed())
        return;
    if (!m_upload) {
        m_upload = new LogUpload(this);
        connect(m_upload, &LogUpload::finished, this, [this](const QString& link, const QString& error) {
            // A link is for the log it was made from, not whatever is shown when it comes back.
            if (m_item && m_item->instance() && m_item->instanceId() == m_uploadFor && m_selectedLog == m_uploadLog &&
                m_item->instance()->getLaunchTask() == m_uploadRun.data())
                m_uploadError = error;
            checkUpload();
            emit uploadChanged();
            if (!link.isEmpty()) {
                // Kept with the crash it is about, so the link can be found again.
                if (const CrashBook::Entry* crash = CrashBook::newest(CrashWatch::get()->book(m_uploadFor)); crash && !crash->solved && !live() && (m_uploadLog.isEmpty() || crash->identity.contains(QLatin1Char('/') + m_uploadLog + QLatin1Char('|'))))
                    CrashWatch::get()->uploaded(m_uploadFor, link);
                QGuiApplication::clipboard()->setText(link);
                say(QStringLiteral("success"), tr("Log uploaded"), tr("The link %1 is on your clipboard.").arg(link));
            } else {
                say(QStringLiteral("error"), tr("The log was not uploaded"), error);
            }
        });
    }
    m_uploadError.clear();
    m_uploadFor = m_item->instanceId();
    m_uploadLog = m_selectedLog;
    m_uploadRun = m_item->instance() ? m_item->instance()->getLaunchTask() : nullptr;
    m_upload->start(whole(), m_uploadFor, m_uploadLog, m_uploadRun, seenLines(), hasEnd());
    emit uploadChanged();
}

void InstanceLog::copyLink()
{
    const QString link = uploadLink();
    if (link.isEmpty())
        return;
    QGuiApplication::clipboard()->setText(link);
    say(QStringLiteral("success"), tr("Link copied"), link);
}

void InstanceLog::copyLine(int index)
{
    if (index < 0 || index >= m_lines->count())
        return;
    QGuiApplication::clipboard()->setText(m_lines->textAt(index));
    say(QStringLiteral("success"), tr("Line copied"));
}

void InstanceLog::copyLines(int from, int to)
{
    const int first = std::max(0, std::min(from, to));
    const int last = std::min(m_lines->count() - 1, std::max(from, to));
    if (first > last)
        return;
    QGuiApplication::clipboard()->setText(m_lines->all().mid(first, last - first + 1).join(QLatin1Char('\n')));
    say(QStringLiteral("success"), tr("%n line(s) copied", nullptr, last - first + 1));
}

void InstanceLog::dumpThreads()
{
    if (m_dumping || !live() || !m_item->instance())
        return;
    LaunchTask* task = m_item->instance()->getLaunchTask();
    if (!task || task->pid() <= 0) {
        say(QStringLiteral("error"), tr("No thread dump"), tr("The game has not started yet."));
        return;
    }
    if (!m_dump) {
        m_dump = new ThreadDump(this);
        const auto over = [this] {
            m_dumping = false;
            emit dumpingChanged();
        };
        connect(m_dump, &ThreadDump::finished, this, [this, over](const QStringList& lines) {
            over();
            writeDump(lines);
        });
        connect(m_dump, &ThreadDump::askedGame, this, [over] {
            over();
            say(QStringLiteral("success"), tr("Thread dump requested"), tr("The game writes it into this log."));
        });
        connect(m_dump, &ThreadDump::failed, this, [this, over](bool found) {
            over();
            say(QStringLiteral("error"), tr("No thread dump"),
                !found              ? tr("This needs a full Java (a JDK), and none was found on this PC. The smaller Java most games use has no tool for it.")
                : m_dump->timedOut() ? tr("The game did not answer within 20 seconds. It may be too stuck to reply. Try again, or close it.")
                                     : tr("The game did not answer. It may have closed, or be too stuck to reply."));
        });
    }
    m_dumpTask = task;
    m_dumping = true;
    emit dumpingChanged();
    m_dump->start(FreezeWatch::gameOf(m_item->instance()));
}

void InstanceLog::writeDump(const QStringList& lines)
{
    QStringList text;
    text.reserve(lines.size() + 2);
    text << tr("Thread dump at %1").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss"))) << lines << tr("End of the thread dump");
    LaunchTask* task = m_dumpTask;
    const bool here = m_active && m_source && task && task->getLogModel().get() == m_source;
    if (here) {
        m_dumpMark = text.first();
        m_dumpLines = static_cast<int>(text.size());
    }
    // Into the run's own log, so it is still there after a look at another page. A log that stopped
    // because it was full takes nothing more; then the console shows it by itself.
    if (task && !task->getLogModel()->isOverFlow())
        task->onLogLines(text, MessageLevel::Launcher);
    else if (here)
        take(text, QList<int>(text.size(), 0));
}

void InstanceLog::openFolder()
{
    if (m_item && m_item->instance())
        DesktopServices::openPath(FS::PathCombine(m_item->instance()->gameRoot(), "logs"), true);
}

}  // namespace Portal
