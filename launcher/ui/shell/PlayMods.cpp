// SPDX-License-Identifier: GPL-3.0-only
#include "PlayMods.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QtConcurrentRun>

#include <algorithm>
#include <memory>

#include "DiscoverBackend.h"
#include "DiscoverJob.h"
#include "InstanceItem.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "UpdatesBackend.h"
#include "discover/DiscoverInstall.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/runtime/ModCheck.h"
#include "minecraft/runtime/RuntimeTypes.h"
#include "playflow/ProvedMods.h"
#include "tasks/Task.h"

namespace Portal {

namespace {

using Runtime::ModStop;

struct Words {
    Q_DECLARE_TR_FUNCTIONS(Portal::PlayMods)
};

// What puts one of them right.
struct Fix {
    enum class Kind { Add, WakeUp, Update, SwitchOff };
    Kind kind;
    // The project for Add and Update, the file for the other two.
    QString what;
    QString title;
    bool operator==(const Fix& other) const { return kind == other.kind && what == other.what; }
};

struct Look {
    QString modsFolder;
    Runtime::LoaderFacts facts;
    QString mark;
    QList<ModStop> stops;
    // Parallel to `stops`: what would put it right, empty when Portal cannot.
    QList<QList<Fix>> fixes;
};

struct Looked {
    QPointer<Library> library;
    QPointer<InstanceItem> item;
    Look look;
    // One that was tried and did not help is not offered a second time.
    QList<Fix> tried;
    // Asked from the instance page about this one alone (keyOf); no game is about to start.
    QString only;
};

struct Read {
    QString mark;
    QList<ModStop> stops;
    // SHA-1 of the files that ask for something that is not there.
    QHash<QString, QString> sha1;
};

QString keyOf(const ModStop& stop)
{
    return QString::number(static_cast<int>(stop.kind)) + QLatin1Char(':') + stop.id + QLatin1Char(':') + stop.byFiles.value(0);
}

// On another thread: the folder, then the jars.
Read readMods(const QString& instanceId, const QString& modsFolder, const QString& gameFolder, const Runtime::LoaderFacts& facts)
{
    Read out;
    out.mark = PlayFlow::modsMark(modsFolder, facts);
    if (PlayFlow::modsProved(instanceId, out.mark))
        return out;
    const auto rewritten = Runtime::rewrittenMods(gameFolder, facts.loader);
    if (!rewritten)
        return out;
    out.stops = Runtime::modStops(Runtime::readModFolder(modsFolder), facts, {}, *rewritten);
    for (const ModStop& stop : std::as_const(out.stops)) {
        if (stop.kind != ModStop::Kind::Missing)
            continue;
        // The sites are asked what the first few of them need; all of them would say the same.
        for (const QString& name : stop.byFiles.mid(0, 4)) {
            QFile file(QDir(modsFolder).filePath(name));
            QCryptographicHash hash(QCryptographicHash::Sha1);
            if (!out.sha1.contains(name) && file.open(QIODevice::ReadOnly) && hash.addData(&file))
                out.sha1.insert(name, QString::fromLatin1(hash.result().toHex()));
        }
    }
    return out;
}

class LookTask : public Task {
   public:
    explicit LookTask(std::shared_ptr<Looked> state) : m_state(std::move(state)) { setAbortable(true); }

    bool abort() override
    {
        if (!m_over) {
            m_over = true;
            emitAborted();
        }
        return true;
    }

   protected:
    void executeTask() override
    {
        // Whatever is not known by then is not worth waiting for.
        QTimer::singleShot(4000, this, [this] { settle(); });
        const InstanceItem* item = m_state->item;
        const MinecraftInstance* instance = item ? m_state->item->instance() : nullptr;
        if (!instance)
            return settle();
        auto* watcher = new QFutureWatcher<Read>(this);
        connect(watcher, &QFutureWatcher<Read>::finished, this, [this, watcher] {
            watcher->deleteLater();
            if (!m_over)
                read(watcher->result());
        });
        watcher->setFuture(QtConcurrent::run([id = item->instanceId(), mods = m_state->look.modsFolder, game = instance->gameRoot(), facts = m_state->look.facts] {
            return readMods(id, mods, game, facts);
        }));
    }

