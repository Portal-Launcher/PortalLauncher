// SPDX-License-Identifier: GPL-3.0-only
#include "StoreKeeper.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QtConcurrentRun>

#include <algorithm>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "net/ContentCache.h"

StoreKeeper* StoreKeeper::s_current = nullptr;

namespace {

constexpr int kQueueQuietMs = 3000;
constexpr int kSweepQuietMs = 5000;
constexpr int kLookEveryMs = 30 * 1000;

// What the game folders of an instance hold, as one number: names, sizes and times of every file
// the store takes. Read from the folder listings only, so it costs no file opens.
quint64 fingerprint(const QString& root)
{
    quint64 print = 0;
    for (const QString& game : { QStringLiteral("minecraft"), QStringLiteral(".minecraft") }) {
        for (const QString& sub : { QStringLiteral("mods"), QStringLiteral("resourcepacks"), QStringLiteral("texturepacks"), QStringLiteral("shaderpacks") }) {
            QDirIterator it(QDir(root).filePath(game + QLatin1Char('/') + sub), QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                it.next();
                if (!ContentCache::isContentName(it.fileName()))
                    continue;
                const QFileInfo info = it.fileInfo();
                // Added up, so the order the folder lists them in does not matter.
                print += qHashMulti(0, info.filePath(), info.size(), info.lastModified().toMSecsSinceEpoch());
            }
        }
    }
    return print;
}

// One file from the internet, read whole into `into`. Runs on the worker, with its own event loop.
bool download(QNetworkAccessManager& net, const QUrl& url, const QString& into, const QString& userAgent)
{
    if (!url.isValid() || url.scheme() != QLatin1String("https"))
        return false;
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QEventLoop loop;
    QNetworkReply* reply = net.get(request);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(120 * 1000, &loop, &QEventLoop::quit);
    loop.exec();
    const bool ok = reply->isFinished() && reply->error() == QNetworkReply::NoError;
    if (!reply->isFinished())
        reply->abort();
    const QByteArray body = ok ? reply->readAll() : QByteArray();
    reply->deleteLater();
    if (!ok || body.isEmpty())
        return false;
    QSaveFile file(into);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(body);
    return file.commit();
}

QByteArray fetchJson(QNetworkAccessManager& net, const QUrl& url, const QString& userAgent)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent);
    QEventLoop loop;
    QNetworkReply* reply = net.get(request);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(30 * 1000, &loop, &QEventLoop::quit);
    loop.exec();
    const bool ok = reply->isFinished() && reply->error() == QNetworkReply::NoError;
    if (!reply->isFinished())
        reply->abort();
    const QByteArray body = ok ? reply->readAll() : QByteArray();
    reply->deleteLater();
    return body;
}

// Where the metadata of an instance file says it came from: the .index folder beside the mods
// keeps one small file per mod, naming the file and its address. A CurseForge file has no address
// written down, only its file id, which is where CurseForge's file server keeps it.
QString metadataUrl(const QString& path)
{
    const QFileInfo file(path);
    QString name = file.fileName();
    if (name.endsWith(QLatin1String(".disabled")))
        name.chop(9);
    const QDir index(file.absoluteDir().filePath(QStringLiteral(".index")));
    for (const QFileInfo& toml : index.entryInfoList({ QStringLiteral("*.pw.toml") }, QDir::Files)) {
        QFile meta(toml.absoluteFilePath());
        if (!meta.open(QIODevice::ReadOnly))
            continue;
        QString fileName;
        QString url;
        qint64 curseFile = 0;
        while (!meta.atEnd()) {
            const QString line = QString::fromUtf8(meta.readLine()).trimmed();
            const QString value = line.section(QLatin1Char('='), 1).trimmed();
            auto unquoted = [&value] {
                return value.size() >= 2 && (value.front() == QLatin1Char('"') || value.front() == QLatin1Char('\'')) ? value.mid(1, value.size() - 2)
                                                                                                                        : value;
            };
            if (line.startsWith(QLatin1String("filename")))
                fileName = unquoted();
            else if (line.startsWith(QLatin1String("url")))
                url = unquoted();
            else if (line.startsWith(QLatin1String("file-id")))
                curseFile = value.toLongLong();
        }
        if (fileName != name)
            continue;
        if (url.isEmpty() && curseFile > 0)
            url = QStringLiteral("https://mediafilez.forgecdn.net/files/%1/%2/%3")
                      .arg(curseFile / 1000)
                      .arg(curseFile % 1000)
                      .arg(QString::fromLatin1(QUrl::toPercentEncoding(fileName)));
        return url;
    }
    return {};
}

}  // namespace

