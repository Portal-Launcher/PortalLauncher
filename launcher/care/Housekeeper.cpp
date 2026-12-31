// SPDX-License-Identifier: GPL-3.0-only
#include "care/Housekeeper.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QThread>
#include <QtConcurrentRun>

#include <algorithm>

#include "Application.h"
#include "InstanceList.h"
#include "minecraft/Component.h"
#include "minecraft/LaunchProfile.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/MojangDownloadInfo.h"
#include "minecraft/PackProfile.h"
#include "minecraft/update/LibrariesTask.h"
#include "settings/InstanceDirList.h"
#include "settings/SettingsObject.h"
#include "net/ContentCache.h"
#include "net/Online.h"
#include "portalsettings/WorldBackups.h"
#include "store/FolderMove.h"
#include "ui/shell/ActivityLedger.h"
#include "ui/shell/NoticesBackend.h"
#include "worldshrink/BackupVault.h"
#include "worldspace/WorldFiles.h"

namespace Care {

namespace {

constexpr int AGAIN_MS = 6 * 60 * 60 * 1000;   // looks at everything this often
constexpr int LATER_MS = 10 * 60 * 1000;       // when something else was going on
constexpr int BACK_MS = 60 * 1000;             // when the connection is back
constexpr int CACHE_DAYS = 30;
constexpr int PICTURE_DAYS = 60;
constexpr qint64 PICTURES_MOST = 200LL << 20;
constexpr int HISTORY = 24;
constexpr qint64 WORTH_SAYING = 1LL << 30;
constexpr int SLICE_MS = 4;

QPointer<Housekeeper> s_current;

// Below the data folder, or "" when it lies somewhere else.
QString below(const QString& dataRoot, const QString& path)
{
    const QString base = QDir::cleanPath(QDir(dataRoot).absolutePath()) + QLatin1Char('/');
    const QString full = QDir::cleanPath(QDir(dataRoot).absoluteFilePath(path));
#ifdef Q_OS_WIN
    constexpr auto same = Qt::CaseInsensitive;
#else
    constexpr auto same = Qt::CaseSensitive;
#endif
    return full.startsWith(base, same) ? full.mid(base.size()) : QString();
}

}  // namespace

Housekeeper::Housekeeper(InstanceList* instances, QObject* parent)
    : QObject(parent), m_instances(instances), m_file(QDir(dataRoot()).filePath(QStringLiteral("portal/housekeeping.json")))
{
    s_current = this;
    m_pool.setMaxThreadCount(1);
    m_pool.setThreadPriority(QThread::LowestPriority);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &Housekeeper::look);
    m_save.setSingleShot(true);
    connect(&m_save, &QTimer::timeout, this, &Housekeeper::save);
    // The game is told first and waits for nothing: once this returns no file is removed any more.
    connect(APPLICATION, &Application::updateAllowedChanged, this, [this](bool idle) {
        if (!idle)
            pause();
        // What the game opened to write into is unpacked. It is packed again soon, not only in some hours.
        else if (!m_running && APPLICATION->settings()->get("KeepFilesSmall").toBool() && m_timer.remainingTime() > LATER_MS)
            m_timer.start(LATER_MS);
    });
    if (Portal::Activity* activity = Portal::Activity::current()) {
        connect(activity, &Portal::Activity::countsChanged, this, [this, activity] {
            if (activity->busy() > 0)
                pause();
        });
    }

    connect(Net::Online::get(), &Net::Online::changed, this, [this] {
        if (Net::Online::silent())
            pause();
    });
    connect(Net::Online::get(), &Net::Online::cameBack, this, [this] {
        if (m_waits && !m_running)
            m_timer.start(BACK_MS);
    });

    // Two Portals on one data folder is rare, and then neither may remove what the other is about to start.
    const QString folder = QDir(dataRoot()).filePath(QStringLiteral("portal/open"));
    QDir().mkpath(folder);
    m_open = std::make_unique<QLockFile>(folder + QLatin1Char('/') + QString::number(QCoreApplication::applicationPid()));
    m_open->setStaleLockTime(0);
    m_open->tryLock(0);
}

Housekeeper::~Housekeeper()
{
    pause();
    m_pool.clear();
    m_pool.waitForDone();
    if (m_save.isActive())
        save();
}

void Housekeeper::forget(const QString& instanceRoot)
{
    QMetaObject::invokeMethod(
        qApp,
        [instanceRoot] {
            if (!s_current)
                return;
            s_current->load();
            s_current->m_ledger.forget(QDir::cleanPath(instanceRoot));
            s_current->m_save.start(2000);
        },
        Qt::QueuedConnection);
}

