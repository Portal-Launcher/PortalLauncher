// SPDX-License-Identifier: GPL-3.0-only
#include "HomeRecorder.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QtConcurrentRun>

#include <algorithm>
#include <utility>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/RuntimeLaunch.h"
#include "settings/SettingsObject.h"

namespace Portal::Home {

namespace {

// Someone who turned game time off asked not to be tracked.
bool tracked(BaseInstance* instance)
{
    return instance->settings()->get("RecordGameTime").toBool();
}

RuntimeLaunch* runtimeOf(BaseInstance* instance)
{
    auto* minecraft = qobject_cast<MinecraftInstance*>(instance);
    return minecraft ? minecraft->runtimeLaunch().get() : nullptr;
}

// Started ahead of Play and waiting at its window: nobody is playing yet.
bool held(BaseInstance* instance)
{
    const RuntimeLaunch* runtime = runtimeOf(instance);
    return runtime && runtime->gateHeld();
}

// What the game is played on: the Minecraft version and the loader.
std::pair<QString, QString> playedOn(BaseInstance* instance)
{
    auto* minecraft = qobject_cast<MinecraftInstance*>(instance);
    const PackProfile* profile = minecraft ? minecraft->getPackProfile() : nullptr;
    if (!profile)
        return {};
    static const QList<QPair<QString, QString>> loaders{ { QStringLiteral("net.neoforged"), QStringLiteral("neoforge") },
                                                         { QStringLiteral("net.minecraftforge"), QStringLiteral("forge") },
                                                         { QStringLiteral("net.fabricmc.fabric-loader"), QStringLiteral("fabric") },
                                                         { QStringLiteral("org.quiltmc.quilt-loader"), QStringLiteral("quilt") } };
    const auto loader = std::find_if(loaders.cbegin(), loaders.cend(), [profile](const auto& one) { return !profile->getComponentVersion(one.first).isEmpty(); });
    return { profile->getComponentVersion(QStringLiteral("net.minecraft")), loader != loaders.cend() ? loader->second : QString() };
}

}  // namespace

QPointer<SessionRecorder> SessionRecorder::s_instance;

SessionRecorder* SessionRecorder::ensure()
{
    if (s_instance)
        return s_instance;
    auto* made = new SessionRecorder(QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("portal-sessions.json")), qApp);
    s_instance = made;

    InstanceList* list = APPLICATION->instances();
    // Instances can be added, and rebuilt under the same id, at any time.
    const auto watchAll = [made, list] {
        for (int i = 0; i < list->count(); i++)
            made->watch(list->at(i));
    };
    connect(list, &QAbstractItemModel::rowsInserted, made, watchAll);
    connect(list, &QAbstractItemModel::modelReset, made, watchAll);
    watchAll();

    const Finder find = [there = QPointer<InstanceList>(list)](const QString& id) -> BaseInstance* { return there ? there->getInstanceById(id) : nullptr; };
    if (list->isLoaded())
        made->recover(find);
    else
        connect(list, &InstanceList::loaded, made, [made, find] { made->recover(find); }, Qt::SingleShotConnection);
    connect(qApp, &QCoreApplication::aboutToQuit, made, &SessionRecorder::closing);
    return made;
}

SessionRecorder::SessionRecorder(const QString& path, QObject* parent)
    : QObject(parent), m_log(path), m_marks(QFileInfo(path).dir().filePath(QStringLiteral("portal-sessions-open.json")))
{
    m_steady.start();
    m_clock = [this] { return SessionTracker::Moment{ QDateTime::currentMSecsSinceEpoch(), m_steady.elapsed() }; };
    m_writer.setMaxThreadCount(1);
    m_looks.setInterval(SessionTracker::lookEveryMs);
    connect(&m_looks, &QTimer::timeout, this, &SessionRecorder::look);

    if (!m_log.load())
        qWarning() << "The play history could not be read" << (m_log.blocked() ? QStringLiteral("just now") : QStringLiteral("and was set aside: ") + m_log.setAsidePath());
    if (const auto left = m_marks.read()) {
        if (!takeMarks(*left))
            m_marks.damaged();
    }
    rest();
}

void SessionRecorder::watch(BaseInstance* instance)
{
    connect(instance, &BaseInstance::minecraftRunningChanged, this, &SessionRecorder::gameChanged, Qt::UniqueConnection);
    connect(instance, &BaseInstance::asideChanged, this, &SessionRecorder::asideChanged, Qt::UniqueConnection);
}

void SessionRecorder::recover(const Finder& find)
{
    m_find = find;
    if (m_waiting.isEmpty())
        return;
    settleWaiting();
    mark();
    rest();
    emit recorded();
}

void SessionRecorder::closing()
{
    look();
    m_writer.waitForDone();
}

void SessionRecorder::rest()
{
    const bool needed = !m_playing.isEmpty() || !m_waiting.isEmpty() || m_log.blocked() || m_marks.state() == KeptFile::State::Unreadable;
    if (!needed)
        m_looks.stop();
    else if (!m_looks.isActive())
        m_looks.start();
}

