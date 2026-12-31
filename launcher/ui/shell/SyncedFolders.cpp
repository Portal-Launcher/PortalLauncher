// SPDX-License-Identifier: GPL-3.0-only
#include "SyncedFolders.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrent>

#include <algorithm>
#include <utility>

#include "ActivityLedger.h"
#include "Application.h"
#include "InstanceList.h"
#include "Json.h"
#include "NoticesBackend.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellStore.h"
#include "minecraft/FolderSwap.h"
#include "onboarding/FirstRun.h"
#include "settings/InstanceDirList.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#include "store/CloudFolders.h"

#include "UiDriver.h"

namespace Portal {

namespace {

// A scripted run never opens a window of its own or moves anything.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

// Moving instances takes as long as it takes, so how it ended is a message only to somebody who is still there.
void said(qint64 asked, const QString& kind, const QString& title, const QString& detail)
{
    Notices::Notice n;
    n.key = QStringLiteral("folders.moved");
    n.act = Notices::Act::See;
    n.weight = Notices::Weight::Now;
    n.icon = kind == QLatin1String("warning") ? QStringLiteral("triangle-alert") : QStringLiteral("folder-open");
    n.title = title;
    n.detail = detail;
    NoticeCentre::outcome(asked, kind, n);
}

bool samePath(const QString& a, const QString& b)
{
    auto solid = [](const QString& path) {
        const QString canonical = QDir(path).canonicalPath();
        return canonical.isEmpty() ? QDir::cleanPath(QDir::fromNativeSeparators(path)) : canonical;
    };
#ifdef Q_OS_WIN
    return solid(a).compare(solid(b), Qt::CaseInsensitive) == 0;
#else
    return solid(a) == solid(b);
#endif
}

QString wordFor(FolderMove::Step step)
{
    switch (step) {
        case FolderMove::Step::Counting:
            return QStringLiteral("counting");
        case FolderMove::Step::Copying:
            return QStringLiteral("copying");
        case FolderMove::Step::Checking:
            return QStringLiteral("checking");
        case FolderMove::Step::Removing:
            return QStringLiteral("removing");
    }
    return {};
}

}  // namespace

SyncedFolders::SyncedFolders(App* app, Library* library, Store* store, QObject* parent)
    : QObject(parent), m_app(app), m_library(library), m_store(store)
{
    // Once the window has settled: this is worth saying, and not worth a slower start.
    QTimer::singleShot(4000, this, &SyncedFolders::pickUp);
}

SyncedFolders::~SyncedFolders()
{
    // What is copied so far stays, and the next start asks whether to go on.
    if (m_stop)
        m_stop->store(true);
}

SyncedFolders* SyncedFolders::of(QObject* window)
{
    return window ? window->findChild<SyncedFolders*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
}

QString SyncedFolders::shownFrom() const
{
    return QDir::toNativeSeparators(m_from);
}

QString SyncedFolders::shownTo() const
{
    return QDir::toNativeSeparators(m_to);
}

QString SyncedFolders::notes() const
{
    return APPLICATION->dataRoot();
}

QString SyncedFolders::okKey(const QString& path)
{
    return QStringLiteral("syncedFolderOk:") + QDir::cleanPath(QDir::fromNativeSeparators(path)).toLower();
}

void SyncedFolders::set(const QString& stage, const QString& error)
{
    m_stage = stage;
    m_error = error;
    emit changed();
}

// What an earlier run left comes first; a folder to ask about can wait for that.
void SyncedFolders::pickUp()
{
    if (scripted())
        return;
    const FolderMove::Journal was = FolderMove::journal(notes());
    if (was.stage == FolderMove::Journal::None) {
        look();
        return;
    }
    m_from = was.from;
    m_to = was.to;
    const QStringList dirs = APPLICATION->instances()->instanceDirs();
    const bool uses = std::any_of(dirs.begin(), dirs.end(), [this](const QString& dir) { return samePath(dir, m_to); });
    if (was.stage == FolderMove::Journal::Switched || (was.stage == FolderMove::Journal::Placed && uses)) {
        // The old folder is in the list again, or gone: there is nothing left to ask.
        const bool back = std::any_of(dirs.begin(), dirs.end(), [this](const QString& dir) { return samePath(dir, m_from); });
        if (!uses || back || !QFileInfo::exists(m_from)) {
            FolderMove::forget(notes());
            look();
            return;
        }
        FolderMove::write(notes(), { FolderMove::Journal::Switched, m_from, m_to });
        set(QStringLiteral("moved"));
    } else {
        set(QStringLiteral("interrupted"));
    }
    emit wanted();
}

void SyncedFolders::look()
{
    if (scripted() || !m_stage.isEmpty())
        return;
    // First-run setup has questions of its own.
    const QString seen = APPLICATION->settings()->getOrRegisterSetting(Onboarding::kSeenKey, QString())->get().toString();
    if (seen.isEmpty() || seen == QLatin1String(Onboarding::kStarted))
        return;
    QStringList dirs;
    for (const QString& dir : APPLICATION->instances()->instanceDirs()) {
        if (!m_store->value(okKey(dir)).toBool())
            dirs.append(dir);
    }
    if (dirs.isEmpty())
        return;
    QPointer<SyncedFolders> self(this);
    (void)QtConcurrent::run([self, dirs] {
        for (const QString& dir : dirs) {
            const QString service = CloudFolders::look(dir);
            if (service.isEmpty())
                continue;
            QMetaObject::invokeMethod(
                qApp,
                [self, dir, service] {
                    // In the middle of a game is no moment for it; the next start asks.
                    if (self && self->m_stage.isEmpty() && self->m_library->running().isEmpty())
                        self->offer(dir, service);
                },
                Qt::QueuedConnection);
            return;
        }
    });
}

void SyncedFolders::offer(const QString& path, const QString& service)
{
    // One that is being dealt with stays in front.
    if (!m_stage.isEmpty() && m_stage != QLatin1String("ask")) {
        emit wanted();
        return;
    }
    m_from = QDir::cleanPath(QDir::fromNativeSeparators(path));
    m_service = service.isEmpty() ? CloudFolders::serviceOf(m_from) : service;
    m_to.clear();
    m_problem.clear();
    set(QStringLiteral("ask"));
    findPlace();
    emit wanted();
}

// Looks for a place, or at the one that was picked, off the interface thread: drives can take their time to answer.
void SyncedFolders::findPlace(const QString& chosen)
{
    const int search = ++m_search;
    m_looking = true;
    emit changed();
    QStringList candidates;
    if (chosen.isEmpty()) {
        // The launcher's own data folder is where they would have been without anybody choosing.
        candidates = { QDir(APPLICATION->dataRoot()).absoluteFilePath(QStringLiteral("instances")),
                       QDir::home().filePath(QStringLiteral("Portal instances")),
                       QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath(QStringLiteral("Portal instances")) };
    } else {
        // A folder with things in it gets one of its own for the instances.
        candidates = { chosen, QDir(chosen).filePath(QStringLiteral("Portal instances")) };
    }
    QPointer<SyncedFolders> self(this);
    (void)QtConcurrent::run([self, search, candidates, chosen, from = m_from] {
        QString place;
        QString problem;
        if (chosen.isEmpty()) {
            place = FolderMove::suggest(from, candidates);
            if (place.isEmpty())
                problem = QCoreApplication::translate("Portal::SyncedFolders", "Pick a folder on this PC for them.");
        } else {
            place = candidates.first();
            problem = FolderMove::whyNot(from, place);
            if (!problem.isEmpty() && FolderMove::whyNot(from, candidates.last()).isEmpty()) {
                place = candidates.last();
                problem.clear();
            }
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, search, place, problem] {
                if (!self || self->m_search != search)
                    return;
                self->m_looking = false;
                self->m_to = place;
                self->m_problem = problem;
                emit self->changed();
            },
            Qt::QueuedConnection);
    });
}