void Housekeeper::borrowed(MinecraftInstance* instance)
{
    Home home;
    if (!s_current || !instance || !s_current->needsOf(instance, home))
        return;
    s_current->load();
    // Known, and needed by no one: what another instance needs as well stays with that one.
    const QString root = QDir::cleanPath(instance->instanceRoot());
    s_current->m_ledger.saw(root, home);
    s_current->m_ledger.forget(root);
    s_current->m_save.start(2000);
}

void Housekeeper::start(int delayMs)
{
    // The file itself is read when it is needed, not while the window comes up.
    m_timer.start(delayMs);
}

QString Housekeeper::dataRoot() const
{
    return QDir(APPLICATION->dataRoot()).absolutePath();
}

bool Housekeeper::on() const
{
    return APPLICATION->settings()->get("AutoHousekeeping").toBool();
}

void Housekeeper::setOn(bool on)
{
    APPLICATION->settings()->set("AutoHousekeeping", on);
    if (on && !m_running)
        m_timer.start(2000);
    if (!on)
        pause();
    emit changed();
}

bool Housekeeper::quiet() const
{
    const Portal::Activity* activity = Portal::Activity::current();
    return APPLICATION->updatesAreAllowed() && !FolderMove::underWay() && !(activity && activity->busy() > 0) && m_instances &&
           m_instances->isLoaded();
}

bool Housekeeper::alone() const
{
    if (!m_open || !m_open->isLocked())
        return false;
    const QDir folder(QDir(dataRoot()).filePath(QStringLiteral("portal/open")));
    const QString own = QString::number(QCoreApplication::applicationPid());
    for (const QFileInfo& info : folder.entryInfoList(QDir::Files)) {
        if (info.fileName() == own)
            continue;
        // One left by a Portal that is gone can be locked, and goes with it.
        QLockFile other(info.filePath());
        other.setStaleLockTime(0);
        if (!other.tryLock(0))
            return false;
    }
    return true;
}

void Housekeeper::pause()
{
    if (m_gate)
        m_gate->close();
}

// ---- What is needed

void Housekeeper::look()
{
    if (m_running || !on())
        return;
    if (!quiet() || !alone()) {
        m_timer.start(LATER_MS);
        return;
    }
    // What goes can be fetched again. While that is not so, nothing goes.
    if (Net::Online::silent()) {
        m_waits = true;
        m_timer.start(LATER_MS);
        emit changed();
        return;
    }
    m_waits = false;
    load();
    m_running = true;
    m_gate = std::make_shared<Gate>();
    m_look = {};
    const QDir data(dataRoot());
    QStringList roots;
    for (int i = 0; i < m_instances->count(); i++) {
        auto* instance = dynamic_cast<MinecraftInstance*>(m_instances->at(i));
        if (!instance)
            continue;
        // Any path in there counts, whether or not the switch beside it is on.
        const QString java = instance->settings()->get("JavaPath").toString();
        m_look.places.append({ QDir::cleanPath(instance->instanceRoot()), instance->id(), instance->name(), java, {} });
        roots.append(m_look.places.last().root + QLatin1Char('/'));
    }
    m_look.chosen.append(APPLICATION->settings()->get("JavaPath").toString());
    m_look.chosen.append(APPLICATION->settings()->get("PinnedJavaPaths").toString());

    // A folder of instances that is not there now may hold some Portal has never seen.
    QStringList folders = InstanceDirList::read(APPLICATION->settings()->get("AdditionalInstanceDirs"));
    folders.append(APPLICATION->settings()->get("InstanceDir").toString());
    for (QString& folder : folders)
        folder = data.absoluteFilePath(folder);

    const QString javaDir = below(data.path(), APPLICATION->javaPath());
    const QPointer<Housekeeper> self(this);
    (void)QtConcurrent::run(&m_pool, [self, look = m_look, folders, javaDir, root = data.path(), gate = m_gate]() mutable {
        for (const QString& folder : folders) {
            if (!QFileInfo(folder).isDir())
                look.why = Housekeeper::tr("%1 cannot be reached, and the instances in it may need any of these files.").arg(QDir::toNativeSeparators(folder));
        }
        for (Place& place : look.places) {
            if (gate->closed())
                break;
            place.stamp = stampOf(place.root, root + QLatin1String("/meta"));
        }
        if (!javaDir.isEmpty() && !gate->closed()) {
            clearGoneJava(root + QLatin1Char('/') + javaDir);
            look.java = markedJava(root + QLatin1Char('/') + javaDir, javaDir);
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, look] {
                if (!self)
                    return;
                self->m_look = look;
                self->resolveSome();
            },
            Qt::QueuedConnection);
    });
}

