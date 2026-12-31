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
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QtConcurrentRun>

#include <algorithm>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "Leaving.h"
#include "net/ContentCache.h"
#include "net/Online.h"
#include "ui/shell/NoticesBackend.h"

StoreKeeper* StoreKeeper::s_current = nullptr;

namespace {

constexpr int kQueueQuietMs = 3000;
constexpr int kSweepQuietMs = 5000;
constexpr int kLookEveryMs = 30 * 1000;
// How long a stored file somebody wrote into is left alone before it is looked at.
constexpr int kSettlesMs = 45 * 1000;

// What the game folders of an instance hold, as one number: names, sizes and times of every file
// the store takes. Read from the folder listings only, so it costs no file opens.
quint64 fingerprint(const QString& root)
{
    quint64 print = 0;
    QStringList folders = StoreTakeIn::besideFolders(root);
    for (const QString& game : { QStringLiteral("minecraft"), QStringLiteral(".minecraft") }) {
        for (const QString& sub : { QStringLiteral("mods"), QStringLiteral("resourcepacks"), QStringLiteral("texturepacks"), QStringLiteral("shaderpacks") })
            folders.append(QDir(root).filePath(game + QLatin1Char('/') + sub));
    }
    for (const QString& folder : std::as_const(folders)) {
        QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            if (!ContentCache::isContentName(it.fileName()))
                continue;
            const QFileInfo info = it.fileInfo();
            // Added up, so the order the folder lists them in does not matter.
            print += qHashMulti(0, info.filePath(), info.size(), info.lastModified().toMSecsSinceEpoch());
        }
    }
    return print;
}

// Asks for things on the worker, with its own event loop. It gives up at once when Portal closes or the line is gone.
struct Asker {
    QNetworkAccessManager net;
    QString userAgent;
    std::shared_ptr<std::atomic_bool> stop;
    std::shared_ptr<std::atomic_bool> silent;
    // Whether a server said anything at all since this was last cleared.
    bool answered = false;

    // A download is no reason to keep Portal from closing: what is not finished is dropped.
    bool over() const { return stop->load() || silent->load() || Leaving::begun(); }

    // What came back, or nothing.
    QByteArray get(QNetworkRequest request, int limitMs)
    {
        if (over())
            return {};
        request.setHeader(QNetworkRequest::UserAgentHeader, userAgent);
        QEventLoop loop;
        QNetworkReply* reply = net.get(request);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QTimer::singleShot(limitMs, &loop, &QEventLoop::quit);
        QTimer look;
        QObject::connect(&look, &QTimer::timeout, &loop, [this, &loop] {
            if (over())
                loop.quit();
        });
        look.start(100);
        loop.exec();
        const bool ok = reply->isFinished() && reply->error() == QNetworkReply::NoError;
        const bool heard = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() > 0;
        answered = answered || heard;
        // Whether that was this server or the line is found out once, instead of waiting for every file.
        if (!heard && !over())
            QMetaObject::invokeMethod(qApp, [] { Net::Online::get()->wonder(); }, Qt::QueuedConnection);
        if (!reply->isFinished())
            reply->abort();
        const QByteArray body = ok ? reply->readAll() : QByteArray();
        reply->deleteLater();
        return body;
    }
};

// One file from the internet, read whole into `into`.
bool download(Asker& asker, const QUrl& url, const QString& into)
{
    if (!url.isValid() || url.scheme() != QLatin1String("https"))
        return false;
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    const QByteArray body = asker.get(request, 120 * 1000);
    if (body.isEmpty())
        return false;
    QSaveFile file(into);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(body);
    return file.commit();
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
    m_silent->store(Net::Online::silent());
    connect(Net::Online::get(), &Net::Online::changed, this, [this] { m_silent->store(Net::Online::silent()); });
    // What a check could not fetch, it fetches now.
    connect(Net::Online::get(), &Net::Online::cameBack, this, [this] {
        m_edited.unite(std::exchange(m_editedWaiting, {}));
        if (m_checked && !m_check.waiting.isEmpty())
            checkFiles();
        else if (!m_edited.isEmpty() && !m_busy)
            checkFiles(std::exchange(m_edited, {}));
    });
    m_userAgent = APPLICATION ? APPLICATION->getUserAgent() : QStringLiteral("PortalLauncher");

    m_firstTimer.setSingleShot(true);
    connect(&m_firstTimer, &QTimer::timeout, this, [this] {
        // Never passed before (or the record is gone): everything. Otherwise only what changed.
        if (!m_hadRecord)
            shareNow();
        else
            lookForChanges(true);
    });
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

    // Files copied into an instance by hand are noticed when the launcher comes back to the front,
    // which is when the person who copied them comes back to it. A folder watch would hold each
    // folder open, and Windows then cannot move the instance to the recycle bin in one piece: it
    // copies it instead, and every shared file in it becomes a copy of its own. Looking on a clock
    // read every file name of every instance twice a minute, minimized and beside a game too.
    if (auto* gui = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        connect(gui, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive && !m_firstTimer.isActive() && (!m_lookedAt.isValid() || m_lookedAt.elapsed() > kLookEveryMs))
                lookForChanges();
        });
    }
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
    // Not while the list is still coming in at start: the first look after start covers those, and
    // taking each in as it arrived went over every instance of the library again at every start.
    // One that comes in later and was known at the last pass is compared with what it held then.
    bool lookAgain = false;
    for (const QString& id : std::as_const(now)) {
        if (m_seen.contains(id) || m_firstTimer.isActive())
            continue;
        if (m_prints.contains(id))
            lookAgain = true;
        else
            queue(id);
    }
    if (lookAgain)
        lookForChanges();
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
    loadPrints();
    m_firstTimer.start(std::max(0, delayMs));
    m_hourly.start();
}