   private:
    void read(const Read& read)
    {
        Look& look = m_state->look;
        look.mark = read.mark;
        if (read.stops.isEmpty() || !m_state->library || !m_state->item)
            return settle();
        look.stops = read.stops;
        if (const QString only = m_state->only; !only.isEmpty())
            look.stops.removeIf([&only](const ModStop& stop) { return keyOf(stop) != only; });
        look.fixes = QList<QList<Fix>>(look.stops.size());
        const QString instanceId = m_state->item->instanceId();
        UpdatesBackend* updates = UpdatesBackend::active();
        const auto offerFor = [&](const QString& file) -> std::optional<Fix> {
            const QVariantMap offer = updates && !file.isEmpty() ? updates->offerForFile(instanceId, file) : QVariantMap();
            // Held where it is, skipped, or a pack's own: that is for the player or the pack to change.
            if (offer.isEmpty() || !offer.value(QStringLiteral("counted")).toBool() || offer.value(QStringLiteral("browserOnly")).toBool())
                return std::nullopt;
            return Fix{ Fix::Kind::Update, offer.value(QStringLiteral("key")).toString(), offer.value(QStringLiteral("title")).toString() };
        };
        QStringList ask;
        for (qsizetype i = 0; i < look.stops.size(); ++i) {
            const ModStop& stop = look.stops.at(i);
            switch (stop.kind) {
                case ModStop::Kind::SwitchedOff:
                    offer(i, { Fix::Kind::WakeUp, stop.file, stop.what });
                    break;
                case ModStop::Kind::Missing:
                    for (const QString& file : stop.byFiles) {
                        if (const QString sha1 = read.sha1.value(file); !sha1.isEmpty() && !ask.contains(sha1))
                            ask.append(sha1);
                    }
                    break;
                case ModStop::Kind::WrongVersion:
                    if (const auto fix = offerFor(stop.file))
                        offer(i, *fix);
                    break;
                case ModStop::Kind::Refuses:
                    for (qsizetype j = 0; j < stop.byFiles.size(); ++j) {
                        if (const auto fix = offerFor(stop.byFiles.at(j)); fix && !m_state->tried.contains(*fix))
                            offer(i, *fix);
                        else
                            offer(i, { Fix::Kind::SwitchOff, stop.byFiles.at(j), stop.by.value(j) });
                    }
                    break;
                case ModStop::Kind::Clash:
                    if (const auto fix = offerFor(stop.file))
                        offer(i, *fix);
                    else if (const auto other = offerFor(stop.byFiles.value(0)))
                        offer(i, *other);
                    break;
            }
        }
        Discover* discover = ask.isEmpty() || !App::current() ? nullptr : Discover::ensure(m_state->library, App::current(), m_state->library->parent());
        if (!discover)
            return settle();
        QHash<QString, QString> nameOf;
        for (auto it = read.sha1.cbegin(); it != read.sha1.cend(); ++it)
            nameOf.insert(it.value(), it.key());
        QPointer<LookTask> self(this);
        discover->whatTheyNeed(instanceId, ask, [self, nameOf](const QHash<QString, QList<Discovery::Require>>& found) {
            if (!self || self->m_over)
                return;
            Look& look = self->m_state->look;
            for (qsizetype i = 0; i < look.stops.size(); ++i) {
                if (look.stops.at(i).kind != ModStop::Kind::Missing)
                    continue;
                for (auto it = found.cbegin(); it != found.cend(); ++it) {
                    if (!look.stops.at(i).byFiles.contains(nameOf.value(it.key())))
                        continue;
                    for (const Discovery::Require& need : it.value())
                        self->offer(i, { Fix::Kind::Add, need.key, need.title });
                }
            }
            self->settle();
        });
    }

    void offer(qsizetype stop, const Fix& fix)
    {
        QList<Fix>& fixes = m_state->look.fixes[stop];
        if (!m_state->tried.contains(fix) && !fixes.contains(fix))
            fixes.append(fix);
    }

    void settle()
    {
        if (m_over)
            return;
        m_over = true;
        if (m_state->only.isEmpty() && m_state->item && !m_state->look.mark.isEmpty())
            PlayFlow::modsStarting(m_state->item->instanceId(), m_state->look.mark);
        emitSucceeded();
    }

    std::shared_ptr<Looked> m_state;
    bool m_over = false;
};

// Follows one job of the install list to its end. The list shows it too, and it can be stopped from either place.
class JobTask : public Task {
   public:
    using Make = std::function<QObject*()>;
    explicit JobTask(Make make) : m_make(std::move(make)) { setAbortable(true); }

