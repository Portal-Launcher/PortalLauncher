// SPDX-License-Identifier: GPL-3.0-only
#include "SelfUpdateLab.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>

namespace SelfUpdate {

// Where the worker leaves its answers; once the port is gone nothing is delivered.
struct FeedPort::Post {
    std::mutex lock;
    QObject* receiver = nullptr;

    template <class F>
    void post(F&& f)
    {
        const std::lock_guard<std::mutex> guard(lock);
        if (receiver)
            QMetaObject::invokeMethod(receiver, std::forward<F>(f), Qt::QueuedConnection);
    }
};

namespace {

qint64 speed()
{
    bool ok = false;
    const qint64 wanted = qEnvironmentVariable("PORTAL_UPDATE_FEED_SPEED").toLongLong(&ok);
    return ok && wanted > 0 ? wanted : 8LL * 1024 * 1024;
}

QByteArray sha256Of(const QString& file)
{
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&in);
    return hash.result().toHex();
}

// Nothing in a manifest reaches outside the folder.
bool safe(const QString& path)
{
    if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.startsWith(QLatin1Char('\\')) || path.contains(QStringLiteral("..")) ||
        path.contains(QLatin1Char(':')))
        return false;
    return !QDir::isAbsolutePath(path);
}

struct Entry {
    QString path;
    qint64 size = 0;
    QByteArray sha256;
};

bool same(const QString& file, const Entry& entry)
{
    const QFileInfo info(file);
    return info.isFile() && info.size() == entry.size && sha256Of(file) == entry.sha256;
}

void writeStage(const QString& staging, const QString& to, bool complete, qint64 done, qint64 total)
{
    const QJsonObject stage{ { QStringLiteral("to"), to },
                             { QStringLiteral("complete"), complete },
                             { QStringLiteral("doneBytes"), done },
                             { QStringLiteral("downloadBytes"), total } };
    QSaveFile out(QDir(staging).filePath(QStringLiteral("stage.json")));
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(stage).toJson());
        out.commit();
    }
}

// Fetches what `installDir` lacks of `version` into `staging`, paced, until done or stopped. An empty answer is done.
QString fetch(const QString& feed,
              const QString& installDir,
              const QString& version,
              const QString& staging,
              const std::function<void(qint64, qint64, double)>& said,
              const std::stop_token& stop)
{
    const QString from = QDir(feed).filePath(version);
    QFile list(QDir(from).filePath(QStringLiteral("portal-files.json")));
    if (!list.open(QIODevice::ReadOnly))
        return QObject::tr("The release has no list of files.");
    const QJsonObject manifest = QJsonDocument::fromJson(list.readAll()).object();
    QList<Entry> wanted;
    qint64 total = 0;
    for (const QJsonValue& value : manifest.value(QStringLiteral("files")).toArray()) {
        const QJsonObject file = value.toObject();
        Entry entry{ file.value(QStringLiteral("path")).toString(), file.value(QStringLiteral("size")).toInteger(),
                     file.value(QStringLiteral("sha256")).toString().toLatin1().toLower() };
        if (!safe(entry.path))
            return QObject::tr("The list of files names a place outside the install folder.");
        if (same(QDir(installDir).filePath(entry.path), entry))
            continue;  // the install has it already
        wanted.append(entry);
        total += entry.size;
    }
    const QDir into(QDir(staging).filePath(QStringLiteral("files")));
    if (!QDir().mkpath(into.path()))
        return QObject::tr("The staging folder could not be made.");
    writeStage(staging, version, false, 0, total);

    QElapsedTimer clock;
    clock.start();
    const qint64 rate = speed();
    qint64 done = 0;
    qint64 sent = 0;
    const auto pace = [&] {
        const qint64 due = sent * 1000 / rate;
        while (clock.elapsed() < due && !stop.stop_requested())
            std::this_thread::sleep_for(std::chrono::milliseconds(std::min<qint64>(40, due - clock.elapsed() + 1)));
        return !stop.stop_requested();
    };
    const auto tell = [&] {
        said(done, total, clock.elapsed() > 0 ? static_cast<double>(sent) * 1000.0 / static_cast<double>(clock.elapsed()) : 0.0);
    };
    tell();
    for (const Entry& entry : wanted) {
        const QString target = into.filePath(entry.path);
        if (same(target, entry)) {
            done += entry.size;
            continue;
        }
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile source(QDir(from).filePath(QStringLiteral("files/") + entry.path));
        if (!source.open(QIODevice::ReadOnly))
            return QObject::tr("%1 could not be fetched.").arg(entry.path);
        QFile part(target + QStringLiteral(".part"));
        if (!part.open(QIODevice::ReadWrite))
            return QObject::tr("%1 could not be written.").arg(entry.path);
        // A part from an earlier try goes on where it stopped.
        const qint64 had = std::min(part.size(), entry.size);
        part.seek(had);
        source.seek(had);
        done += had;
        while (!source.atEnd()) {
            const QByteArray chunk = source.read(128 * 1024);
            if (chunk.isEmpty() || part.write(chunk) != chunk.size())
                return QObject::tr("%1 could not be written.").arg(entry.path);
            done += chunk.size();
            sent += chunk.size();
            tell();
            if (!pace()) {
                part.close();
                writeStage(staging, version, false, done, total);
                return {};
            }
        }
        part.close();
        if (sha256Of(part.fileName()) != entry.sha256) {
            part.remove();
            return QObject::tr("%1 did not match the release.").arg(entry.path);
        }
        QFile::remove(target);
        if (!part.rename(target))
            return QObject::tr("%1 could not be put in place.").arg(entry.path);
    }
    writeStage(staging, version, true, done, total);
    tell();
    return {};
}

}  // namespace