// A few milliseconds at a time: with a hundred instances this is felt otherwise.
void Housekeeper::resolveSome()
{
    QElapsedTimer spent;
    spent.start();
    while (m_look.next < m_look.places.size()) {
        if (m_gate->closed()) {
            m_running = false;
            m_timer.start(LATER_MS);
            return;
        }
        if (spent.elapsed() >= SLICE_MS) {
            QTimer::singleShot(16, this, &Housekeeper::resolveSome);
            return;
        }
        const Place& place = m_look.places.at(m_look.next++);
        if (m_ledger.knows(place.root, place.stamp))
            m_ledger.chose(place.root, place.name, place.java);
        else if (!resolve(place) && m_look.why.isEmpty())
            m_look.why = tr("Portal does not know yet what %1 is made of. It will after its next start.").arg(place.name);
    }
    judge();
}

bool Housekeeper::resolve(const Place& place)
{
    auto* instance = m_instances ? dynamic_cast<MinecraftInstance*>(m_instances->getInstanceById(place.id)) : nullptr;
    if (!instance || place.stamp.isEmpty())
        return false;
    Home home;
    home.name = place.name;
    home.stamp = place.stamp;
    home.java = place.java;
    if (!needsOf(instance, home))
        return false;
    m_ledger.saw(place.root, home);
    return true;
}

bool Housekeeper::needsOf(MinecraftInstance* instance, Home& home) const
{
    PackProfile* pack = instance->getPackProfile();
    if (!pack || !pack->isLoaded() || pack->getCurrentTask() || pack->rowCount() == 0)
        return false;
    // A part whose description is missing would only be left out, and what it needs would look unneeded.
    for (int i = 0; i < pack->rowCount(); i++) {
        const ComponentPtr component = pack->getComponent(static_cast<size_t>(i));
        if (!component || (component->isEnabled() && !component->getVersionFile()) || component->getProblemSeverity() == ProblemSeverity::Error)
            return false;
    }
    const auto profile = pack->getProfile();
    if (!profile || !profile->getMainJar() || !profile->getMinecraftAssets() || profile->getProblemSeverity() == ProblemSeverity::Error)
        return false;

    home.majors = profile->getCompatibleJavaMajors();
    const QString root = dataRoot();
    for (const GameFiles::Wanted& wanted : LibrariesTask::wantedFiles(instance)) {
        // Without an address and a checksum it could not be told from something else, or come back.
        const QString path = below(root, wanted.path);
        if (wanted.url.isEmpty() || wanted.sha1.isEmpty() || !path.startsWith(QLatin1String("libraries/")))
            continue;
        Need need;
        need.path = path;
        need.name = wanted.kind == GameFiles::Kind::Game ? wanted.name : QString();
        need.sha1 = wanted.sha1;
        need.url = wanted.url;
        need.size = std::max<qint64>(0, wanted.size);
        home.needs.append(need);
    }
    const auto assets = profile->getMinecraftAssets();
    if (assets->known && !assets->sha1.isEmpty() && !assets->url.isEmpty()) {
        Need need;
        need.kind = Need::Kind::Assets;
        need.path = QStringLiteral("assets/indexes/%1.json").arg(assets->id);
        need.name = tr("Sounds and languages of Minecraft %1").arg(profile->getMinecraftVersion());
        need.sha1 = assets->sha1;
        need.url = assets->url;
        home.needs.append(need);
    }
    return true;
}

void Housekeeper::judge()
{
    QHash<QString, QString> stamps;
    QSet<QString> here;
    for (const Place& place : m_look.places) {
        stamps.insert(place.root, place.stamp);
        here.insert(place.root);
    }
    m_ledger.settle(stamps);
    m_ledger.sawJava(m_look.java);
    m_away = m_ledger.away(here);
    m_why = m_look.why;
    if (m_why.isEmpty())
        m_ledger.looked(QDate::currentDate().toJulianDay(), m_look.chosen);
    m_lookedAt = QDateTime::currentMSecsSinceEpoch();
    save();
    tidy();
}

DiskPress::Places Housekeeper::everything(InstanceList* instances)
{
    DiskPress::Places places;
    const QDir data(APPLICATION->dataRoot());
    QSet<QString> stores{ QDir::cleanPath(data.absoluteFilePath(QStringLiteral("cache/content"))) };
    for (int i = 0; instances && i < instances->count(); i++) {
        auto* instance = dynamic_cast<MinecraftInstance*>(instances->at(i));
        if (!instance)
            continue;
        places.homes.append({ QDir::cleanPath(instance->instanceRoot()), QDir::cleanPath(instance->worldDir()) });
        // Instances on another drive share the mods there.
        if (const QString store = ContentCache::folderFor(instance->instanceRoot()); !store.isEmpty())
            stores.insert(QDir::cleanPath(store));
    }
    places.stores = stores.values();
    for (const QString& folder : { QStringLiteral("libraries"), QStringLiteral("assets"), QStringLiteral("meta"), APPLICATION->javaPath() })
        places.game.append(QDir::cleanPath(data.absoluteFilePath(folder)));
    places.notes = data.absoluteFilePath(QStringLiteral("portal/packed-files"));
    return places;
}

