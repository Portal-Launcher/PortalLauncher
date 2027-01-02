// SPDX-License-Identifier: GPL-3.0-only
#include "PackPiecesTask.h"

#include <QFile>

#include <utility>

#include "Application.h"
#include "net/ApiHeaderProxy.h"
#include "net/NetJob.h"
#include "net/Request.h"
#include "tasks/WorkerTask.h"

PackPiecesTask::PackPiecesTask(QUrl url, QString gameFolder, QString out)
    : m_url(std::move(url)), m_gameFolder(std::move(gameFolder)), m_out(std::move(out)), m_parts(m_out + QStringLiteral(".parts"))
{
    setAbortable(true);
}

PackPiecesTask::~PackPiecesTask()
{
    QFile::remove(m_parts);
}

bool PackPiecesTask::canAsk(const QUrl& url)
{
#ifdef LAUNCHER_UI_DRIVER
    // The stand-in of the scripted runs, which is this PC.
    if (url.scheme() == QLatin1String("http") && url.host() == QLatin1String("127.0.0.1"))
        return true;
#endif
    return url.scheme() == QLatin1String("https") && !url.host().isEmpty();
}

bool PackPiecesTask::abort()
{
    return m_step ? m_step->abort() : false;
}

void PackPiecesTask::runThen(Task* task, std::function<void()> then)
{
    m_step.reset(task);
    connect(task, &Task::succeeded, this, std::move(then));
    connect(task, &Task::failed, this, &PackPiecesTask::emitFailed);
    connect(task, &Task::aborted, this, &PackPiecesTask::emitAborted);
    task->start();
}

void PackPiecesTask::ask(const QList<PackPieces::Span>& spans, bool shown, std::function<void()> then)
{
    qint64 size = 0;
    for (const PackPieces::Span& span : spans)
        size = std::max(size, span.to + span.size);
    QFile parts(m_parts);
    if (!parts.open(QIODevice::WriteOnly | QIODevice::Truncate) || !parts.resize(size)) {
        emitFailed(parts.errorString());
        return;
    }
    parts.close();

    auto* job = new NetJob(tr("Modpack download"), APPLICATION->network());
    job->setAskRetry(false);
    // The first ask says whether the server does this at all, and when it does not there is no use in asking again.
    job->setRetries(m_file->size < 0 ? 0 : 2);
    for (const PackPieces::Span& span : spans) {
        Net::Request::Spec spec;
        spec.url = m_url;
        auto request = Net::Request::makeCustomRequest(spec);
        request->addHeaderProxy(std::make_unique<Net::ApiHeaderProxy>());
        request->setSink(std::make_unique<Net::RangeSink>(m_file, span.from, span.size, m_parts, span.to));
        job->addNetAction(request);
    }
    if (shown) {
        connect(job, &Task::progress, this, &PackPiecesTask::setProgress);
        connect(job, &Task::stepProgress, this, &PackPiecesTask::propagateStepProgress);
    }
    runThen(job, std::move(then));
}

void PackPiecesTask::executeTask()
{
    // One byte, to hear how long the file is and whether parts of it can be had at all.
    ask({ { 0, 1, 0 } }, false, [this] { askTail(); });
}

void PackPiecesTask::askTail()
{
    if (!m_pick && m_file->size < SMALL) {
        emitFailed(QStringLiteral("small enough to fetch whole"));
        return;
    }
    m_tailFrom = m_file->size - std::min(m_file->size, PackPieces::TAIL);
    ask({ { m_tailFrom, m_file->size - m_tailFrom, 0 } }, false, [this] { readTail(); });
}

void PackPiecesTask::readTail()
{
    QFile parts(m_parts);
    const QByteArray tail = parts.open(QIODevice::ReadOnly) ? parts.readAll() : QByteArray();
    parts.close();
    const auto end = PackPieces::findEnd(tail, m_file->size);
    if (!end) {
        emitFailed(QStringLiteral("not a zip that can be read in parts"));
        return;
    }
    if (end->at >= m_tailFrom) {
        plan(tail.mid(end->at - m_tailFrom, end->size), *end);
        return;
    }
    ask({ { end->at, end->size, 0 } }, false, [this, end = *end] {
        QFile listed(m_parts);
        plan(listed.open(QIODevice::ReadOnly) ? listed.readAll() : QByteArray(), end);
    });
}

void PackPiecesTask::plan(const QByteArray& list, const PackPieces::End& end)
{
    setStatus(tr("Comparing the pack with what is here"));
    runThen(new WorkerTask([plan = m_plan, list, end, folder = m_gameFolder, pick = m_pick, whole = m_file->size](WorkerTask::Job& job) -> Result<> {
            const auto entries = PackPieces::readList(list, end);
            if (!entries)
                return std::unexpected(QStringLiteral("the list in the zip can't be used"));
            *plan = PackPieces::planFor(pick ? pick(*entries) : *entries, folder, [&job] { return job.stopped(); });
            // With nearly all of it new, one whole file with its own hash is the better deal.
            if (!pick && plan->fetch > whole / 10 * 9)
                return std::unexpected(QStringLiteral("nearly all of it is new"));
            return {};
        }),
        [this] { fetch(); });
}

void PackPiecesTask::fetch()
{
    if (m_plan->spans.isEmpty()) {
        put();
        return;
    }
    setStatus(tr("Downloading what changed in the pack"));
    ask(m_plan->spans, true, [this] { put(); });
}

void PackPiecesTask::put()
{
    setStatus(tr("Putting the pack together"));
    runThen(new WorkerTask([plan = m_plan, parts = m_parts, out = m_out](WorkerTask::Job& job) -> Result<> {
            return PackPieces::assemble(*plan, parts, out, [&job] { return job.stopped(); });
        }),
        [this] {
            qDebug() << "Pack put together:" << received() << "bytes fetched of" << whole();
            emitSucceeded();
        });
}
