// SPDX-License-Identifier: GPL-3.0-only
#include "CrashJava.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <cmath>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "CrashWatch.h"
#include "FileSystem.h"
#include "InstanceSettings.h"
#include "InstanceHealth.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "NoticesBackend.h"
#include "SettingsJavaGet.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellStore.h"
#include "SysInfo.h"
#include "java/JavaCare.h"
#include "java/download/ArchiveDownloadTask.h"
#include "java/download/ManifestDownloadTask.h"
#include "meta/Index.h"
#include "meta/Version.h"
#include "meta/VersionList.h"
#include "minecraft/LaunchProfile.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/VersionFile.h"
#include "settings/SettingsObject.h"
#if defined(Q_OS_MACOS)
#include "java/download/SymlinkTask.h"
#include "tasks/SequentialTask.h"
#endif

namespace Portal {

namespace {

// The bell's name for it, before the instance's id.
const QString BUGGY = QStringLiteral("java.bug.");

QString labelOf(int major)
{
    return CrashJava::tr("Java %1").arg(major);
}

QString idOf(int major)
{
    return QStringLiteral("java%1").arg(major);
}

// The launcher's Java folder: "java" in the data folder unless Settings says elsewhere.
QString javaRoot()
{
    return QDir(APPLICATION->dataRoot()).filePath(APPLICATION->javaPath());
}

// One of the early Java 25 builds is no answer to a request for Java 25.
bool hasBug(const QString& program)
{
    const JavaCare::Release release = JavaCare::releaseIn(JavaCare::homeOf(program));
    return JavaCare::hasHeapBug(release.version, release.vendor);
}

}  // namespace

CrashJava::CrashJava(QObject* parent) : QObject(parent)
{
    // Stopped while the network and the launcher are still whole, not when the application object goes.
    connect(qApp, &QCoreApplication::aboutToQuit, this, &CrashJava::stopAll);
}

CrashJava::~CrashJava() = default;

void CrashJava::stopAll()
{
    // A download cut off by the launcher closing waits beside the Java folder for the next try. Its place is only
    // tidied when half a folder lies there: a Java that works may be in it, the one this download is to replace.
    for (Fetch& fetch : m_fetches) {
        if (fetch.state == QLatin1String("downloading") && fetch.task && fetch.task->isRunning()) {
            fetch.task->disconnect(this);
            fetch.task->abort();
            if (!fetch.target.isEmpty() && leftover(fetch.target))
                FS::deletePath(fetch.target);
        }
        fetch.task.reset();
        fetch.state.clear();
        fetch.waiting.clear();
    }
}

CrashJava* CrashJava::instance()
{
    static QPointer<CrashJava> one;
    if (!one)
        one = new CrashJava(QCoreApplication::instance());
    return one;
}

QStringList CrashJava::sources()
{
    return JavaCare::sources();
}

QString CrashJava::safeFolder(const QString& name)
{
    return JavaCare::safeFolder(name);
}

QString CrashJava::programIn(const QString& folder)
{
    return JavaCare::programIn(folder);
}

bool CrashJava::leftover(const QString& folder)
{
    return QFileInfo(folder).isDir() && programIn(folder).isEmpty();
}

QString CrashJava::tokenOf(bool automatic, bool overridden, const QString& path)
{
    return QStringLiteral("%1|%2|%3").arg(automatic ? 1 : 0).arg(overridden ? 1 : 0).arg(path);
}

CrashJava::Saved CrashJava::readToken(const QString& token)
{
    Saved out;
    const QStringList parts = token.split(QLatin1Char('|'));
    if (parts.size() < 3)
        return out;
    out.automatic = parts.at(0) == QLatin1String("1");
    out.overridden = parts.at(1) == QLatin1String("1");
    // A path may hold the separator itself.
    out.path = parts.mid(2).join(QLatin1Char('|'));
    out.valid = true;
    return out;
}

QVariantMap CrashJava::view(int major, const QString& instanceId) const
{
    const auto it = m_fetches.constFind(major);
    if (it == m_fetches.constEnd())
        return {};
    const Fetch& fetch = it.value();
    const bool in = std::any_of(fetch.waiting.cbegin(), fetch.waiting.cend(), [&instanceId](const Waiter& w) { return w.instanceId == instanceId; });
    if (!in)
        return {};
    return QVariantMap{ { "state", fetch.state },
                        { "major", major },
                        { "step", fetch.step },
                        { "unpacking", fetch.unpacking },
                        { "progress", fetch.progress },
                        { "build", fetch.build },
                        { "error", fetch.error },
                        { "waiting", static_cast<int>(fetch.waiting.size()) } };
}

void CrashJava::get(int major, InstanceItem* item, const QString& identity)
{
    if (major <= 0 || !item)
        return;
    Fetch& fetch = m_fetches[major];
    fetch.major = major;
    const QString id = item->instanceId();
    auto mine = std::find_if(fetch.waiting.begin(), fetch.waiting.end(), [&id](const Waiter& w) { return w.instanceId == id; });
    if (mine == fetch.waiting.end())
        fetch.waiting.append({ item, id, identity });
    else
        mine->identity = identity;

    // Already on its way: this instance only joins it.
    if (fetch.state == QLatin1String("listing") || fetch.state == QLatin1String("downloading")) {
        emit changed(major);
        return;
    }

    // One may have arrived since the row was drawn (from Settings, or for another instance).
    const QVariantMap here = InstanceHealth::javaIn(javaRoot(), major);
    if (!here.isEmpty() && !hasBug(here.value(QStringLiteral("path")).toString())) {
        fetch.build = here.value(QStringLiteral("folder")).toString();
        apply(fetch, here.value(QStringLiteral("path")).toString());
        return;
    }

    fetch.error.clear();
    fetch.build.clear();
    fetch.meta.reset();
    fetch.source = 0;
    fetch.passedOverBuggy = false;
    fetch.progress = -1;
    fetch.state = QStringLiteral("listing");
    fetch.step = tr("Finding %1").arg(labelOf(major));
    showJob(fetch);
    emit changed(major);
    ask(major);
}

void CrashJava::cancel(int major, const QString& instanceId)
{
    auto it = m_fetches.find(major);
    if (it == m_fetches.end())
        return;
    Fetch& fetch = it.value();
    fetch.waiting.erase(std::remove_if(fetch.waiting.begin(), fetch.waiting.end(), [&instanceId](const Waiter& w) {
                            return instanceId.isEmpty() || w.instanceId == instanceId;
                        }),
                        fetch.waiting.end());
    if (!fetch.waiting.isEmpty()) {
        emit changed(major);
        return;
    }
    // Nobody waits on it any more.
    fetch.run++;
    if (fetch.state == QLatin1String("downloading") && fetch.task && fetch.task->isRunning()) {
        // finish() is reached through `aborted` and tidies the folder.
        fetch.task->abort();
        return;
    }
    if (Activity* activity = Activity::current(); activity && !fetch.job.isEmpty())
        activity->drop(fetch.job);
    fetch.job.clear();
    fetch.task.reset();
    fetch.state.clear();
    fetch.error.clear();
    emit changed(major);
}

void CrashJava::showJob(Fetch& fetch)
{
    Activity* activity = Activity::current();
    if (!activity)
        return;
    const int major = fetch.major;
    if (fetch.job.isEmpty()) {
        QPointer<CrashJava> self(this);
        Activity::Hooks hooks;
        // From the activity list it stops for everyone, the way any job there stops.
        hooks.cancel = [self, major] {
            if (self)
                self->cancel(major, QString());
        };
        hooks.retry = [self, major] {
            if (!self)
                return;
            const auto it = self->m_fetches.constFind(major);
            if (it == self->m_fetches.constEnd() || it->waiting.isEmpty())
                return;
            const Waiter first = it->waiting.first();
            self->get(major, first.item, first.identity);
        };
        const QString instanceId = fetch.waiting.isEmpty() ? QString() : fetch.waiting.first().instanceId;
        fetch.job = activity->add(QStringLiteral("java"), tr("Downloading %1").arg(labelOf(major)), instanceId, std::move(hooks));
    } else {
        activity->setState(fetch.job, QStringLiteral("running"));
    }
    activity->setDetail(fetch.job, fetch.step);
    activity->setProgress(fetch.job, fetch.progress);
}

void CrashJava::ask(int major)
{
    Fetch& fetch = m_fetches[major];
    const QStringList uids = sources();
    if (fetch.source >= uids.size()) {
        fail(major, nonePublished(fetch));
        return;
    }
    const Meta::VersionList::Ptr list = APPLICATION->metadataIndex()->get(uids.at(fetch.source));
    const int run = ++fetch.run;
    fetch.task = list->getLoadTask();
    if (!fetch.task) {
        listArrived(major, run);
        return;
    }
    connect(fetch.task.get(), &Task::finished, this, [this, major, run] { listArrived(major, run); });
    if (!fetch.task->isRunning())
        fetch.task->start();
}

void CrashJava::listArrived(int major, int run)
{
    auto it = m_fetches.find(major);
    if (it == m_fetches.end() || it->run != run || it->state != QLatin1String("listing"))
        return;
    Fetch& fetch = it.value();
    const QString uid = sources().at(fetch.source);
    const Meta::VersionList::Ptr list = APPLICATION->metadataIndex()->get(uid);
    // The list could not be fetched and there is none on disk from before: the second list is on the same
    // server, so asking it would only make the person wait through the same retries again.
    const bool unreachable = fetch.task && fetch.task->isFinished() && !fetch.task->wasSuccessful();
    if (list->versions().isEmpty() && unreachable) {
        fail(major, tr("Portal could not reach the list of Java builds. Check the connection and try again."));
        return;
    }
    if (!list->hasVersion(idOf(major))) {
        fetch.source++;
        if (fetch.source >= sources().size()) {
            fail(major, list->versions().isEmpty() ? tr("Portal could not reach the list of Java builds. Check the connection and try again.")
                                                   : nonePublished(fetch));
            return;
        }
        ask(major);
        return;
    }
    const int next = ++fetch.run;
    fetch.task = APPLICATION->metadataIndex()->loadVersion(uid, idOf(major), Net::Mode::Online, false);
    if (!fetch.task) {
        buildArrived(major, next);
        return;
    }
    connect(fetch.task.get(), &Task::finished, this, [this, major, next] { buildArrived(major, next); });
    if (!fetch.task->isRunning())
        fetch.task->start();
}

QString CrashJava::wantedName(const Fetch& fetch) const
{
    for (const Waiter& waiter : fetch.waiting) {
        auto* inst = waiter.item ? dynamic_cast<MinecraftInstance*>(waiter.item->instance()) : nullptr;
        const auto profile = inst && inst->getPackProfile() ? inst->getPackProfile()->getProfile() : nullptr;
        if (profile && profile->getCompatibleJavaMajors().contains(fetch.major))
            return profile->getCompatibleJavaName();
    }
    return {};
}

QString CrashJava::nonePublished(const Fetch& fetch) const
{
    if (!fetch.passedOverBuggy)
        return tr("No one publishes %1 for this kind of PC.").arg(labelOf(fetch.major));
    // Only early Java 25 builds have it, and none of the lists carries Oracle's own, so the OpenJDK version that is
    // free of it is the one to name.
    return tr("Every %1 build on offer for this kind of PC is older than %2 and has a bug that can crash the game, so Portal did not "
              "download one. Install Java %2 or newer and choose it in this instance's Java settings.")
        .arg(labelOf(fetch.major), JavaCare::heapBugFixedIn(QString()));
}

void CrashJava::buildArrived(int major, int run)
{
    auto it = m_fetches.find(major);
    if (it == m_fetches.end() || it->run != run || it->state != QLatin1String("listing"))
        return;
    Fetch& fetch = it.value();
    const Meta::Version::Ptr version = APPLICATION->metadataIndex()->get(sources().at(fetch.source), idOf(major));
    Java::MetadataPtr best;
    if (version && version->data()) {
        const QString system = SysInfo::getSupportedJavaArchitecture();
        QList<Java::MetadataPtr> runtimes = version->data()->runtimes;
        // Mojang publishes more than one runtime of a version (a snapshot one beside the release); the one the
        // game version names is the one its own launcher would use. A build with the heap bug of early Java 25 is
        // never the answer: it may be the very one this fetch is to replace, and the next list may have a fixed one.
        const QString named = wantedName(fetch);
        if (!named.isEmpty()) {
            QList<Java::MetadataPtr> same;
            for (const Java::MetadataPtr& one : std::as_const(runtimes)) {
                if (one && one->m_name == named)
                    same.append(one);
            }
            best = JavaCare::newestGoodFor(same, system, &fetch.passedOverBuggy);
        }
        if (!best)
            best = JavaCare::newestGoodFor(runtimes, system, &fetch.passedOverBuggy);
    }
    if (!best) {
        const bool read = version && version->data();
        fetch.source++;
        if (fetch.source < sources().size()) {
            ask(major);
            return;
        }
        fail(major, read ? nonePublished(fetch)
                         : tr("Portal could not read the builds of %1. Check the connection and try again.").arg(labelOf(major)));
        return;
    }
    fetch.meta = best;
    fetch.build = best->version.toString();
    download(major);
}

void CrashJava::download(int major)
{
    Fetch& fetch = m_fetches[major];
    const QString folder = safeFolder(fetch.meta->m_name);
    if (folder.isEmpty()) {
        fail(major, tr("The build names a folder Portal will not unpack into."));
        return;
    }
    fetch.target = FS::PathCombine(javaRoot(), folder);
    // The same build is there already: it only has to be chosen.
    if (const QString program = programIn(fetch.target); !program.isEmpty() && !hasBug(program)) {
        apply(fetch, program);
        return;
    }
    // Half a folder from a download that was cut off would be mixed into the new one.
    if (leftover(fetch.target))
        FS::deletePath(fetch.target);

    switch (fetch.meta->downloadType) {
        case Java::DownloadType::Manifest:
            fetch.task = makeShared<Java::ManifestDownloadTask>(fetch.meta->url, fetch.target, fetch.meta->checksumType, fetch.meta->checksumHash);
            break;
        case Java::DownloadType::Archive:
            fetch.task = makeShared<Java::ArchiveDownloadTask>(fetch.meta->url, fetch.target, fetch.meta->checksumType, fetch.meta->checksumHash);
            break;
        case Java::DownloadType::Unknown:
            fail(major, tr("This build is packed in a way Portal does not know how to unpack."));
            return;
    }
#if defined(Q_OS_MACOS)
    // There the program lies inside a bundle, and is only found through the links made next to it (as AutoInstallJava does).
    auto install = makeShared<SequentialTask>(tr("Install Java"));
    install->addTask(fetch.task);
    install->addTask(makeShared<Java::SymlinkTask>(fetch.target));
    fetch.task = install;
#endif
    fetch.state = QStringLiteral("downloading");
    fetch.step = tr("Downloading");
    fetch.unpacking = false;
    fetch.progress = -1;
    showJob(fetch);
    emit changed(major);

    Task* task = fetch.task.get();
    connect(task, &Task::progress, this, [this, major](qint64 current, qint64 total) {
        auto it = m_fetches.find(major);
        if (it == m_fetches.end())
            return;
        const double now = total > 0 ? std::clamp(static_cast<double>(current) / static_cast<double>(total), 0.0, 1.0) : -1;
        // Half a percent is as fine as a bar can show; more would only redraw the row.
        if (now >= 0 && it->progress >= 0 && std::abs(now - it->progress) < 0.005)
            return;
        it->progress = now;
        if (Activity* activity = Activity::current(); activity && !it->job.isEmpty())
            activity->setProgress(it->job, now);
        emit changed(major);
    });
    // The task's own words are written for a log; the row only says which half it is in.
    connect(task, &Task::status, this, [this, major](const QString& status) {
        auto it = m_fetches.find(major);
        if (it == m_fetches.end())
            return;
        const QString step = status.contains(QLatin1String("xtract"), Qt::CaseInsensitive) ? tr("Unpacking") : tr("Downloading");
        if (step == it->step)
            return;
        it->step = step;
        it->unpacking = step == tr("Unpacking");
        it->progress = -1;
        if (Activity* activity = Activity::current(); activity && !it->job.isEmpty())
            activity->setDetail(it->job, step);
        emit changed(major);
    });
    connect(task, &Task::succeeded, this, [this, major] { finish(major, true, QString()); });
    connect(task, &Task::failed, this, [this, major](const QString& reason) { finish(major, false, reason.isEmpty() ? tr("it was stopped") : reason); });
    connect(task, &Task::aborted, this, [this, major] { finish(major, false, QString()); });
    QMetaObject::invokeMethod(task, &Task::start, Qt::QueuedConnection);
}

void CrashJava::finish(int major, bool ok, const QString& reason)
{
    auto it = m_fetches.find(major);
    if (it == m_fetches.end() || !it->task)
        return;
    Fetch& fetch = it.value();
    fetch.task->disconnect(this);
    fetch.task.reset();
    if (ok) {
        const QString program = programIn(fetch.target);
        if (!program.isEmpty()) {
            apply(fetch, program);
            return;
        }
        FS::deletePath(fetch.target);
        fail(major, tr("The download finished, but there was no Java program in it."));
        return;
    }
    if (reason.isEmpty()) {
        // Stopped on purpose.
        if (Activity* activity = Activity::current(); activity && !fetch.job.isEmpty())
            activity->drop(fetch.job);
        fetch.job.clear();
        fetch.state.clear();
        fetch.waiting.clear();
        emit changed(major);
        return;
    }
    qWarning() << "Java" << major << "for a crashed instance did not download:" << reason;
    // The same version from someone else, whose files are kept elsewhere.
    if (fetch.source + 1 < sources().size()) {
        fetch.source++;
        fetch.state = QStringLiteral("listing");
        fetch.step = tr("Finding %1 elsewhere").arg(labelOf(major));
        fetch.progress = -1;
        showJob(fetch);
        emit changed(major);
        ask(major);
        return;
    }
    fail(major, tr("%1 did not download. Check the connection and try again.").arg(labelOf(major)));
}

void CrashJava::fail(int major, const QString& why)
{
    Fetch& fetch = m_fetches[major];
    fetch.task.reset();
    fetch.state = QStringLiteral("failed");
    fetch.error = why;
    fetch.progress = -1;
    if (Activity* activity = Activity::current(); activity && !fetch.job.isEmpty())
        activity->fail(fetch.job, why);
    emit changed(major);
}

void CrashJava::apply(Fetch& fetch, const QString& program)
{
    const QString path = QDir::fromNativeSeparators(program);
    QStringList names;
    QStringList undo;
    bool afterCrash = false;
    QList<QPair<QString, QString>> done;
    for (const Waiter& waiter : std::as_const(fetch.waiting)) {
        BaseInstance* inst = waiter.item ? waiter.item->instance() : APPLICATION->instances()->getInstanceById(waiter.instanceId);
        // Deleted while it waited.
        if (!inst)
            continue;
        SettingsObject* s = inst->settings();
        undo.append(waiter.instanceId + QLatin1Char('|') +
                    tokenOf(s->get(QStringLiteral("AutomaticJava")).toBool(), s->get(QStringLiteral("OverrideJavaLocation")).toBool(),
                            s->get(QStringLiteral("JavaPath")).toString()));
        // As the instance's own settings set a Java picked by hand (InstanceSettings::setJavaPath).
        const QVariant check = s->get(QStringLiteral("IgnoreJavaCompatibility"));
        s->set(QStringLiteral("AutomaticJava"), false);
        s->set(QStringLiteral("OverrideJavaLocation"), true);
        s->set(QStringLiteral("JavaPath"), path);
        s->set(QStringLiteral("IgnoreJavaCompatibility"), check);
        // The next game says whether that was what the crash was about.
        if (!waiter.identity.isEmpty())
            CrashWatch::get()->tried(waiter.instanceId, { QStringLiteral("getJava"), QStringLiteral("java:%1").arg(fetch.major), tr("Java %1").arg(fetch.major) });
        afterCrash = afterCrash || !waiter.identity.isEmpty();
        names.append(inst->name());
        done.append({ waiter.instanceId, path });
    }
    if (Activity* activity = Activity::current(); activity && !fetch.job.isEmpty())
        activity->succeed(fetch.job);
    fetch.job.clear();
    fetch.state = QStringLiteral("done");
    fetch.progress = 1;
    fetch.waiting.clear();
    const int major = fetch.major;
    emit changed(major);
    for (const auto& one : std::as_const(done))
        emit applied(one.first, one.second);
    if (names.isEmpty())
        return;

    App* app = App::current();
    if (!app)
        return;
    const QString key = QStringLiteral("crashjava.undo:%1").arg(++m_serial);
    m_undo.insert(key, undo);
    m_undoMajor.insert(key, major);
    connect(app, &App::toastActionTriggered, this, &CrashJava::undo, Qt::UniqueConnection);
    // What to do next comes first: a long instance name is what the message may cut.
    const QString who = names.size() == 1 ? tr("%1 uses it now.").arg(names.first())
                                          : tr("%1 and %2 use it now.").arg(names.mid(0, names.size() - 1).join(QStringLiteral(", ")), names.last());
    app->toastAction(QStringLiteral("success"), tr("%1 is ready").arg(labelOf(major)),
                     afterCrash ? tr("Start the game to see if that fixed it.") + QLatin1Char(' ') + who : who, tr("Undo"),
                     key);
}

QString CrashJava::buggyVersion(BaseInstance* instance)
{
    if (!instance)
        return {};
    SettingsObject* s = instance->settings();
    // Another collector was asked for by hand, and the bug is in G1.
    if (JavaCare::avoidsG1(s->get(QStringLiteral("JvmArgs")).toString()))
        return {};
    const QString program = FS::ResolveExecutable(s->get(QStringLiteral("JavaPath")).toString());
    if (program.isEmpty())
        return {};
    // The next start replaces one of the launcher's own by itself (AutoInstallJava).
    if (!JavaCare::managedFolder(program, javaRoot()).isEmpty() && APPLICATION->settings()->get(QStringLiteral("AutomaticJavaDownload")).toBool())
        return {};
    JavaCare::Release release = JavaCare::releaseIn(JavaCare::homeOf(QFileInfo(program).canonicalFilePath()));
    if (!release.valid()) {
        // A stand-in on the path has no such file beside it; the last start wrote down what it found.
        release.version = JavaVersion(s->get(QStringLiteral("JavaVersion")).toString());
        release.vendor = s->get(QStringLiteral("JavaVendor")).toString();
    }
    return JavaCare::hasHeapBug(release.version, release.vendor) ? release.version.toString() : QString();
}

void CrashJava::warnOnce(InstanceItem* item)
{
    App* app = App::current();
    const QString version = item ? buggyVersion(item->instance()) : QString();
    if (version.isEmpty() || !app || !item->library())
        return;
    const QString path = item->instance()->settings()->get(QStringLiteral("JavaPath")).toString();
    const QString said = QStringLiteral("javaBugSaid:") + path;
    if (item->library()->store()->value(said).toString() == version)
        return;
    item->library()->store()->setValue(said, version);
    // The game is just starting, so the bell says it when it is over.
    Notices::Notice n;
    n.key = BUGGY + item->instanceId();
    n.stamp = version;
    n.act = Notices::Act::Fix;
    n.weight = Notices::Weight::Now;
    n.icon = QStringLiteral("coffee");
    n.title = tr("Java %1 can crash the game").arg(version);
    n.detail = tr("It has a bug in how it clears memory. A newer Java 25 fixes it.");
    n.button = tr("Get the fixed one");
    n.action = QStringLiteral("java.replace");
    m_offers.insert(n.key, item);
    connect(NoticeCentre::get(), &NoticeCentre::acted, this, &CrashJava::replace, Qt::UniqueConnection);
    NoticeCentre::tell(n);
}

void CrashJava::replace(const QString& action, const QString& key)
{
    if (action != QLatin1String("java.replace"))
        return;
    if (const QPointer<InstanceItem> item = m_offers.take(key)) {
        get(25, item, QString());
        NoticeCentre::settle(key);
    } else if (App* app = App::current()) {
        // From an earlier run of Portal: the instance's settings have the same way out.
        emit app->navigateRequested(QStringLiteral("instance"), QVariantMap{ { "id", key.mid(BUGGY.size()) }, { "tab", QStringLiteral("settings") } });
    }
}

void CrashJava::undo(const QString& key)
{
    const auto it = m_undo.constFind(key);
    if (it == m_undo.constEnd())
        return;
    const QStringList entries = it.value();
    m_undo.remove(key);
    const int major = m_undoMajor.take(key);
    for (const QString& entry : entries) {
        const QString instanceId = entry.section(QLatin1Char('|'), 0, 0);
        const Saved saved = readToken(entry.section(QLatin1Char('|'), 1));
        BaseInstance* inst = APPLICATION->instances()->getInstanceById(instanceId);
        if (!inst || !saved.valid)
            continue;
        SettingsObject* s = inst->settings();
        s->set(QStringLiteral("AutomaticJava"), saved.automatic);
        s->set(QStringLiteral("OverrideJavaLocation"), saved.overridden);
        s->set(QStringLiteral("JavaPath"), saved.path);
        CrashWatch::get()->untried(instanceId, QStringLiteral("java:%1").arg(major));
        // The Java that came down stays in the Java folder: it is not in anyone's way there.
        emit applied(instanceId, saved.path);
    }
}

}  // namespace Portal