// ---- What goes

void Housekeeper::tidy()
{
    const QList<GameLedger::Thing> due = m_why.isEmpty() ? m_ledger.due() : QList<GameLedger::Thing>();
    QStringList instances;
    for (const Place& place : std::as_const(m_look.places))
        instances.append(place.root);
    const QPointer<Housekeeper> self(this);
    (void)QtConcurrent::run(&m_pool, [self, due, instances, root = dataRoot(), gate = m_gate, shrinks = APPLICATION->settings()->get("ShrinkOldBackups").toBool(),
                                        packs = APPLICATION->settings()->get("KeepFilesSmall").toBool(), places = everything(m_instances)] {
        Result result;
        for (const QString& instance : instances) {
            if (gate->closed())
                break;
            const auto settled = PortalSettings::settleBackups(instance, QDateTime::currentMSecsSinceEpoch());
            if (settled.named > 0)
                qInfo() << "Housekeeping named" << settled.named << "complete world backups in" << instance;
            result.backups.files += settled.removed;
            result.backups.bytes += settled.bytes;
        }
        if (result.backups.files > 0)
            result.names.append(Housekeeper::tr("world backups that were cut off"));
        const QDir cache(root + QLatin1String("/cache"));
        for (const QFileInfo& part : cache.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString name = part.fileName();
            // The shared mods are no cache at all, and the maps and their colours look after themselves.
            if (name == QLatin1String("content") || name == QLatin1String("world-maps") || name == QLatin1String("block-colours"))
                continue;
            const bool pictures = name == QLatin1String("discover-images");
            // Discover's pages as they were last are what it opens with when there is no internet, for however long that is.
            // They are small and have a limit of their own, where the ones opened longest ago go first.
            const QStringList keep = name == QLatin1String("discover") ? QStringList{ QStringLiteral("front"), QStringLiteral("store-"), QStringLiteral("projects"), QStringLiteral("answers") }
                                                                       : QStringList();
            result.downloads += trim(part.filePath(), pictures ? PICTURE_DAYS : CACHE_DAYS, pictures ? PICTURES_MOST : 0, *gate, keep);
        }
        for (const GameLedger::Thing& thing : due) {
            Outcome outcome = Outcome::NotOurs;
            switch (thing.kind) {
                case GameLedger::Thing::Kind::File: outcome = removeFile(root, thing, *gate, result.games); break;
                case GameLedger::Thing::Kind::Assets: outcome = removeAssets(root, thing, *gate, result.games); break;
                case GameLedger::Thing::Kind::Java: outcome = removeJava(root, thing, *gate, result.games); break;
            }
            if (outcome == Outcome::Stopped)
                break;
            if (outcome == Outcome::Removed && !thing.name.isEmpty())
                result.names.append(thing.name);
            // Not what was fetched any more, so it is not Portal's to judge.
            if (outcome != Outcome::Stuck)
                result.gone.append(thing.path);
        }
        // Last, because it takes the longest. The gate closes for a game, and then the zip it is at stays as it is.
        WorldShrink::Watch watch;
        watch.stop = [&gate] { return gate->closed(); };
        int shrunk = 0;
        for (const QString& instance : instances) {
            if (!shrinks || gate->closed())
                break;
            const auto run = WorldShrink::shrinkAll(instance, watch);
            shrunk += run.count;
            result.backups.files += run.count;
            result.backups.bytes += run.saved;
        }
        if (shrunk > 0)
            result.names.append(Housekeeper::tr("older world backups, which were shrunk"));
        for (int kind = 0; packs && kind < DiskPress::KINDS && !gate->closed(); kind++) {
            const auto run = DiskPress::press(places, static_cast<DiskPress::Kind>(kind), { gate->flag(), {}, false });
            result.smaller.files += run.count;
            result.smaller.bytes += run.saved;
        }
        if (result.smaller.files > 0)
            result.names.append(Housekeeper::tr("room your files no longer take"));
        QMetaObject::invokeMethod(
            qApp,
            [self, result] {
                if (self)
                    self->done(result);
            },
            Qt::QueuedConnection);
    });
}