void StoreKeeper::loadPrints()
{
    m_printsFile = QDir(ContentCache::folder()).filePath(QStringLiteral("keeper-prints.json"));
    QFile file(m_printsFile);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject saved = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = saved.constBegin(); it != saved.constEnd(); ++it) {
        bool ok = false;
        const quint64 print = it.value().toString().toULongLong(&ok);
        if (ok)
            m_prints.insert(it.key(), print);
    }
    m_hadRecord = !m_prints.isEmpty();
}

void StoreKeeper::savePrints() const
{
    if (m_printsFile.isEmpty())
        return;
    QJsonObject out;
    for (auto it = m_prints.constBegin(); it != m_prints.constEnd(); ++it) {
        if (!m_pending.contains(it.key()))
            out.insert(it.key(), QString::number(it.value()));
    }
    QSaveFile file(m_printsFile);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(out).toJson(QJsonDocument::Compact));
        file.commit();
    }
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

void StoreKeeper::lookForChanges(bool first)
{
    if (m_busy || m_looking) {
        // The start's look is not dropped, only put off.
        if (first)
            m_firstTimer.start(3000);
        return;
    }
    m_looking = true;
    m_lookedAt.start();
    const QList<StoreTakeIn::Instance> all = instancesFor({});
    const QPointer<StoreKeeper> self(this);
    (void)QtConcurrent::run(&m_pool, [self, all, first] {
        QHash<QString, quint64> prints;
        for (const auto& instance : all)
            prints.insert(instance.id, fingerprint(instance.root));
        QMetaObject::invokeMethod(
            qApp,
            [self, prints, first] {
                if (!self)
                    return;
                self->m_looking = false;
                for (auto it = prints.constBegin(); it != prints.constEnd(); ++it) {
                    const auto was = self->m_prints.constFind(it.key());
                    const bool known = was != self->m_prints.constEnd();
                    if ((known && was.value() != it.value()) || (!known && first))
                        self->queue(it.key());
                }
                if (first) {
                    // One that went while the launcher was closed may have taken the last name of a stored file.
                    for (auto it = self->m_prints.constBegin(); it != self->m_prints.constEnd(); ++it) {
                        if (!prints.contains(it.key())) {
                            self->m_sweepPending = true;
                            self->m_queueTimer.start();
                            break;
                        }
                    }
                    if (self->m_pending.isEmpty() && !self->m_sweepPending)
                        self->setState(QStringLiteral("idle"), 1);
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

void StoreKeeper::wantUsage()
{
    if (m_hasUsage || m_usagePending)
        return;
    m_usagePending = true;
    m_queueTimer.start();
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
    if (sweepOnly && !m_sweepPending && !m_usagePending)
        return;
    // Only who uses what was asked for: nothing is taken in or let go.
    const bool sweeps = !sweepOnly || m_sweepPending;
    m_pendingAll = false;
    m_pending.clear();
    m_sweepPending = false;
    m_usagePending = false;
    m_busy = true;

    const QList<StoreTakeIn::Instance> allInstances = instancesFor({});
    const QList<StoreTakeIn::Instance> work = sweepOnly ? QList<StoreTakeIn::Instance>() : instancesFor(ids);
    if (!work.isEmpty())
        setState(QStringLiteral("sharing"), 0);

    const auto stop = m_stop;
    const auto running = m_running;
    const QPointer<StoreKeeper> self(this);
    (void)QtConcurrent::run(&m_pool, [self, stop, running, work, allInstances, sweeps] {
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
            if (sweeps) {
                const StoreTakeIn::Sweep swept = StoreTakeIn::sweep(stop.get());
                if (swept.removed > 0)
                    qDebug() << "Shared store: let go of" << swept.removed << "files nothing uses," << swept.bytes << "bytes";
            }
            usage = StoreTakeIn::usage(allInstances, stop.get());
        }
        // How the folders look now that the pass is through them: a later look compares with this,
        // so the pass's own replacements are not taken for files that arrived. One a game kept
        // the pass out of is left unmarked, so it is taken in later even after a restart.
        QHash<QString, quint64> passed;
        for (const auto& instance : work) {
            if (!report.running.contains(instance.id))
                passed.insert(instance.id, fingerprint(instance.root));
        }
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
    if (!prints.isEmpty() && !report.stopped)
        savePrints();
    if (!prints.isEmpty()) {
        m_report = report;
        m_reported = true;
        m_edited.unite(report.edited);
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
    // A check asked for while the pass ran starts now.
    if (m_stop->load())
        return;
    if (std::exchange(m_checkPending, false))
        checkFiles();
    else if (!m_edited.isEmpty() && !report.yielded)
        // A big file may still be on its way in. With something else under way, the pass after that asks again.
        QTimer::singleShot(kSettlesMs, this, [this] {
            if (!m_busy && !m_edited.isEmpty() && !m_stop->load())
                checkFiles(std::exchange(m_edited, {}));
        });
}

void StoreKeeper::checkFiles(const QSet<QString>& only)
{
    if (m_busy) {
        // A pass is under way: the check follows it. One already checking needs no second.
        if (m_state != QLatin1String("checking"))
            m_checkPending = true;
        return;
    }
    m_checkPending = false;
    m_busy = true;
    if (only.isEmpty())
        setState(QStringLiteral("checking"), 0);
    const QList<StoreTakeIn::Instance> all = instancesFor({});
    const auto stop = m_stop;
    const QString userAgent = m_userAgent;
    const QPointer<StoreKeeper> self(this);
    (void)QtConcurrent::run(&m_pool, [self, stop, silent = m_silent, all, userAgent, only, keepIn = keptFolder()] {
        Asker asker;
        asker.userAgent = userAgent;
        asker.stop = stop;
        asker.silent = silent;
        QSet<QString> unanswered;
        auto look = [&asker](const QString& sha1, const QStringList& names, const QString& into) {
            // Modrinth knows most files by their SHA-1; the metadata of the instance names the rest.
            const QByteArray json = asker.get(QNetworkRequest(QUrl(QStringLiteral("https://api.modrinth.com/v2/version_file/%1?algorithm=sha1").arg(sha1))), 30 * 1000);
            const QJsonArray files = QJsonDocument::fromJson(json).object().value(QLatin1String("files")).toArray();
            for (const QJsonValue& value : files) {
                const QJsonObject file = value.toObject();
                if (file.value(QLatin1String("hashes")).toObject().value(QLatin1String("sha1")).toString().compare(sha1, Qt::CaseInsensitive) == 0 &&
                    download(asker, QUrl(file.value(QLatin1String("url")).toString()), into))
                    return true;
            }
            for (const QString& name : names) {
                const QString url = metadataUrl(name);
                if (!url.isEmpty() && download(asker, QUrl(url), into))
                    return true;
            }
            return false;
        };
        auto fetch = [&](const QString& sha1, const QStringList& names, const QString& into) {
            asker.answered = false;
            if (look(sha1, names, into))
                return true;
            // Cut off on the way counts too: the servers have it, and the line is what is missing.
            if (!asker.answered || silent->load())
                unanswered.insert(sha1);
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
        StoreTakeIn::Check result = StoreTakeIn::check(all, stop.get(), progress, fetch, keepIn, only);
        for (const QString& sha1 : std::as_const(unanswered)) {
            if (result.lost.removeAll(sha1) > 0)
                result.waiting.append(sha1);
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, result, whole = only.isEmpty()] {
                if (!self)
                    return;
                // A look at a few of them is not the check the player asked for.
                if (whole) {
                    self->m_check = result;
                    self->m_checked = true;
                } else {
                    self->m_editedWaiting = QSet<QString>(result.waiting.cbegin(), result.waiting.cend());
                }
                self->tellKept(result);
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

QString StoreKeeper::keptFolder()
{
    return QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("kept-files"));
}

void StoreKeeper::tellKept(const StoreTakeIn::Check& check)
{
    if (check.kept.isEmpty() && check.spoilt.isEmpty())
        return;
    const auto tell = [](const QString& name, const QString& path, const QString& title, const QString& detail) {
        Notices::Notice notice;
        notice.key = QStringLiteral("store.kept.") + name;
        notice.stamp = path + QString::number(QFileInfo(path).lastModified().toMSecsSinceEpoch());
        notice.act = Notices::Act::See;
        notice.weight = Notices::Weight::Soon;
        notice.icon = QStringLiteral("copy");
        notice.title = title;
        notice.detail = detail;
        notice.button = tr("Open folder");
        notice.action = QStringLiteral("keptFiles");
        Portal::NoticeCentre::tell(notice);
    };
    for (const auto& [name, path] : check.kept)
        tell(name, path, tr("A changed mod was kept for you"),
             tr("%1 was changed in one instance, which changed it in others too. They have the original back.").arg(name));
    for (const auto& [name, path] : check.spoilt)
        tell(name, path, tr("A damaged mod was replaced"), tr("%1 has the original back. The file as it was is kept, in case it was yours.").arg(name));
}

bool StoreKeeper::measureDelete(const QString& instanceId)
{
    const QList<StoreTakeIn::Instance> all = instancesFor({});
    const auto it = std::find_if(all.begin(), all.end(), [&instanceId](const StoreTakeIn::Instance& i) { return i.id == instanceId; });
    if (it == all.end())
        return false;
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
    return true;
}