StoreKeeper::StoreKeeper(InstanceList* instances, QObject* parent)
    : QObject(parent), m_instances(instances), m_stop(std::make_shared<std::atomic_bool>(false)), m_running(std::make_shared<Running>())
{
    s_current = this;
    m_pool.setMaxThreadCount(1);
    m_userAgent = APPLICATION ? APPLICATION->getUserAgent() : QStringLiteral("PortalLauncher");

    m_firstTimer.setSingleShot(true);
    connect(&m_firstTimer, &QTimer::timeout, this, &StoreKeeper::shareNow);
    m_queueTimer.setSingleShot(true);
    m_queueTimer.setInterval(kQueueQuietMs);
    connect(&m_queueTimer, &QTimer::timeout, this, &StoreKeeper::runPass);
    m_sweepTimer.setSingleShot(true);
    m_sweepTimer.setInterval(kSweepQuietMs);
    connect(&m_sweepTimer, &QTimer::timeout, this, [this] {
        m_sweepPending = true;
        runPass();
    });
    // A recycle bin emptied outside the launcher says nothing; once an hour the store looks.
    m_hourly.setInterval(60 * 60 * 1000);
    connect(&m_hourly, &QTimer::timeout, this, &StoreKeeper::sweepSoon);

    // Files copied into an instance by hand are noticed by looking every so often. A folder watch
    // would hold each folder open, and Windows then cannot move the instance to the recycle bin in
    // one piece: it copies it instead, and every shared file in it becomes a copy of its own.
    m_lookTimer.setInterval(kLookEveryMs);
    connect(&m_lookTimer, &QTimer::timeout, this, &StoreKeeper::lookForChanges);
    // The list loads row by row and says so as a model; a copy, an import or a delete says it in
    // either way. Many of those in a row are one change.
    m_libraryTimer.setSingleShot(true);
    m_libraryTimer.setInterval(200);
    connect(&m_libraryTimer, &QTimer::timeout, this, &StoreKeeper::libraryChanged);
    if (instances) {
        auto changed = [this] { m_libraryTimer.start(); };
        connect(instances, &InstanceList::instancesChanged, this, changed);
        connect(instances, &QAbstractItemModel::rowsInserted, this, changed);
        connect(instances, &QAbstractItemModel::rowsRemoved, this, changed);
        connect(instances, &QAbstractItemModel::modelReset, this, changed);
    }
}

void StoreKeeper::libraryChanged()
{
    followInstances();
    QSet<QString> now;
    for (const auto& instance : instancesFor({}))
        now.insert(instance.id);
    // Anything new to the library (an import, a copy, one brought back from the bin) is looked at.
    for (const QString& id : std::as_const(now)) {
        if (!m_seen.contains(id))
            queue(id);
    }
    // One that left may have taken the last name of a stored file with it.
    for (const QString& id : std::as_const(m_seen)) {
        if (!now.contains(id)) {
            sweepSoon();
            break;
        }
    }
    m_seen = now;
}

StoreKeeper::~StoreKeeper()
{
    if (s_current == this)
        s_current = nullptr;
    // The pass checks this between files; a kill or a close midway is what the journal is for.
    m_stop->store(true);
    m_pool.clear();
    m_pool.waitForDone(3000);
}

StoreKeeper* StoreKeeper::current()
{
    return s_current;
}