    bool abort() override
    {
        if (m_over)
            return true;
        m_over = true;
        if (m_job && Discover::active())
            Discover::active()->cancel(m_job);
        emitAborted();
        return true;
    }

   protected:
    void executeTask() override
    {
        m_job = qobject_cast<DiscoverJob*>(m_make());
        if (!m_job)
            return end(Words::tr("It could not be added to the install queue."));
        connect(m_job, &DiscoverJob::changed, this, &JobTask::look);
        connect(m_job, &QObject::destroyed, this, [this] { end(Words::tr("The install was taken off the list.")); });
        look();
    }

   private:
    void look()
    {
        if (m_over || !m_job)
            return;
        const QString phase = m_job->phase();
        if (phase == QLatin1String("done")) {
            end({});
        } else if (phase == QLatin1String("failed")) {
            end(m_job->error().isEmpty() ? Words::tr("The download did not finish.") : m_job->error());
        } else if (phase == QLatin1String("cancelled")) {
            m_over = true;
            emitAborted();
        } else if (phase == QLatin1String("blocked")) {
            end(Words::tr("One of the files has to be fetched by hand, because its author allows downloads only from the site. It waits in the install queue."));
        } else {
            setStatus(m_job->stage().isEmpty() ? Words::tr("Getting the mods ready") : m_job->stage());
            setProgress(static_cast<qint64>(m_job->progress() * 1000), 1000);
        }
    }

    void end(const QString& problem)
    {
        if (m_over)
            return;
        m_over = true;
        if (problem.isEmpty())
            emitSucceeded();
        else
            emitFailed(problem);
    }

    Make m_make;
    QPointer<DiscoverJob> m_job;
    bool m_over = false;
};

// One after the other: what is there already first, because that needs no network.
class FixTask : public Task {
   public:
    explicit FixTask(QList<std::function<Task*()>> steps) : m_steps(std::move(steps)) { setAbortable(true); }

    bool abort() override
    {
        m_steps.clear();
        if (m_now && m_now->isRunning())
            return m_now->abort();
        emitAborted();
        return true;
    }

   protected:
    void executeTask() override { next(); }

   private:
    void next()
    {
        if (m_steps.isEmpty())
            return emitSucceeded();
        Task* step = m_steps.takeFirst()();
        if (!step)
            return emitFailed(Words::tr("Portal found nothing that puts it right by itself. The mod's own page may say more."));
        step->setParent(this);
        m_now = step;
        connect(step, &Task::status, this, &FixTask::setStatus);
        connect(step, &Task::progress, this, [this](qint64 current, qint64 total) { setProgress(current, total); });
        connect(step, &Task::succeeded, this, &FixTask::next);
        connect(step, &Task::failed, this, [this](const QString& why) { emitFailed(why); });
        connect(step, &Task::aborted, this, [this] { emitAborted(); });
        step->start();
    }