void SyncedFolders::chooseTarget()
{
    if (scripted() || m_stage != QLatin1String("ask"))
        return;
    const QString start = m_to.isEmpty() ? QDir::homePath() : QFileInfo(m_to).path();
    const QString dir = QFileDialog::getExistingDirectory(nullptr, tr("A folder for your instances"), start);
    if (!dir.isEmpty())
        findPlace(QDir::cleanPath(dir));
}

void SyncedFolders::dismiss(bool never)
{
    if (m_stage != QLatin1String("ask"))
        return;
    if (never)
        m_store->setValue(okKey(m_from), true);
    m_search++;
    m_looking = false;
    set(QString());
}

bool SyncedFolders::blocked()
{
    const InstanceList* instances = APPLICATION->instances();
    bool playing = !m_library->running().isEmpty();
    for (int i = 0; i < instances->count() && !playing; i++)
        playing = instances->at(i)->isRunning() || FolderSwap::underWay(instances->at(i)->instanceRoot());
    if (playing) {
        m_app->toast(QStringLiteral("info"), tr("Close the game first"), tr("Instances cannot move while a game is running."));
        return true;
    }
    // A download into an instance would end up in the old folder.
    if (const Activity* activity = Activity::current(); activity && activity->busy() > 0) {
        m_app->toast(QStringLiteral("info"), tr("Portal is still busy"), tr("Let the downloads finish, then move your instances."));
        return true;
    }
    return false;
}