int StoreKeeper::alsoIn(const QString& path) const
{
    if (!m_hasUsage || path.isEmpty())
        return 0;
    return m_usage.alsoIn.value(QDir::cleanPath(QDir::fromNativeSeparators(path)).toLower(), 0);
}

void StoreKeeper::start(int delayMs)
{
    followInstances();
    // The first pass goes over all of these; only what comes after is new.
    for (const auto& instance : instancesFor({}))
        m_seen.insert(instance.id);
    m_firstTimer.start(std::max(0, delayMs));
    m_hourly.start();
    m_lookTimer.start();
}

void StoreKeeper::followInstances()
{
    if (!m_instances)
        return;
    QStringList roots;
    for (int i = 0; i < m_instances->count(); i++) {
        BaseInstance* instance = m_instances->at(i);
        if (!instance)
            continue;
        roots.append(QFileInfo(instance->instanceRoot()).absolutePath());
        if (!m_connected.contains(instance)) {
            m_connected.insert(instance);
            const QString id = instance->id();
            connect(instance, &QObject::destroyed, this, [this, instance] { m_connected.remove(instance); });
            connect(instance, &BaseInstance::runningStatusChanged, this, [this, id](bool running) {
                bool noneLeft = false;
                {
                    QMutexLocker locker(&m_running->mutex);
                    if (running)
                        m_running->ids.insert(id);
                    else
                        m_running->ids.remove(id);
                    noneLeft = m_running->ids.isEmpty();
                }
                if (running)
                    return;
                // Skipped while it ran; its turn now. A pass that stopped for the game carries on.
                if (m_yielded && noneLeft) {
                    m_yielded = false;
                    m_pendingAll = true;
                }
                queue(id);
            });
            if (instance->isRunning()) {
                QMutexLocker locker(&m_running->mutex);
                m_running->ids.insert(id);
            }
        }
    }
    roots.removeDuplicates();
    ContentCache::setInstanceFolders(roots);
}

void StoreKeeper::lookForChanges()
{
    if (m_busy || m_looking)
        return;
    m_looking = true;
    const QList<StoreTakeIn::Instance> all = instancesFor({});
    const QPointer<StoreKeeper> self(this);
    (void)QtConcurrent::run(&m_pool, [self, all] {
        QHash<QString, quint64> prints;
        for (const auto& instance : all)
            prints.insert(instance.id, fingerprint(instance.root));
        QMetaObject::invokeMethod(
            qApp,
            [self, prints] {
                if (!self)
                    return;
                self->m_looking = false;
                for (auto it = prints.constBegin(); it != prints.constEnd(); ++it) {
                    const auto was = self->m_prints.constFind(it.key());
                    if (was != self->m_prints.constEnd() && was.value() != it.value())
                        self->queue(it.key());
                }
                // What a pass leaves behind is what the next look compares with (finishPass).
                for (auto it = prints.constBegin(); it != prints.constEnd(); ++it) {
                    if (!self->m_pending.contains(it.key()))
                        self->m_prints.insert(it.key(), it.value());
                }
            },
            Qt::QueuedConnection);
    });
}

void StoreKeeper::shareNow()
{
    m_firstTimer.stop();
    m_pendingAll = true;
    runPass();
}

void StoreKeeper::queue(const QString& instanceId)
{
    if (instanceId.isEmpty())
        return;
    m_pending.insert(instanceId);
    m_queueTimer.start();
}

void StoreKeeper::sweepSoon()
{
    m_sweepTimer.start();
}

QList<StoreTakeIn::Instance> StoreKeeper::instancesFor(const QSet<QString>& ids) const
{
    QList<StoreTakeIn::Instance> out;
    if (!m_instances)
        return out;
    for (int i = 0; i < m_instances->count(); i++) {
        BaseInstance* instance = m_instances->at(i);
        if (instance && (ids.isEmpty() || ids.contains(instance->id())))
            out.append({ instance->id(), instance->instanceRoot() });
    }
    return out;
}

void StoreKeeper::setState(const QString& state, double progress)
{
    if (m_state == state && qFuzzyCompare(m_progress + 1, progress + 1))
        return;
    m_state = state;
    m_progress = progress;
    emit changed();
}

