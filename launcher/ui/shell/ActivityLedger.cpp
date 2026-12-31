// SPDX-License-Identifier: GPL-3.0-only
#include "ActivityLedger.h"

#include <QTimer>

#include <algorithm>
#include "DiscoverBackend.h"
#include "DiscoverJob.h"
#include "SettingsJavaGet.h"
#include "tasks/Task.h"

namespace Portal {

Activity* Activity::s_current = nullptr;

namespace {
// How long a finished job stays in the list, so a glance at it after the toast still finds it.
constexpr int kDoneStaysMs = 6000;
}  // namespace

Activity::Activity(QObject* parent) : QAbstractListModel(parent)
{
    s_current = this;
}

Activity::~Activity()
{
    if (s_current == this)
        s_current = nullptr;
}

Activity* Activity::current()
{
    return s_current;
}

int Activity::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_jobs.size());
}

QVariant Activity::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_jobs.size())
        return {};
    const Job& job = m_jobs.at(index.row());
    switch (role) {
        case IdRole:
            return job.id;
        case KindRole:
            return job.kind;
        case TitleRole:
        case Qt::DisplayRole:
            return job.title;
        case DetailRole:
            return job.detail;
        case ProgressRole:
            return job.progress;
        case StateRole:
            return job.state;
        case CanCancelRole:
            return isBusy(job.state) && static_cast<bool>(job.hooks.cancel);
        case CanRetryRole:
            return job.state == QLatin1String("failed") && (job.hooks.retry || job.hooks.again);
        case CanOpenRole:
            return job.state == QLatin1String("done") && !job.instanceId.isEmpty();
        case InstanceIdRole:
            return job.instanceId;
        default:
            return {};
    }
}

QHash<int, QByteArray> Activity::roleNames() const
{
    return {
        { IdRole, "jobId" },          { KindRole, "kind" },           { TitleRole, "title" },        { DetailRole, "detail" },
        { ProgressRole, "progress" }, { StateRole, "jobState" },         { CanCancelRole, "canCancel" }, { CanRetryRole, "canRetry" },
        { CanOpenRole, "canOpen" },   { InstanceIdRole, "instanceId" },
    };
}

int Activity::busy() const
{
    return static_cast<int>(std::count_if(m_jobs.cbegin(), m_jobs.cend(), [](const Job& job) { return isBusy(job.state); }));
}

int Activity::failed() const
{
    return static_cast<int>(std::count_if(m_jobs.cbegin(), m_jobs.cend(), [](const Job& job) { return job.state == QLatin1String("failed"); }));
}

void Activity::setLeaving(bool leaving)
{
    if (m_leaving == leaving)
        return;
    m_leaving = leaving;
    emit leavingChanged();
}

int Activity::rowOf(const QString& id) const
{
    for (int i = 0; i < m_jobs.size(); i++) {
        if (m_jobs.at(i).id == id)
            return i;
    }
    return -1;
}

void Activity::changedAt(int row)
{
    const QModelIndex at = index(row);
    emit dataChanged(at, at);
}

void Activity::countsMayHaveChanged()
{
    const int nowBusy = busy();
    const int nowFailed = failed();
    const int nowCount = count();
    if (nowBusy == m_lastBusy && nowFailed == m_lastFailed && nowCount == m_lastCount)
        return;
    m_lastBusy = nowBusy;
    m_lastFailed = nowFailed;
    m_lastCount = nowCount;
    if (nowBusy == 0 && m_stopping) {
        m_stopping = false;
        emit stoppingChanged();
    }
    emit countsChanged();
}

QString Activity::add(const QString& kind, const QString& title, const QString& instanceId, Hooks hooks, const QString& state)
{
    Job job;
    job.id = QStringLiteral("a%1").arg(++m_serial);
    job.kind = kind;
    job.title = title;
    job.instanceId = instanceId;
    job.hooks = std::move(hooks);
    job.state = state;
    const int row = static_cast<int>(m_jobs.size());
    beginInsertRows({}, row, row);
    m_jobs.append(std::move(job));
    endInsertRows();
    countsMayHaveChanged();
    return m_jobs.at(row).id;
}

void Activity::setDetail(const QString& id, const QString& detail)
{
    const int row = rowOf(id);
    if (row < 0 || m_jobs.at(row).detail == detail)
        return;
    m_jobs[row].detail = detail;
    changedAt(row);
}

void Activity::setProgress(const QString& id, double progress)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    progress = progress < 0 ? -1 : std::min(progress, 1.0);
    if (qFuzzyCompare(m_jobs.at(row).progress + 2.0, progress + 2.0))
        return;
    m_jobs[row].progress = progress;
    changedAt(row);
}