// A game that was already up before this existed is not counted: its start is not known.
void SessionRecorder::gameChanged(bool up)
{
    auto* instance = qobject_cast<BaseInstance*>(sender());
    if (!instance)
        return;
    const QString id = instance->id();
    if (up) {
        begin(instance);
        if (RuntimeLaunch* runtime = runtimeOf(instance); runtime && runtime->warm()) {
            // It is played from when its window is let go.
            connect(runtime, &RuntimeLaunch::windowReleased, this, [this, id] {
                if (BaseInstance* playing = m_playing.value(id))
                    begin(playing);
            });
        }
        return;
    }
    auto last = m_tracker.ended(id, m_clock());
    m_playing.remove(id);
    instance->playingSince({});
    if (last && !held(instance)) {
        // How it ended, the way the play statistics say it.
        const BaseInstance::Exit how = instance->lastExit();
        if (how.known)
            last->session.ended = how.stoppedByLauncher ? QStringLiteral("killed")
                                  : (how.crashExit || how.code != 0) ? QStringLiteral("crashed")
                                                                       : QStringLiteral("closed");
        settle(*last, instance);
        emit recorded();
    }
    mark();
    rest();
}

// Nobody plays a game that stands still: what was played ends here, and another stretch begins once it goes on.
void SessionRecorder::asideChanged(bool aside)
{
    auto* instance = qobject_cast<BaseInstance*>(sender());
    if (!instance || !m_playing.contains(instance->id()))
        return;
    if (!aside) {
        begin(instance);
        return;
    }
    const auto last = m_tracker.ended(instance->id(), m_clock());
    instance->playingSince({});
    if (last) {
        settle(*last, instance);
        emit recorded();
    }
    mark();
}

void SessionRecorder::begin(BaseInstance* instance)
{
    const auto [mc, loader] = playedOn(instance);
    m_tracker.started(instance->id(), m_clock(), mc, loader);
    m_playing.insert(instance->id(), instance);
    show(instance->id());
    rest();
}

void SessionRecorder::show(const QString& id)
{
    BaseInstance* instance = m_playing.value(id);
    const auto open = m_tracker.at(id);
    if (!instance || !open)
        return;
    if (tracked(instance) && !held(instance))
        instance->playingSince(QDateTime::fromMSecsSinceEpoch(open->session.start), open->before);
    else
        instance->playingSince({});
}

void SessionRecorder::look()
{
    bool changed = false;
    const SessionTracker::Moment now = m_clock();
    for (const QString& id : m_tracker.running()) {
        BaseInstance* instance = m_playing.value(id);
        if (!instance) {
            // Taken away with its game up. There is nothing left to count for.
            (void)m_tracker.ended(id, now);
            m_playing.remove(id);
            continue;
        }
        const auto over = m_tracker.looked(id, now);
        // First, so that nothing sees the stretch in the total and still under way.
        show(id);
        if (over && !held(instance)) {
            settle(*over, instance);
            changed = true;
        }
    }
    if (m_log.blocked() && m_log.tryAgain())
        changed = true;
    const qsizetype waiting = m_waiting.size();
    settleWaiting();
    changed |= m_waiting.size() != waiting;
    mark();
    rest();
    if (changed)
        emit recorded();
}

void SessionRecorder::settle(Stretch stretch, BaseInstance* instance)
{
    const Session& session = stretch.session;
    // The history is written after the total, so a session that is in it was counted.
    if (instance && !stretch.counted && !m_log.contains(session)) {
        if (!tracked(instance))
            return;
        instance->addTimePlayed(session.start, session.seconds, stretch.before + session.seconds);
    }
    stretch.counted = true;
    if (!m_log.append(session, m_clock().wall))
        m_waiting.append(stretch);
}

void SessionRecorder::settleWaiting()
{
    const QList<Stretch> waiting = std::exchange(m_waiting, {});
    for (const Stretch& stretch : waiting) {
        BaseInstance* instance = m_find && !stretch.counted ? m_find(stretch.session.instanceId) : nullptr;
        // Not before the instances are there, and not on top of settings that could not be read.
        if (!stretch.counted && (!m_find || (instance && !instance->settings()->isRead())))
            m_waiting.append(stretch);
        else
            settle(stretch, instance);
    }
}

bool SessionRecorder::takeMarks(const QByteArray& data)
{
    const auto left = stretchesOf(data);
    if (!left)
        return false;
    m_waiting.append(*left);
    m_marked = data;
    return true;
}

void SessionRecorder::mark()
{
    // Marks of the last run that could not be read before are read first, and never written over.
    if (m_marked.isNull() && !m_marks.ready([this](const QByteArray& data) { return takeMarks(data); }))
        return;
    QList<Stretch> open = m_waiting;
    for (const QString& id : m_tracker.running()) {
        const auto stretch = m_tracker.at(id);
        BaseInstance* instance = m_playing.value(id);
        if (stretch && stretch->session.seconds > 0 && instance && tracked(instance) && !held(instance))
            open.append(*stretch);
    }
    const QByteArray data = marksOf(open);
    if (data == m_marked || (m_marked.isNull() && open.isEmpty()))
        return;
    m_marked = data;
    m_marks.written();
    (void)QtConcurrent::run(&m_writer, [path = m_marks.path(), data] {
        const QString why = KeptFile::save(path, data);
        if (!why.isEmpty())
            qWarning().noquote() << "How far the game is could not be written to" << path << ":" << why;
    });
}

}  // namespace Portal::Home