void StoreKeeper::runPass()
{
    // The first pass has not happened: anything asked for now is part of it.
    if (m_firstTimer.isActive())
        return;
    if (m_busy) {
        m_queueTimer.start();
        return;
    }
    const bool all = m_pendingAll;
    const QSet<QString> ids = all ? QSet<QString>() : m_pending;
    const bool sweepOnly = !all && ids.isEmpty();
    if (sweepOnly && !m_sweepPending)
        return;
    m_pendingAll = false;
    m_pending.clear();
    m_sweepPending = false;
    m_busy = true;

    const QList<StoreTakeIn::Instance> allInstances = instancesFor({});
    const QList<StoreTakeIn::Instance> work = sweepOnly ? QList<StoreTakeIn::Instance>() : instancesFor(ids);
    if (!work.isEmpty())
        setState(QStringLiteral("sharing"), 0);

    const auto stop = m_stop;
    const auto running = m_running;
    const QPointer<StoreKeeper> self(this);
    (void)QtConcurrent::run(&m_pool, [self, stop, running, work, allInstances] {
        StoreTakeIn::Options options;
        options.stop = stop.get();
        options.running = [running](const QString& id) {
            QMutexLocker locker(&running->mutex);
            return running->ids.contains(id);
        };
        options.yield = [running] {
            QMutexLocker locker(&running->mutex);
            return !running->ids.isEmpty();
        };
        options.progress = [self](const StoreTakeIn::Progress& progress) {
            const double fraction = progress.total > 0 ? static_cast<double>(progress.done) / progress.total : 1.0;
            QMetaObject::invokeMethod(
                qApp,
                [self, fraction] {
                    if (self && self->m_busy && self->m_state == QLatin1String("sharing"))
                        self->setState(QStringLiteral("sharing"), fraction);
                },
                Qt::QueuedConnection);
        };
        StoreTakeIn::Report report;
        if (!work.isEmpty()) {
            report = StoreTakeIn::takeIn(work, options);
            qDebug().noquote() << QStringLiteral("Shared store: took in %1 instances in %2 ms: %3 files, %4 shared already, %5 linked (%6 bytes freed), %7 new, %8 kept apart, %9 busy, %10 read, %11 leftovers")
                                      .arg(report.instances)
                                      .arg(report.ms)
                                      .arg(report.files)
                                      .arg(report.shared)
                                      .arg(report.linked)
                                      .arg(report.bytesFreed)
                                      .arg(report.added)
                                      .arg(report.kept)
                                      .arg(report.busy)
                                      .arg(report.hashed)
                                      .arg(report.leftovers)
                               << (report.stopped ? "(stopped)" : "");
        }
        StoreTakeIn::Usage usage;
        if (!stop->load()) {
            const StoreTakeIn::Sweep swept = StoreTakeIn::sweep(stop.get());
            if (swept.removed > 0)
                qDebug() << "Shared store: let go of" << swept.removed << "files nothing uses," << swept.bytes << "bytes";
            usage = StoreTakeIn::usage(allInstances, stop.get());
        }
        // How the folders look now that the pass is through them: a later look compares with this,
        // so the pass's own replacements are not taken for files that arrived.
        QHash<QString, quint64> passed;
        for (const auto& instance : work)
            passed.insert(instance.id, fingerprint(instance.root));
        QMetaObject::invokeMethod(
            qApp,
            [self, report, usage, passed] {
                if (self)
                    self->finishPass(report, usage, passed);
            },
            Qt::QueuedConnection);
    });
}

void StoreKeeper::finishPass(const StoreTakeIn::Report& report, const StoreTakeIn::Usage& usage, const QHash<QString, quint64>& prints)
{
    m_busy = false;
    for (auto it = prints.constBegin(); it != prints.constEnd(); ++it)
        m_prints.insert(it.key(), it.value());
    if (!prints.isEmpty()) {
        m_report = report;
        m_reported = true;
        // A game that was running is looked at again when it closes (see followInstances).
        if (report.yielded)
            m_yielded = true;
    }
    if (!m_stop->load()) {
        m_usage = usage;
        m_hasUsage = true;
        emit usageChanged();
    }
    setState(QStringLiteral("idle"), 1);
    emit changed();
    if (!m_pending.isEmpty() || m_pendingAll || m_sweepPending)
        m_queueTimer.start();
}