void Housekeeper::done(const Result& result)
{
    m_running = false;
    for (const QString& path : result.gone)
        m_ledger.gone(path);
    const qint64 bytes = result.downloads.bytes + result.games.bytes + result.backups.bytes + result.smaller.bytes;
    if (bytes > 0) {
        const qint64 at = QDateTime::currentMSecsSinceEpoch();
        QVariantMap entry{ { "at", static_cast<double>(at) },
                           { "bytes", static_cast<double>(bytes) },
                           { "downloads", static_cast<double>(result.downloads.bytes) },
                           { "names", result.names } };
        // What was done on one day is one line.
        if (!m_history.isEmpty()) {
            const QVariantMap last = m_history.first().toMap();
            if (QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(last.value("at").toDouble())).date() == QDate::currentDate()) {
                entry["bytes"] = last.value("bytes").toDouble() + static_cast<double>(bytes);
                entry["downloads"] = last.value("downloads").toDouble() + static_cast<double>(result.downloads.bytes);
                entry["names"] = last.value("names").toStringList() + result.names;
                m_history.removeFirst();
            }
        }
        m_history.prepend(entry);
        while (m_history.size() > HISTORY)
            m_history.removeLast();
        qInfo().noquote() << QStringLiteral("Housekeeping freed %1 bytes: %2 old downloads, %3 game files (%4)")
                                 .arg(bytes)
                                 .arg(result.downloads.files)
                                 .arg(result.games.files)
                                 .arg(result.names.join(QStringLiteral(", ")));
        if (result.games.bytes >= WORTH_SAYING) {
            Notices::Notice notice;
            notice.key = QStringLiteral("housekeeping");
            notice.stamp = QString::number(at);
            notice.act = Notices::Act::See;
            notice.weight = Notices::Weight::Quiet;
            notice.icon = QStringLiteral("brush-cleaning");
            notice.title = tr("Portal tidied up");
            notice.detail = tr("%1 of game files that no instance had used for two weeks are gone. They come back when something needs them.")
                                .arg(WorldSpace::sizeWord(result.games.bytes));
            notice.button = tr("See what");
            notice.page = QStringLiteral("settings");
            notice.args = { { "section", "storage" } };
            notice.until = at + 7LL * 24 * 60 * 60 * 1000;
            Portal::NoticeCentre::tell(notice);
        }
        emit cleaned();
    }
    save();
    m_timer.start(m_gate && m_gate->closed() ? LATER_MS : AGAIN_MS);
    emit changed();
}

// ---- What it remembers

void Housekeeper::load()
{
    if (m_loaded)
        return;
    m_loaded = true;
    const auto data = m_file.read();
    if (!data)
        return;
    const QJsonObject json = QJsonDocument::fromJson(*data).object();
    // Nothing is lost with a damaged one: the days start again.
    if (!m_ledger.fromJson(json.value("games").toObject()))
        m_file.damaged();
    m_history = json.value("history").toArray().toVariantList();
    m_lookedAt = static_cast<qint64>(json.value("looked").toDouble());
}

void Housekeeper::save()
{
    if (!m_loaded)
        return;
    const bool free = m_file.ready([this](const QByteArray& data) {
        const QJsonObject json = QJsonDocument::fromJson(data).object();
        GameLedger other;
        if (!other.fromJson(json.value("games").toObject()))
            return false;
        // It could not be read before, so what was worked out since starts from nothing. The one with the days in it stays.
        m_ledger = other;
        m_history = json.value("history").toArray().toVariantList();
        return true;
    });
    const QJsonObject json{ { "games", m_ledger.toJson() },
                            { "history", QJsonArray::fromVariantList(m_history) },
                            { "looked", static_cast<double>(m_lookedAt) } };
    if (!free || !m_file.write(QJsonDocument(json).toJson(QJsonDocument::Compact)).isEmpty())
        m_save.start(60 * 1000);
}

QVariantMap Housekeeper::about() const
{
    QVariantList next;
    double bytes = 0;
    for (const GameLedger::Thing& thing : m_ledger.waiting()) {
        bytes += static_cast<double>(thing.size);
        if (!thing.name.isEmpty())
            next.append(QVariantMap{ { "name", thing.name }, { "days", QuietDays - thing.quiet }, { "bytes", static_cast<double>(thing.size) } });
    }
    return { { "on", on() },
             { "running", m_running },
             { "offline", m_waits },
             { "lookedAt", static_cast<double>(m_lookedAt) },
             { "history", m_history },
             { "next", next },
             { "nextBytes", bytes },
             { "why", m_why },
             { "away", m_away } };
}

}  // namespace Care