FeedPort::FeedPort(QString installDir, QString helper, QString oldUpdater, QString dataDir, QString feed, QObject* parent)
    : EnginePort(std::move(installDir), std::move(helper), std::move(oldUpdater), std::move(dataDir), parent)
    , m_feed(std::move(feed))
    , m_post(std::make_shared<Post>())
{
    m_post->receiver = this;
}

FeedPort::~FeedPort()
{
    m_feedStop.request_stop();
    const std::lock_guard<std::mutex> guard(m_post->lock);
    m_post->receiver = nullptr;
}

void FeedPort::releases(bool beta, std::function<void(const QList<Release>&, const QString& error)> done)
{
    QList<Release> list;
    QString error;
    QFile in(QDir(m_feed).filePath(QStringLiteral("releases.json")));
    if (!in.open(QIODevice::ReadOnly)) {
        error = tr("The list of releases could not be reached.");
    } else {
        for (const QJsonValue& value : QJsonDocument::fromJson(in.readAll()).array()) {
            const QJsonObject r = value.toObject();
            Release release;
            release.version = r.value(QStringLiteral("version")).toString();
            release.published = r.value(QStringLiteral("published")).toString();
            release.notes = r.value(QStringLiteral("notes")).toString();
            release.page = r.value(QStringLiteral("page")).toString();
            release.prerelease = r.value(QStringLiteral("prerelease")).toBool();
            if (!release.version.isEmpty() && (beta || !release.prerelease))
                list.append(release);
        }
    }
    // Answered later, as a check over the network is.
    QTimer::singleShot(0, this, [done = std::move(done), list, error] { done(list, error); });
}

void FeedPort::stage(const Release& release,
                     const QString& staging,
                     bool background,
                     std::function<void(const Progress&)> progress,
                     std::function<void(const QString& error, bool stopped)> done)
{
    Q_UNUSED(background)
    m_feedStop = std::stop_source();
    const int run = ++m_feedRun;
    m_feedProgress = std::move(progress);
    m_feedDone = std::move(done);
    auto post = m_post;
    const std::stop_token stop = m_feedStop.get_token();
    std::thread([this, post, run, stop, feed = m_feed, installDir = m_installDir, version = release.version, staging] {
        QElapsedTimer since;
        since.start();
        qint64 lastSaid = -1000;
        const auto said = [&](qint64 done, qint64 total, double rate) {
            const bool last = total > 0 && done >= total;
            if (!last && since.elapsed() - lastSaid < 33)
                return;
            lastSaid = since.elapsed();
            const Progress out{ done, total, rate, QStringLiteral("downloading") };
            post->post([this, run, out] {
                if (run == m_feedRun && m_feedProgress)
                    m_feedProgress(out);
            });
        };
        const QString error = fetch(feed, installDir, version, staging, said, stop);
        const bool stopped = stop.stop_requested();
        post->post([this, run, error, stopped] {
            if (run != m_feedRun || !m_feedDone)
                return;
            auto finished = std::move(m_feedDone);
            m_feedDone = nullptr;
            m_feedProgress = nullptr;
            finished(stopped ? QString() : error, stopped);
        });
    }).detach();
}

void FeedPort::stop()
{
    m_feedStop.request_stop();
}

bool FeedPort::complete(const QString& staging) const
{
    QFile in(QDir(staging).filePath(QStringLiteral("stage.json")));
    if (!in.open(QIODevice::ReadOnly))
        return false;
    return QJsonDocument::fromJson(in.readAll()).object().value(QStringLiteral("complete")).toBool();
}

void FeedPort::discard(const QString& path)
{
    QDir(path).removeRecursively();
}

}  // namespace SelfUpdate