void StoreKeeper::checkFiles()
{
    if (m_busy) {
        return;
    }
    m_busy = true;
    setState(QStringLiteral("checking"), 0);
    const QList<StoreTakeIn::Instance> all = instancesFor({});
    const auto stop = m_stop;
    const QString userAgent = m_userAgent;
    const QPointer<StoreKeeper> self(this);
    (void)QtConcurrent::run(&m_pool, [self, stop, all, userAgent] {
        QNetworkAccessManager net;
        auto fetch = [&net, userAgent](const QString& sha1, const QStringList& names, const QString& into) {
            // Modrinth knows most files by their SHA-1; the metadata of the instance names the rest.
            const QByteArray json = fetchJson(net, QUrl(QStringLiteral("https://api.modrinth.com/v2/version_file/%1?algorithm=sha1").arg(sha1)), userAgent);
            const QJsonArray files = QJsonDocument::fromJson(json).object().value(QLatin1String("files")).toArray();
            for (const QJsonValue& value : files) {
                const QJsonObject file = value.toObject();
                if (file.value(QLatin1String("hashes")).toObject().value(QLatin1String("sha1")).toString().compare(sha1, Qt::CaseInsensitive) == 0 &&
                    download(net, QUrl(file.value(QLatin1String("url")).toString()), into, userAgent))
                    return true;
            }
            for (const QString& name : names) {
                const QString url = metadataUrl(name);
                if (!url.isEmpty() && download(net, QUrl(url), into, userAgent))
                    return true;
            }
            return false;
        };
        auto progress = [self](int done, int total) {
            const double fraction = total > 0 ? static_cast<double>(done) / total : 1.0;
            // A few times per pass is plenty for a progress bar.
            if (total > 0 && done % std::max(1, total / 50) != 0)
                return;
            QMetaObject::invokeMethod(
                qApp,
                [self, fraction] {
                    if (self && self->m_state == QLatin1String("checking"))
                        self->setState(QStringLiteral("checking"), fraction);
                },
                Qt::QueuedConnection);
        };
        const StoreTakeIn::Check result = StoreTakeIn::check(all, stop.get(), progress, fetch);
        QMetaObject::invokeMethod(
            qApp,
            [self, result] {
                if (!self)
                    return;
                self->m_check = result;
                self->m_checked = true;
                self->m_busy = false;
                self->setState(QStringLiteral("idle"), 1);
                emit self->checked();
                // A repaired file may have changed who uses what.
                self->m_sweepPending = true;
                self->runPass();
            },
            Qt::QueuedConnection);
    });
}

void StoreKeeper::measureDelete(const QString& instanceId)
{
    const QList<StoreTakeIn::Instance> all = instancesFor({});
    const auto it = std::find_if(all.begin(), all.end(), [&instanceId](const StoreTakeIn::Instance& i) { return i.id == instanceId; });
    if (it == all.end())
        return;
    const StoreTakeIn::Instance instance = *it;
    const auto stop = m_stop;
    const QPointer<StoreKeeper> self(this);
    // Not on the store's own thread: the answer is wanted while a question is on screen.
    (void)QtConcurrent::run([self, stop, instance, all] {
        const StoreTakeIn::DeleteCost cost = StoreTakeIn::deleteCost(instance, all, stop.get());
        QMetaObject::invokeMethod(
            qApp,
            [self, instance, cost] {
                if (self)
                    emit self->deleteMeasured(instance.id, static_cast<double>(cost.frees), static_cast<double>(cost.sharedBytes), cost.sharedFiles,
                                              cost.otherInstances);
            },
            Qt::QueuedConnection);
    });
}