void SyncedFolders::onWorker(std::function<FolderMove::Outcome(const FolderMove::Report&)> work,
                             std::function<void(const FolderMove::Outcome&)> then)
{
    FolderMove::setUnderWay(true);
    m_stop = std::make_shared<std::atomic_bool>(false);
    m_done = 0;
    m_total = 0;
    m_step = QStringLiteral("counting");
    emit progressChanged();

    QPointer<SyncedFolders> self(this);
    if (Activity* activity = Activity::current()) {
        Activity::Hooks hooks;
        // The same as Stop in the dialog.
        hooks.cancel = [stop = m_stop] { stop->store(true); };
        m_job = activity->add(QStringLiteral("move"), tr("Moving your instances"), QString(), std::move(hooks));
    }
    (void)QtConcurrent::run([self, stop = m_stop, work = std::move(work), then = std::move(then)] {
        QElapsedTimer since;
        since.start();
        const FolderMove::Outcome outcome = work([&](FolderMove::Step step, qint64 done, qint64 total) {
            if (stop->load())
                return false;
            // Ten times a second is as often as a bar needs to move.
            if (since.elapsed() < 100)
                return true;
            since.restart();
            QMetaObject::invokeMethod(
                qApp,
                [self, stop, step, done, total] {
                    if (!self || self->m_stop != stop)
                        return;
                    self->m_step = wordFor(step);
                    self->m_done = done;
                    self->m_total = total;
                    if (Activity* activity = Activity::current(); activity && !self->m_job.isEmpty())
                        activity->setProgress(self->m_job, total > 0 ? self->progress() : -1);
                    emit self->progressChanged();
                },
                Qt::QueuedConnection);
            return true;
        });
        QMetaObject::invokeMethod(
            qApp,
            [self, outcome, then] {
                FolderMove::setUnderWay(false);
                if (!self)
                    return;
                self->m_stop.reset();
                // How it went is the dialog's to say.
                if (Activity* activity = Activity::current(); activity && !self->m_job.isEmpty())
                    activity->drop(self->m_job);
                self->m_job.clear();
                then(outcome);
            },
            Qt::QueuedConnection);
    });
}

void SyncedFolders::start()
{
    const bool again = m_stage == QLatin1String("failed") || m_stage == QLatin1String("interrupted");
    if (!again && m_stage != QLatin1String("ask"))
        return;
    if (m_to.isEmpty() || m_looking || m_undoing || (!again && !m_problem.isEmpty()) || blocked())
        return;
    // Names and notes that are only in memory so far belong in the copy too.
    APPLICATION->instances()->saveNow();
    set(QStringLiteral("working"));
    onWorker([from = m_from, to = m_to, notes = notes()](const FolderMove::Report& report) { return FolderMove::copy(from, to, notes, report); },
             [this](const FolderMove::Outcome& outcome) { copied(outcome); });
}

void SyncedFolders::copied(const FolderMove::Outcome& outcome)
{
    if (outcome.stopped) {
        undo();
        return;
    }
    if (!outcome.ok) {
        set(QStringLiteral("failed"), outcome.error);
        return;
    }
    if (!switchOver()) {
        set(QStringLiteral("failed"), tr("Portal could not start using the new folder. Your instances are still in the old one."));
        return;
    }
    FolderMove::write(notes(), { FolderMove::Journal::Switched, m_from, m_to });
    set(QStringLiteral("moved"));
}

