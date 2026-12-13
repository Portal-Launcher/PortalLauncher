// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceLog.h"

#include <QClipboard>
#include <QFile>
#include <QDir>
#include "GZip.h"
#include <QFileInfo>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QtConcurrentRun>

#include "BaseInstance.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "InstanceLogUpload.h"
#include "ShellLibrary.h"
#include "ShellStore.h"
#include "ShellNotice.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"

namespace Portal {

namespace {

constexpr int kMaxLines = 20000;

// Only the end of a very long log is worth reading.
QStringList readTail(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    constexpr qint64 window = 6 * 1024 * 1024;
    bool cut = false;
    QByteArray bytes;
    if (path.endsWith(QLatin1String(".gz"))) {
        const QString error = GZip::readGzFileByBlocks(&file, [&bytes, &cut](const QByteArray& block) {
            bytes.append(block);
            if (bytes.size() > window) {
                bytes = bytes.right(window);
                cut = true;
            }
            return true;
        });
        if (!error.isEmpty())
            return {};
    } else {
        cut = file.size() > window;
        if (cut)
            file.seek(file.size() - window);
        bytes = file.readAll();
    }
    QStringList lines = QString::fromUtf8(bytes).split(QLatin1Char('\n'));
    if (cut && !lines.isEmpty())
        lines.removeFirst();
    for (QString& line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
    }
    while (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    if (lines.size() > kMaxLines)
        lines = lines.mid(lines.size() - kMaxLines);
    return lines;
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

void LogLines::append(const QStringList& lines, const QList<int>& levels)
{
    if (lines.isEmpty())
        return;
    const int first = static_cast<int>(m_text.size());
    beginInsertRows({}, first, first + static_cast<int>(lines.size()) - 1);
    m_text.append(lines);
    m_level.append(levels);
    for (const QString& line : lines)
        m_lower.append(line.toLower());
    endInsertRows();
    emit countChanged();
}

void LogLines::clear()
{
    beginResetModel();
    m_text.clear();
    m_lower.clear();
    m_level.clear();
    endResetModel();
    emit countChanged();
}

void LogLines::trimFront(int n)
{
    n = std::min(n, static_cast<int>(m_text.size()));
    if (n <= 0)
        return;
    beginRemoveRows({}, 0, n - 1);
    m_text = m_text.mid(n);
    m_lower = m_lower.mid(n);
    m_level = m_level.mid(n);
    endRemoveRows();
    emit countChanged();
}

InstanceLog::InstanceLog(QObject* parent) : QObject(parent), m_lines(new LogLines(this))
{
    // The game can say a lot in a moment; the list is told once every few frames.
    m_flush.setSingleShot(true);
    m_flush.setInterval(50);
    connect(&m_flush, &QTimer::timeout, this, &InstanceLog::flushPending);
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
    // A link is for the log it was made from.
    m_uploadLink.clear();
    m_uploadError.clear();
    emit uploadChanged();
    refreshLogs();
    emit selectedLogChanged();
    ++m_generation;
    emit instanceChanged();
    emit liveChanged();
    clear();
    if (!m_item || !m_item->instance())
        return;

    BaseInstance* base = m_item->instance();
    connect(base, &BaseInstance::launchTaskChanged, this, [this](LaunchTask* task) {
        if (m_active && m_selectedLog.isEmpty())
            follow(task);
    });
    connect(m_item, &InstanceItem::activityChanged, this, [this] {
        emit liveChanged();
        // The first moment of a launch starts a fresh console.
        if (m_active && m_selectedLog.isEmpty() && m_item && m_item->launching() && !m_source)
            clear();
    });
    if (m_active)
        start();
}

void InstanceLog::refreshLogs()
{
    QVariantList logs{ QVariantMap{ { "id", QString() }, { "name", tr("Current console / latest.log") } } };
    if (m_item && m_item->instance()) {
        const QString root = m_item->instance()->gameRoot();
        for (const QString& folder : { QStringLiteral("logs"), QStringLiteral("crash-reports") }) {
            const QDir dir(FS::PathCombine(root, folder));
            const auto files = dir.entryInfoList({ QStringLiteral("*.log"), QStringLiteral("*.log.gz"), QStringLiteral("*.txt") }, QDir::Files, QDir::Time);
            for (const QFileInfo& file : files) {
                if (file.isSymLink())
                    continue;
                logs.append(QVariantMap{ { "id", folder + QLatin1Char('/') + file.fileName() },
                                         { "name", folder + QLatin1Char('/') + file.fileName() } });
            }
        }
    }
    m_logs = logs;
    emit logsChanged();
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
    m_uploadLink.clear();
    m_uploadError.clear();
    emit uploadChanged();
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
    ++m_generation;
    auto model = task->getLogModel();
    if (!model)
        return;
    m_source = model.get();
    // Lines the task already wrote.
    QStringList lines;
    QList<int> levels;
    auto read = [this, &lines, &levels](int first, int last) {
        for (int i = first; i <= last; i++) {
            const QModelIndex index = m_source->index(i);
            const QString text = m_source->data(index, Qt::DisplayRole).toString();
            const int level = m_source->data(index, LogModel::LevelRole).toInt();
            int mine = levelOf(text, m_previous);
            if (level >= 9)
                mine = 2;
            else if (level == 8)
                mine = std::max(mine, 1);
            m_previous = mine;
            lines.append(text);
            levels.append(mine);
        }
    };
    if (m_source->rowCount() > 0) {
        read(0, m_source->rowCount() - 1);
        push(lines, levels);
        lines.clear();
        levels.clear();
    }
    m_links << connect(m_source, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex&, int first, int last) {
        QStringList more;
        QList<int> moreLevels;
        for (int i = first; i <= last; i++) {
            const QModelIndex index = m_source->index(i);
            const QString text = m_source->data(index, Qt::DisplayRole).toString();
            const int level = m_source->data(index, LogModel::LevelRole).toInt();
            int mine = levelOf(text, m_previous);
            if (level >= 9)
                mine = 2;
            else if (level == 8)
                mine = std::max(mine, 1);
            m_previous = mine;
            more.append(text);
            moreLevels.append(mine);
        }
        m_pendingText.append(more);
        m_pendingLevel.append(moreLevels);
        if (!m_flush.isActive())
            m_flush.start();
    });
    m_links << connect(m_source, &QAbstractItemModel::modelReset, this, [this] { clear(); });
}

void InstanceLog::flushPending()
{
    if (m_pendingText.isEmpty())
        return;
    const QStringList text = m_pendingText;
    const QList<int> levels = m_pendingLevel;
    m_pendingText.clear();
    m_pendingLevel.clear();
    push(text, levels);
}

void InstanceLog::push(const QStringList& lines, const QList<int>& levels)
{
    m_lines->append(lines, levels);
    for (int level : levels) {
        if (level == 1)
            m_warnings++;
        else if (level == 2)
            m_errors++;
    }
    emit countsChanged();
    if (m_lines->count() > kMaxLines) {
        const int cut = m_lines->count() - kMaxLines + 2000;
        m_lines->trimFront(cut);
        m_crashLine = m_crashLine >= cut ? m_crashLine - cut : -1;
        emit trimmed(cut);
        recompute();
    }
}

void InstanceLog::recompute()
{
    int warnings = 0;
    int errors = 0;
    for (int i = 0; i < m_lines->count(); i++) {
        if (m_lines->levelAt(i) == 1)
            warnings++;
        else if (m_lines->levelAt(i) == 2)
            errors++;
    }
    m_warnings = warnings;
    m_errors = errors;
    emit countsChanged();
}

void InstanceLog::loadFromDisk()
{
    if (!m_item || !m_item->instance())
        return;
    const int generation = ++m_generation;
    const QString relative = m_selectedLog.isEmpty() ? QStringLiteral("logs/latest.log") : m_selectedLog;
    const QString path = FS::PathCombine(m_item->instance()->gameRoot(), relative);
    QPointer<InstanceLog> self(this);
    (void)QtConcurrent::run([self, path, generation] {
        const QStringList lines = readTail(path);
        QList<int> levels;
        levels.reserve(lines.size());
        int previous = 0;
        for (const QString& line : lines) {
            previous = levelOf(line, previous);
            levels.append(previous);
        }
        const int crash = crashStart(levels, lines);
        QMetaObject::invokeMethod(
            qApp,
            [self, lines, levels, crash, generation] {
                if (!self || generation != self->m_generation)
                    return;
                self->m_lines->append(lines, levels);
                self->recompute();
                self->m_previous = levels.isEmpty() ? 0 : levels.last();
                if (crash != self->m_crashLine) {
                    self->m_crashLine = crash;
                    emit self->crashLineChanged();
                }
            },
            Qt::QueuedConnection);
    });
}

void InstanceLog::clear()
{
    m_lines->clear();
    m_pendingText.clear();
    m_pendingLevel.clear();
    m_previous = 0;
    m_warnings = 0;
    m_errors = 0;
    emit countsChanged();
    if (m_crashLine != -1) {
        m_crashLine = -1;
        emit crashLineChanged();
    }
}

QVariantList InstanceLog::find(const QString& query) const
{
    QVariantList out;
    const QString q = query.toLower();
    if (q.isEmpty())
        return out;
    for (int i = 0; i < m_lines->count(); i++) {
        if (m_lines->lowerAt(i).contains(q))
            out.append(i);
    }
    return out;
}

QVariantList InstanceLog::atLevel(int level) const
{
    QVariantList out;
    for (int i = 0; i < m_lines->count(); i++) {
        if (m_lines->levelAt(i) >= level)
            out.append(i);
    }
    return out;
}

void InstanceLog::copyAll()
{
    QGuiApplication::clipboard()->setText(m_lines->joined());
    say(QStringLiteral("success"), tr("Log copied"), tr("%1 lines are on your clipboard.").arg(m_lines->count()));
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
            m_uploadLink = link;
            m_uploadError = error;
            emit uploadChanged();
            if (!link.isEmpty()) {
                QGuiApplication::clipboard()->setText(link);
                say(QStringLiteral("success"), tr("Log uploaded"), tr("The link %1 is on your clipboard.").arg(link));
            } else {
                say(QStringLiteral("error"), tr("The log was not uploaded"), error);
            }
        });
    }
    m_uploadError.clear();
    m_upload->start(m_lines->joined(), m_item->instanceId());
    emit uploadChanged();
}

void InstanceLog::copyLink()
{
    if (m_uploadLink.isEmpty())
        return;
    QGuiApplication::clipboard()->setText(m_uploadLink);
    say(QStringLiteral("success"), tr("Link copied"), m_uploadLink);
}

void InstanceLog::copyLine(int index)
{
    if (index < 0 || index >= m_lines->count())
        return;
    QGuiApplication::clipboard()->setText(m_lines->textAt(index));
    say(QStringLiteral("success"), tr("Line copied"));
}

void InstanceLog::openFolder()
{
    if (m_item && m_item->instance())
        DesktopServices::openPath(FS::PathCombine(m_item->instance()->gameRoot(), "logs"), true);
}

}  // namespace Portal