void Activity::setState(const QString& id, const QString& state)
{
    const int row = rowOf(id);
    if (row < 0 || m_jobs.at(row).state == state)
        return;
    m_jobs[row].state = state;
    changedAt(row);
    countsMayHaveChanged();
}

void Activity::succeed(const QString& id, const QString& detail)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    Job& job = m_jobs[row];
    job.state = QStringLiteral("done");
    job.progress = 1;
    if (!detail.isEmpty())
        job.detail = detail;
    changedAt(row);
    countsMayHaveChanged();
    QTimer::singleShot(kDoneStaysMs, this, [this, id] {
        const int at = rowOf(id);
        if (at >= 0 && m_jobs.at(at).state == QLatin1String("done"))
            drop(id);
    });
}

void Activity::fail(const QString& id, const QString& reason)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    Job& job = m_jobs[row];
    job.state = QStringLiteral("failed");
    job.detail = reason;
    changedAt(row);
    countsMayHaveChanged();
}

void Activity::drop(const QString& id)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    beginRemoveRows({}, row, row);
    m_jobs.removeAt(row);
    endRemoveRows();
    countsMayHaveChanged();
}

QString Activity::track(Task* task, const QString& kind, const QString& title, const QString& instanceId, Hooks hooks)
{
    if (!task)
        return {};
    if (!hooks.cancel) {
        QPointer<Task> guard(task);
        hooks.cancel = [guard] {
            if (guard && guard->canAbort())
                guard->abort();
        };
    }
    const QString id = add(kind, title, instanceId, std::move(hooks));
    connect(task, &Task::progress, this, [this, id](qint64 current, qint64 total) { setProgress(id, total > 0 ? static_cast<double>(current) / static_cast<double>(total) : -1); });
    connect(task, &Task::status, this, [this, id](QString text) {
        while (text.endsWith(QLatin1Char('.')))
            text.chop(1);
        if (!text.isEmpty())
            setDetail(id, text);
    });
    connect(task, &Task::succeeded, this, [this, id] { succeed(id); });
    connect(task, &Task::failed, this, [this, id](const QString& reason) { fail(id, reason.trimmed()); });
    // Stopped on purpose: nothing is left to show.
    connect(task, &Task::aborted, this, [this, id] { drop(id); });
    // A task that goes away without saying how it ended is not left looking busy.
    connect(task, &QObject::destroyed, this, [this, id] {
        const int row = rowOf(id);
        if (row >= 0 && isBusy(m_jobs.at(row).state))
            drop(id);
    });
    return id;
}

void Activity::cancel(const QString& id)
{
    const int row = rowOf(id);
    if (row < 0 || !isBusy(m_jobs.at(row).state) || !m_jobs.at(row).hooks.cancel)
        return;
    // The hook can change the list under it.
    const std::function<void()> hook = m_jobs.at(row).hooks.cancel;
    hook();
}

void Activity::retry(const QString& id)
{
    const int row = rowOf(id);
    if (row < 0 || m_jobs.at(row).state != QLatin1String("failed"))
        return;
    if (const std::function<QString()> again = m_jobs.at(row).hooks.again) {
        // It stays, with the reason, when nothing took its place: it is all there is to try again with.
        if (const QString why = again(); why.isEmpty())
            drop(id);
        else
            fail(id, why);
        return;
    }
    if (!m_jobs.at(row).hooks.retry)
        return;
    const std::function<void()> hook = m_jobs.at(row).hooks.retry;
    // A retry that starts a job of its own shows up as that one.
    drop(id);
    hook();
}

void Activity::dismiss(const QString& id)
{
    const int row = rowOf(id);
    if (row < 0 || isBusy(m_jobs.at(row).state))
        return;
    const std::function<void()> hook = m_jobs.at(row).hooks.dismiss;
    drop(id);
    if (hook)
        hook();
}

void Activity::stopAll()
{
    if (busy() == 0)
        return;
    if (!m_stopping) {
        m_stopping = true;
        emit stoppingChanged();
    }
    QStringList ids;
    for (const Job& job : std::as_const(m_jobs)) {
        if (isBusy(job.state) && job.hooks.cancel)
            ids.append(job.id);
    }
    for (const QString& id : ids)
        cancel(id);
    countsMayHaveChanged();
}

QStringList Activity::busyTitles() const
{
    QStringList out;
    for (const Job& job : m_jobs) {
        if (!isBusy(job.state))
            continue;
        // How long a world still takes on its way to a friend decides whether one waits for it.
        out.append(job.kind == QLatin1String("world") && !job.detail.isEmpty() ? tr("%1. %2").arg(job.title, job.detail) : job.title);
    }
    return out;
}

QVariantList Activity::snapshot() const
{
    QVariantList out;
    for (const Job& job : m_jobs) {
        out.append(QVariantMap{ { "id", job.id },
                                { "kind", job.kind },
                                { "title", job.title },
                                { "detail", job.detail },
                                { "progress", job.progress },
                                { "state", job.state },
                                { "instanceId", job.instanceId } });
    }
    return out;
}