// One change of one setting, so there is no moment in which the launcher knows neither folder.
bool SyncedFolders::switchOver()
{
    SettingsObject* settings = APPLICATION->settings();
    // Empty while the main folder is not there: the first of the others is not it then.
    const QString mainDir = APPLICATION->instances()->primaryDir();
    if (!mainDir.isEmpty() && samePath(mainDir, m_from)) {
        const QVariant before = settings->get(QStringLiteral("InstanceDir"));
        settings->set(QStringLiteral("InstanceDir"), m_to);
        const QStringList now = APPLICATION->instances()->instanceDirs();
        if (!now.isEmpty() && samePath(now.first(), m_to))
            return true;
        settings->set(QStringLiteral("InstanceDir"), before);
        return false;
    }
    const QVariant before = settings->get(QStringLiteral("AdditionalInstanceDirs"));
    QStringList extra = InstanceDirList::read(before);
    bool found = false;
    for (QString& dir : extra) {
        if (samePath(dir, m_from)) {
            dir = m_to;
            found = true;
        }
    }
    if (!found)
        return false;
    settings->set(QStringLiteral("AdditionalInstanceDirs"), Json::fromStringList(extra));
    const QStringList now = APPLICATION->instances()->instanceDirs();
    if (std::any_of(now.begin(), now.end(), [this](const QString& dir) { return samePath(dir, m_to); }))
        return true;
    settings->set(QStringLiteral("AdditionalInstanceDirs"), before);
    return false;
}

void SyncedFolders::cancel()
{
    if (m_stop)
        m_stop->store(true);
}

void SyncedFolders::undo()
{
    if (m_undoing)
        return;
    m_undoing = true;
    emit changed();
    QPointer<SyncedFolders> self(this);
    (void)QtConcurrent::run([self, notes = notes(), asked = QDateTime::currentMSecsSinceEpoch()] {
        const bool gone = FolderMove::undo(notes);
        QMetaObject::invokeMethod(
            qApp,
            [self, gone, asked] {
                if (!self)
                    return;
                self->m_undoing = false;
                const QString part = QDir::toNativeSeparators(FolderMove::partOf(self->m_to));
                self->set(QString());
                if (gone)
                    said(asked, QStringLiteral("info"), tr("Nothing was moved"), tr("Your instances are where they were."));
                else
                    said(asked, QStringLiteral("warning"), tr("Your instances are where they were"),
                         tr("Part of the copy is still in %1. Portal asks about it at the next start.").arg(part));
            },
            Qt::QueuedConnection);
    });
}

void SyncedFolders::keepOld()
{
    if (m_stage != QLatin1String("moved") && m_stage != QLatin1String("failed"))
        return;
    FolderMove::forget(notes());
    set(QString());
    // Another folder may be synced as well.
    look();
}

void SyncedFolders::removeOld()
{
    if (m_stage != QLatin1String("moved") || blocked())
        return;
    const QStringList dirs = APPLICATION->instances()->instanceDirs();
    if (std::any_of(dirs.begin(), dirs.end(), [this](const QString& dir) { return samePath(dir, m_from); })) {
        // It was added to the list again in the meantime, so it is no spare copy any more.
        keepOld();
        return;
    }
    set(QStringLiteral("removing"));
    onWorker([notes = notes()](const FolderMove::Report& report) { return FolderMove::removeOld(notes, report); },
             [this, asked = QDateTime::currentMSecsSinceEpoch()](const FolderMove::Outcome& outcome) {
                 if (outcome.stopped) {
                     set(QStringLiteral("moved"));
                     return;
                 }
                 // Not removed: the note of the move stays, so the old copy can be asked about and removed again,
                 // instead of being left in the synced folder with nothing pointing at it.
                 if (!outcome.ok) {
                     set(QStringLiteral("moved"));
                     said(asked, QStringLiteral("warning"), tr("The old copy is still there"), outcome.error);
                     return;
                 }
                 const QString from = shownFrom();
                 FolderMove::forget(notes());
                 set(QString());
                 if (outcome.left > 0)
                     said(asked, QStringLiteral("info"), tr("The old copy is removed"),
                          tr("%n files stayed in %1, because they changed since or are in use.", nullptr, outcome.left).arg(from));
                 else
                     said(asked, QStringLiteral("success"), tr("The old copy is removed"), tr("Your instances are in %1.").arg(shownTo()));
                 look();
             });
}

}  // namespace Portal