    QList<std::function<Task*()>> m_steps;
    QPointer<Task> m_now;
};

QString namesOf(const QStringList& names)
{
    if (names.size() < 2)
        return names.value(0);
    if (names.size() == 2)
        return Words::tr("%1 and %2").arg(names.at(0), names.at(1));
    if (names.size() == 3)
        return Words::tr("%1, %2 and 1 more").arg(names.at(0), names.at(1));
    return Words::tr("%1, %2 and %3 more").arg(names.at(0), names.at(1)).arg(names.size() - 2);
}

QString fixLabel(const QList<Fix>& fixes)
{
    const auto all = [&](Fix::Kind kind) { return std::all_of(fixes.cbegin(), fixes.cend(), [kind](const Fix& fix) { return fix.kind == kind; }); };
    const bool one = fixes.size() == 1;
    if (all(Fix::Kind::Add))
        return one ? Words::tr("Add it and play") : Words::tr("Add them and play");
    if (all(Fix::Kind::WakeUp))
        return one ? Words::tr("Switch it on and play") : Words::tr("Switch them on and play");
    if (all(Fix::Kind::Update))
        return one ? Words::tr("Update it and play") : Words::tr("Update them and play");
    if (all(Fix::Kind::SwitchOff))
        return one ? Words::tr("Switch it off and play") : Words::tr("Switch them off and play");
    return Words::tr("Fix it and play");
}

// One of them in full, for a question about it alone.
void describe(const ModStop& stop, const QString& minecraft, QString* title, QString* detail)
{
    const QString by = namesOf(stop.by);
    const bool many = stop.by.size() > 1;
    switch (stop.kind) {
        case ModStop::Kind::Missing:
            *title = Words::tr("%1 is missing").arg(stop.what);
            *detail = stop.least.isEmpty() ? (many ? Words::tr("%1 need it, and it is not in this instance.") : Words::tr("%1 needs it, and it is not in this instance.")).arg(by)
                                           : (many ? Words::tr("%1 need version %2 or newer, and it is not in this instance.") : Words::tr("%1 needs version %2 or newer, and it is not in this instance.")).arg(by, stop.least);
            break;
        case ModStop::Kind::SwitchedOff:
            *title = Words::tr("%1 is switched off").arg(stop.what);
            *detail = (many ? Words::tr("%1 cannot run without it.", "several mods") : Words::tr("%1 cannot run without it.")).arg(by);
            break;
        case ModStop::Kind::WrongVersion:
            *title = Words::tr("%1 is the wrong version").arg(stop.what);
            *detail = stop.least.isEmpty() ? (many ? Words::tr("%1 need another version than the %2 that is here.") : Words::tr("%1 needs another version than the %2 that is here.")).arg(by, stop.have)
                                           : (many ? Words::tr("%1 need %2 or newer, and %3 is here.") : Words::tr("%1 needs %2 or newer, and %3 is here.")).arg(by, stop.least, stop.have);
            break;
        case ModStop::Kind::Refuses:
            *title = many ? Words::tr("%1 can't run here", "several mods").arg(by) : Words::tr("%1 can't run here").arg(by);
            if (stop.id == QLatin1String("Minecraft"))
                *detail = (many ? Words::tr("They are made for another Minecraft version. This instance runs %1.") : Words::tr("It is made for another Minecraft version. This instance runs %1.")).arg(minecraft);
            else
                *detail = stop.least.isEmpty() ? (many ? Words::tr("They need another version of %1 than the %2 this instance has.") : Words::tr("It needs another version of %1 than the %2 this instance has.")).arg(stop.what, stop.have)
                                               : (many ? Words::tr("They need %1 %2 or newer, and this instance has %3.") : Words::tr("It needs %1 %2 or newer, and this instance has %3.")).arg(stop.what, stop.least, stop.have);
            break;
        case ModStop::Kind::Clash:
            *title = Words::tr("%1 and %2 don't run together").arg(by, stop.what);
            *detail = Words::tr("%1 says so itself: the game does not start while both are switched on.").arg(stop.by.value(0));
            break;
    }
}

QString inOneLine(const ModStop& stop, const QString& minecraft)
{
    const QString by = namesOf(stop.by);
    const bool many = stop.by.size() > 1;
    switch (stop.kind) {
        case ModStop::Kind::Missing: return Words::tr("%1 is missing, for %2").arg(stop.what, by);
        case ModStop::Kind::SwitchedOff: return (many ? Words::tr("%1 is switched off, and %2 can't run without it", "several mods") : Words::tr("%1 is switched off, and %2 can't run without it")).arg(stop.what, by);
        case ModStop::Kind::WrongVersion: return stop.least.isEmpty() ? Words::tr("%1 %2 is the wrong version for %3").arg(stop.what, stop.have, by) : Words::tr("%1 %2 is too old for %3").arg(stop.what, stop.have, by);
        case ModStop::Kind::Refuses:
            if (stop.id == QLatin1String("Minecraft"))
                return (many ? Words::tr("%1 are not made for Minecraft %2") : Words::tr("%1 is not made for Minecraft %2")).arg(by, minecraft);
            return (many ? Words::tr("%1 need another version of %2") : Words::tr("%1 needs another version of %2")).arg(by, stop.what);
        case ModStop::Kind::Clash: return Words::tr("%1 and %2 don't run together").arg(by, stop.what);
    }
    return {};
}

// Why Portal leaves one to the player.
QString whyNot(ModStop::Kind kind)
{
    switch (kind) {
        case ModStop::Kind::Missing: return Words::tr("Portal didn't find it. Add it yourself, or turn off what needs it.");
        case ModStop::Kind::SwitchedOff: return Words::tr("Turn it on yourself, or turn off what needs it.");
        case ModStop::Kind::WrongVersion:
        case ModStop::Kind::Refuses: return Words::tr("Portal found no version that fits. Turn it off to play without it.");
        case ModStop::Kind::Clash: return Words::tr("One of the two has to go, and which one is up to you.");
    }
    return {};
}

}  // namespace

Runtime::LoaderFacts gameFactsOf(const InstanceItem* item)
{
    Runtime::LoaderFacts out;
    MinecraftInstance* instance = item ? item->instance() : nullptr;
    if (!instance)
        return out;
    out.loader = RuntimeLaunch::loaderOf(instance, &out.loaderVersion, &out.minecraftVersion);
    if (!out.minecraftVersion.isEmpty() || !item->versionKnown())
        return out;
    // Its parts are only loaded when it is started or opened; the library read them from its file when it listed it.
    static const QHash<QString, Runtime::Loader> loaders{ { QStringLiteral("fabric"), Runtime::Loader::Fabric },
                                                          { QStringLiteral("quilt"), Runtime::Loader::Quilt },
                                                          { QStringLiteral("forge"), Runtime::Loader::Forge },
                                                          { QStringLiteral("neoforge"), Runtime::Loader::NeoForge } };
    out.minecraftVersion = item->mcVersion();
    out.loader = loaders.value(item->loader().toLower().remove(QLatin1Char(' ')), Runtime::Loader::Vanilla);
    out.loaderVersion = out.loader == Runtime::Loader::Vanilla ? QString() : item->loaderVersion();
    return out;
}

namespace {

PlayFlow::PlayRun::Mods hooksFor(Library* library, InstanceItem* item, const QString& only)
{
    PlayFlow::PlayRun::Mods out;
    MinecraftInstance* instance = item ? item->instance() : nullptr;
    if (!instance || !library)
        return out;
    auto state = std::make_shared<Looked>();
    state->library = library;
    state->item = item;
    state->only = only;
    out.look = [state]() -> Task* {
        MinecraftInstance* inst = state->item ? state->item->instance() : nullptr;
        if (!inst)
            return nullptr;
        state->look = Look();
        state->look.facts = gameFactsOf(state->item);
        if (state->look.facts.loader == Runtime::Loader::Vanilla)
            return nullptr;
        state->look.modsFolder = inst->modsRoot();
        auto* task = new LookTask(state);
        QObject::connect(task, &Task::finished, task, &QObject::deleteLater);
        return task;
    };
    out.question = [state] {
        const Look& look = state->look;
        PlayFlow::PlayRun::ModQuestion question;
        if (look.stops.isEmpty())
            return question;
        QList<Fix> fixes;
        int fixed = 0;
        for (const QList<Fix>& some : look.fixes) {
            fixed += some.isEmpty() ? 0 : 1;
            for (const Fix& fix : some) {
                if (!fixes.contains(fix))
                    fixes.append(fix);
            }
        }
        const QString minecraft = look.facts.minecraftVersion;
        if (look.stops.size() == 1) {
            describe(look.stops.constFirst(), minecraft, &question.title, &question.detail);
            question.detail += QLatin1Char(' ') + Words::tr("The game would stop before it opens.");
            // What goes in, when that is not simply the thing the title names.
            if (std::any_of(fixes.cbegin(), fixes.cend(), [&](const Fix& fix) { return fix.kind == Fix::Kind::Add && fix.title.compare(look.stops.constFirst().what, Qt::CaseInsensitive) != 0; })) {
                QStringList titles;
                for (const Fix& fix : std::as_const(fixes))
                    titles.append(fix.title);
                question.detail += QLatin1Char(' ') + Words::tr("The mod's page asks for %1.").arg(namesOf(titles));
            }
        } else {
            question.title = Words::tr("%Ln things would stop the game before it opens", "", look.stops.size());
            for (const ModStop& stop : look.stops)
                question.items.append(inOneLine(stop, minecraft));
            if (fixed > 0 && fixed < look.stops.size()) {
                question.detail = Words::tr("Portal can put %Ln of them right by itself.", "", fixed);
                for (qsizetype i = 0; i < look.stops.size(); i++)
                    question.notes.append(look.fixes.at(i).isEmpty() ? whyNot(look.stops.at(i).kind) : QString());
            }
        }
        if (!fixes.isEmpty())
            question.fixLabel = fixed == look.stops.size() ? fixLabel(fixes) : Words::tr("Fix what Portal can");
        return question;
    };
    out.fix = [state]() -> Task* {
        MinecraftInstance* inst = state->item ? state->item->instance() : nullptr;
        if (!inst || !state->library)
            return nullptr;
        QStringList add;
        QStringList update;
        QStringList titles;
        QList<Discovery::FilesTask::Wake> wake;
        QList<Discovery::FilesTask::Wake> rest;
        const QString folder = state->look.modsFolder;
        for (const QList<Fix>& some : std::as_const(state->look.fixes)) {
            for (const Fix& fix : some) {
                if (state->tried.contains(fix))
                    continue;
                state->tried.append(fix);
                if (fix.kind == Fix::Kind::Add) {
                    add.append(fix.what);
                    titles.append(fix.title);
                } else if (fix.kind == Fix::Kind::Update) {
                    update.append(fix.what);
                } else {
                    (fix.kind == Fix::Kind::WakeUp ? wake : rest).append({ folder, fix.what, fix.title });
                }
            }
        }
        const QString instanceId = state->item->instanceId();
        QPointer<Library> library = state->library;
        QList<std::function<Task*()>> steps;
        if (!wake.isEmpty() || !rest.isEmpty()) {
            steps.append([wake, rest, root = inst->instanceRoot(), game = inst->gameRoot()]() -> Task* {
                auto* files = new Discovery::FilesTask({}, {}, {});
                files->setInstance(root, game);
                files->setWake(wake);
                files->setRest(rest);
                return files;
            });
        }
        if (!add.isEmpty()) {
            steps.append([library, add, instanceId, name = namesOf(titles)]() -> Task* {
                return new JobTask([library, add, instanceId, name]() -> QObject* {
                    Discover* discover = library ? Discover::ensure(library, App::current(), library->parent()) : nullptr;
                    return discover ? discover->addForPlay(add, instanceId, name) : nullptr;
                });
            });
        }
        if (!update.isEmpty()) {
            steps.append([update, instanceId]() -> Task* {
                return new JobTask([update, instanceId]() -> QObject* { return UpdatesBackend::active() ? UpdatesBackend::active()->start(instanceId, update) : nullptr; });
            });
        }
        if (steps.isEmpty())
            return nullptr;
        auto* task = new FixTask(steps);
        QObject::connect(task, &Task::finished, task, &QObject::deleteLater);
        return task;
    };
    return out;
}

}  // namespace

PlayFlow::PlayRun::Mods lookAtMods(Library* library, InstanceItem* item)
{
    return hooksFor(library, item, {});
}

ModTroubles modTroubles(const QString& instanceId, const QString& modsFolder, const QString& gameFolder, const Runtime::LoaderFacts& facts, const ModTroubles& known)
{
    ModTroubles out;
    if (facts.loader == Runtime::Loader::Vanilla || facts.minecraftVersion.isEmpty())
        return out;
    out.mark = PlayFlow::modsMark(modsFolder, facts);
    if (PlayFlow::modsProved(instanceId, out.mark))
        return out;
    if (out.mark == known.mark)
        return known;
    const auto rewritten = Runtime::rewrittenMods(gameFolder, facts.loader);
    if (!rewritten)
        return out;
    for (const ModStop& stop : Runtime::modStops(Runtime::readModFolder(modsFolder), facts, {}, *rewritten)) {
        ModTrouble one;
        one.key = keyOf(stop);
        one.stop = stop;
        describe(stop, facts.minecraftVersion, &one.title, &one.detail);
        switch (stop.kind) {
            case ModStop::Kind::Missing: one.fixLabel = Words::tr("Add it"); break;
            case ModStop::Kind::SwitchedOff: one.fixLabel = Words::tr("Turn it on"); break;
            case ModStop::Kind::WrongVersion: one.fixLabel = Words::tr("Update it"); break;
            case ModStop::Kind::Refuses: one.fixLabel = stop.by.size() > 1 ? Words::tr("Update or turn off") : Words::tr("Update or turn it off"); break;
            // Which of the two stays is the player's to say.
            case ModStop::Kind::Clash: break;
        }
        out.list.append(one);
    }
    return out;
}

namespace {

Task* mendAs(Library* library, InstanceItem* item, const QString& only)
{
    if (!library || !item || !item->instance())
        return nullptr;
    const PlayFlow::PlayRun::Mods hooks = hooksFor(library, item, only);
    if (!hooks.look || !hooks.fix)
        return nullptr;
    auto* task = new FixTask({ hooks.look, hooks.fix });
    QObject::connect(task, &Task::finished, task, &QObject::deleteLater);
    return task;
}

}  // namespace

Task* mendMod(Library* library, InstanceItem* item, const QString& key)
{
    return key.isEmpty() ? nullptr : mendAs(library, item, key);
}

Task* mendAll(Library* library, InstanceItem* item)
{
    return mendAs(library, item, {});
}

}  // namespace Portal