// ---- Discover's queue ----

void Activity::watchDiscover(Discover* discover)
{
    if (!discover || m_discover == discover)
        return;
    m_discover = discover;
    connect(discover, &Discover::queueChanged, this, &Activity::syncDiscover);
    syncDiscover();
}

void Activity::syncDiscover()
{
    if (!m_discover)
        return;
    QSet<QString> present;
    const QVariantList queue = m_discover->queue();
    for (const QVariant& value : queue) {
        auto* job = qobject_cast<DiscoverJob*>(value.value<QObject*>());
        if (!job)
            continue;
        const QString key = job->jobId();
        present.insert(key);
        const QString phase = job->phase();
        QString id = m_fromDiscover.value(key);
        const bool finished = phase == QLatin1String("done") || phase == QLatin1String("failed");
        if (rowOf(id) < 0) {
            // A finished job that has left the list is not brought back; one that was retried is.
            if (finished && (phase == QLatin1String("done") || m_discoverShown.contains(key)))
                continue;
            QPointer<Discover> discover(m_discover);
            QPointer<DiscoverJob> guard(job);
            Hooks hooks;
            hooks.cancel = [discover, guard] {
                if (discover && guard)
                    discover->cancel(guard);
            };
            hooks.retry = [discover, guard] {
                if (discover && guard)
                    discover->retry(guard);
            };
            hooks.dismiss = [discover, guard] {
                if (discover && guard)
                    discover->dismiss(guard);
            };
            const bool update = job->kind() == QLatin1String("update");
            const QString title = update ? tr("Updating %1").arg(job->title()) : tr("Installing %1").arg(job->title());
            id = add(job->type() == QLatin1String("modpack") ? QStringLiteral("pack") : QStringLiteral("content"), title, job->instanceId(), std::move(hooks),
                     QStringLiteral("queued"));
            m_fromDiscover.insert(key, id);
            m_discoverShown.insert(key);
            connect(job, &DiscoverJob::changed, this, &Activity::syncDiscover, Qt::UniqueConnection);
        }
        const int row = rowOf(id);
        if (row < 0)
            continue;
        if (phase == QLatin1String("done")) {
            if (m_jobs.at(row).state != QLatin1String("done")) {
                m_jobs[row].instanceId = job->instanceId();
                succeed(id, job->stage());
            }
            continue;
        }
        if (phase == QLatin1String("failed")) {
            if (m_jobs.at(row).state != QLatin1String("failed"))
                fail(id, job->error());
            continue;
        }
        setState(id, phase == QLatin1String("queued") ? QStringLiteral("queued") : QStringLiteral("running"));
        setDetail(id, phase == QLatin1String("blocked") ? tr("Waiting for files to be downloaded by hand") : job->stage());
        setProgress(id, phase == QLatin1String("queued") ? -1 : job->progress());
    }
    // Gone from Discover's queue: cancelled, dismissed or cleared there.
    for (auto it = m_fromDiscover.begin(); it != m_fromDiscover.end();) {
        if (present.contains(it.key())) {
            ++it;
            continue;
        }
        const int row = rowOf(it.value());
        if (row >= 0 && m_jobs.at(row).state != QLatin1String("done"))
            drop(it.value());
        it = m_fromDiscover.erase(it);
    }
}

// ---- Java downloads ----

void Activity::watchJava(JavaGet* java)
{
    if (!java || m_java == java)
        return;
    m_java = java;
    connect(java, &JavaGet::changed, this, &Activity::syncJava);
    connect(java, &JavaGet::progressChanged, this, &Activity::syncJava);
    syncJava();
}

void Activity::syncJava()
{
    if (!m_java)
        return;
    const QString state = m_java->state();
    if (state == QLatin1String("downloading")) {
        if (rowOf(m_javaJob) < 0) {
            QPointer<JavaGet> java(m_java);
            Hooks hooks;
            hooks.cancel = [java] {
                if (java)
                    java->cancel();
            };
            hooks.retry = [java] {
                if (java)
                    java->download();
            };
            m_javaJob = add(QStringLiteral("java"), tr("Downloading %1").arg(JavaGet::labelOf(m_java->major())), {}, std::move(hooks));
        }
        setDetail(m_javaJob, m_java->step());
        setProgress(m_javaJob, m_java->progress());
        return;
    }
    if (rowOf(m_javaJob) < 0)
        return;
    if (state == QLatin1String("done"))
        succeed(m_javaJob);
    else if (state == QLatin1String("failed"))
        fail(m_javaJob, m_java->error());
    else
        drop(m_javaJob);
    m_javaJob.clear();
}

}  // namespace Portal
