// SPDX-License-Identifier: GPL-3.0-only
#include "CrashWatch.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QtConcurrentRun>

#include <algorithm>
#include <memory>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceContentFacts.h"
#include "InstanceGoodSets.h"
#include "InstanceList.h"
#include "InstanceSettings.h"
#include "NoticesBackend.h"
#include "crashfix/ModHold.h"
#include "crashfix/RunStage.h"
#include "logs/CrashAnalyzer.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/runtime/ModCheck.h"
#include "portalsocial/HelpReport.h"
#include "portalsocial/RunNotes.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

// Reading takes a moment with hundreds of mods. Until then the notice says that it is being looked at, but only when it
// takes long enough for somebody to wonder.
constexpr int kPatienceMs = 1200;

double nowMs()
{
    return static_cast<double>(QDateTime::currentMSecsSinceEpoch());
}

QString sentence(QString text)
{
    text = text.trimmed();
    if (!text.isEmpty() && !text.endsWith(QLatin1Char('.')))
        text += QLatin1Char('.');
    return text;
}

// What the game was played with, as far as it decides how it runs. Empty when the mods are not known, so nothing is
// taken for a change that is none.
PortalSocial::RunWith playedWith(BaseInstance* instance)
{
    PortalSocial::RunWith out;
    const QList<GoodSets::Mod> mods = GoodSetRecorder::modsOf(instance);
    if (const auto* minecraft = dynamic_cast<const MinecraftInstance*>(instance); mods.isEmpty() && minecraft && !QDir(minecraft->modsRoot()).isEmpty(QDir::Files))
        return out;
    for (const GoodSets::Mod& mod : mods) {
        if (mod.enabled)
            out.insert(QStringLiteral("mod:") + mod.name, mod.version.isEmpty() ? mod.file : mod.version);
    }
    const PlaySetup::Setup setup = GoodSetRecorder::setupOf(instance);
    out.insert(QStringLiteral("memory"), QString::number(setup.memory));
    out.insert(QStringLiteral("java"), setup.javaVersion);
    out.insert(QStringLiteral("loader"), setup.loaderVersion);
    out.insert(QStringLiteral("minecraft"), setup.minecraft);
    out.insert(QStringLiteral("boost"), setup.boost ? QStringLiteral("on") : QString());
    return out;
}

// The rest of it, from the game's own files. On a worker.
void readOptions(const QString& game, PortalSocial::RunWith& with)
{
    const auto textOf = [&game](const char* name) {
        QFile file(game + QLatin1String(name));
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(512 * 1024)) : QString();
    };
    PortalSocial::HelpReport options;
    PortalSocial::readGameOptions(textOf("/options.txt"), &options);
    with.insert(QStringLiteral("render"), QString::number(options.render));
    with.insert(QStringLiteral("simulation"), QString::number(options.simulation));
    with.insert(QStringLiteral("limit"), options.vsync ? QStringLiteral("vsync") : QString::number(options.frames));
    const QString iris = textOf("/config/iris.properties");
    with.insert(QStringLiteral("shader"), iris.isEmpty() ? ContentFacts::optifineShader(textOf("/optionsshaders.txt")) : ContentFacts::irisShader(iris));
}

}  // namespace

CrashWatch* CrashWatch::get()
{
    static QPointer<CrashWatch> watch;
    if (!watch)
        watch = new CrashWatch(qApp);
    return watch;
}

CrashWatch::CrashWatch(QObject* parent) : QObject(parent) {}

QString CrashWatch::noticeKey(const QString& instanceId)
{
    return QStringLiteral("crash.") + instanceId;
}

CrashWatch::Ask CrashWatch::askFor(const BaseInstance* instance)
{
    Ask ask;
    ask.id = instance->id();
    ask.name = instance->name();
    ask.root = instance->instanceRoot();
    ask.game = instance->gameRoot();
    if (const auto* minecraft = dynamic_cast<const MinecraftInstance*>(instance)) {
        ask.mods = minecraft->modsRoot();
        ask.plain = minecraft->ranPlain();
    }
    ask.launched = static_cast<double>(instance->lastLaunch());
    InstanceList* all = APPLICATION->instances();
    for (int i = 0; all && i < all->count(); i++) {
        if (const BaseInstance* other = all->at(i); other && other != instance)
            ask.others.append(other->instanceRoot());
    }
    return ask;
}

CrashWatch::Look CrashWatch::look(const Ask& ask)
{
    Look out;
    const CrashCase::Run run = CrashCase::lastRun(ask.game, ask.launched, ask.quietFrom, ask.quietTo);
    // The jars are only opened for a crash; what has not changed since the start is remembered from there.
    const bool maybe = run.found || (!run.log.isEmpty() && !CrashCase::closedCleanly(run.log));
    out.read = CrashCase::read(run, maybe && !ask.mods.isEmpty() ? ::Runtime::readModFolder(ask.mods) : QList<::Runtime::ModFile>());
    // The try without the boost says nothing when the game that followed had it on after all.
    const auto drop = [&ask](CrashBook::Book& book) {
        const CrashBook::Entry* last = CrashBook::newest(book);
        if (ask.plain || !last)
            return;
        const auto way = std::find_if(last->ways.cbegin(), last->ways.cend(), [](const CrashBook::Way& one) { return one.key == QLatin1String("noBoost") && one.answer == CrashBook::Answer::Waiting; });
        if (way != last->ways.cend() && way->when < ask.launched)
            CrashBook::untried(book, QStringLiteral("noBoost"));
    };
    if (!out.read.crashed) {
        // Nothing to write down for a log that is not there, and nothing for an instance that never crashed.
        const CrashBook::Good good{ run.when, run.how.stage, run.how.worldSeconds };
        out.book = run.log.isEmpty() ? CrashBook::load(ask.root) : CrashBook::change(ask.root, [&good, &drop](CrashBook::Book& book) {
            drop(book);
            CrashBook::wentWell(book, good);
        });
        return out;
    }
    CrashBook::Entry entry;
    entry.when = out.read.when;
    entry.identity = out.read.identity;
    entry.signature = out.read.signature;
    entry.stage = out.read.stage;
    entry.seconds = out.read.seconds;
    entry.worldSeconds = out.read.worldSeconds;
    entry.modId = out.read.modId;
    entry.modFile = out.read.modFile;
    entry.mod = out.read.mod;
    entry.modVersion = out.read.modVersion;
    entry.sure = out.read.sure;
    if (!out.read.findings.isEmpty()) {
        entry.kind = out.read.findings.first().kind;
        entry.title = sentence(out.read.findings.first().title);
    } else if (!out.read.description.isEmpty()) {
        entry.title = tr("Minecraft reported: %1.").arg(out.read.description);
    }
    out.book = CrashBook::change(ask.root, [&entry, &drop](CrashBook::Book& book) {
        drop(book);
        CrashBook::crashed(book, entry);
    });
    QList<CrashBook::Book> books{ out.book };
    for (const QString& root : ask.others)
        books.append(CrashBook::load(root));
    out.cure = CrashBook::cure(books, entry.signature);
    return out;
}

void CrashWatch::gameOver(BaseInstance* instance)
{
    if (!instance || instance->isTrial() || ModHold::live(instance->instanceRoot()) || ModHold::held(instance->instanceRoot()))
        return;
    read(instance);
}

void CrashWatch::read(BaseInstance* instance)
{
    const Ask ask = askFor(instance);
    // The exit code alone is no reason to say anything: closing the game's window from outside gives one too.
    auto done = std::make_shared<bool>(false);
    if (instance->hasCrashed()) {
        QTimer::singleShot(kPatienceMs, this, [ask, done] {
            if (*done)
                return;
            const CrashCase::Run run = CrashCase::lastRun(ask.game, ask.launched, 0, 0);
            if (!run.found)
                return;
            Notices::Notice n;
            n.key = noticeKey(ask.id);
            n.stamp = QStringLiteral("reading");
            n.act = Notices::Act::Fix;
            n.weight = Notices::Weight::Quiet;
            n.icon = QStringLiteral("circle-alert");
            n.title = tr("%1 crashed").arg(ask.name);
            n.detail = tr("Looking at what happened.");
            n.button = tr("Open");
            n.page = QStringLiteral("instance");
            n.args = { { "id", ask.id }, { "tab", "overview" } };
            NoticeCentre::tell(n);
        });
    }
    QPointer<CrashWatch> self(this);
    (void)QtConcurrent::run([self, ask, done, played = playedWith(instance)] {
        const Look look = CrashWatch::look(ask);
        // How it ran is summed up while it is known what it was played with.
        PortalSocial::RunWith with = played;
        if (!with.isEmpty())
            readOptions(ask.game, with);
        PortalSocial::RunNotes(ask.root).gather(false, with, ask.mods);
        QMetaObject::invokeMethod(
            qApp,
            [self, ask, look, done] {
                *done = true;
                if (!self)
                    return;
                self->learned(ask.id, look.book);
                self->say(ask, look);
                self->leaveBoostOff(ask, look);
                emit self->summedUp(ask.id);
            },
            Qt::QueuedConnection);
    });
}

void CrashWatch::say(const Ask& ask, const Look& look)
{
    const QString key = noticeKey(ask.id);
    const CrashBook::Entry* crash = look.read.crashed ? CrashBook::find(look.book, look.read.identity) : nullptr;
    // A crash needs a report, Java's own error file, or a log that stops in an error. Everything else is a game that ended.
    if (!look.read.crashed || (crash && crash->dismissed)) {
        NoticeCentre::settle(key);
        return;
    }
    Notices::Notice n;
    n.key = key;
    n.stamp = look.read.identity;
    n.act = Notices::Act::Fix;
    n.weight = Notices::Weight::Now;
    n.icon = QStringLiteral("circle-alert");
    // Where it was says more than the time: a pack that never gets past the loading screen is another trouble than one that
    // goes down after an hour.
    n.title = crash && crash->kind == QLatin1String("froze") ? tr("%1 stood still").arg(ask.name)
              : look.read.stage >= RunStage::World    ? tr("%1 crashed while you played").arg(ask.name)
              : look.read.stage >= RunStage::Title ? tr("%1 crashed").arg(ask.name)
                                                   : tr("%1 crashed while it was starting").arg(ask.name);
    n.detail = crash && !crash->title.isEmpty() ? crash->title : tr("It closed with an error and left no reason.");
    if (crash) {
        if (const QString story = CrashBook::storyOf(look.book, *crash, nowMs()); !story.isEmpty())
            n.detail += QLatin1Char(' ') + story;
    }
    n.button = tr("See what helps");
    n.page = QStringLiteral("instance");
    n.args = { { "id", ask.id }, { "tab", "overview" } };
    // Where the log says plainly what is wrong the button does it, unless that was tried for this crash already. The page
    // takes the step only when it offers the same one.
    const QString way = crash && CrashBook::failed(look.book, *crash).isEmpty() ? crash->kind : QString();
    if (way == QLatin1String("dependency")) {
        n.button = tr("Fix it and play");
        n.args.insert(QStringLiteral("crashAction"), QStringLiteral("getAll"));
    } else if (way == QLatin1String("memory")) {
        n.button = tr("Give it more memory");
        n.args.insert(QStringLiteral("crashAction"), QStringLiteral("memory"));
    } else if (way == QLatin1String("java")) {
        n.button = tr("Use the right Java");
        n.args.insert(QStringLiteral("crashAction"), QStringLiteral("java"));
    }
    n.at = static_cast<qint64>(look.read.when);
    NoticeCentre::tell(n);
}

void CrashWatch::leaveBoostOff(const Ask& ask, const Look& look)
{
    if (!ask.plain)
        return;
    // It may have been followed by another crash further on, which is then the newest.
    const auto solved = std::find_if(look.book.entries.cbegin(), look.book.entries.cend(), [&ask](const CrashBook::Entry& one) { return one.solved && one.solvedBy == QLatin1String("noBoost") && one.solvedAt > ask.launched; });
    BaseInstance* instance = APPLICATION->instances() ? APPLICATION->instances()->getInstanceById(ask.id) : nullptr;
    if (solved == look.book.entries.cend() || !instance || !::RuntimeSwitches::read(instance->settings()).boost)
        return;
    InstanceSettings::leaveBoostOff(instance);
    emit changed(ask.id);
    Notices::Notice n;
    n.key = QStringLiteral("boostOff.") + ask.id;
    n.stamp = solved->identity;
    n.act = Notices::Act::Fix;
    n.weight = Notices::Weight::Quiet;
    n.icon = QStringLiteral("rocket");
    n.title = tr("Portal's boost stays off for %1").arg(ask.name);
    n.detail = tr("It crashed with the boost and got further without it. You can switch it on again in its settings.");
    n.button = tr("Open");
    n.page = QStringLiteral("instance");
    n.args = { { "id", ask.id }, { "tab", "settings" } };
    n.at = static_cast<qint64>(nowMs());
    NoticeCentre::tell(n);
}

const CrashBook::Book& CrashWatch::book(const QString& instanceId)
{
    static const CrashBook::Book none;
    if (const auto there = m_books.constFind(instanceId); there != m_books.cend())
        return *there;
    if (instanceId.isEmpty() || m_asked.contains(instanceId))
        return none;
    const BaseInstance* instance = APPLICATION->instances() ? APPLICATION->instances()->getInstanceById(instanceId) : nullptr;
    if (!instance)
        return none;
    m_asked.insert(instanceId);
    QPointer<CrashWatch> self(this);
    (void)QtConcurrent::run([self, instanceId, root = instance->instanceRoot()] {
        const CrashBook::Book book = CrashBook::load(root);
        QMetaObject::invokeMethod(
            qApp,
            [self, instanceId, book] {
                // Something newer may have come in meanwhile.
                if (self && !self->m_books.contains(instanceId))
                    self->learned(instanceId, book);
            },
            Qt::QueuedConnection);
    });
    return none;
}

void CrashWatch::learned(const QString& instanceId, const CrashBook::Book& book)
{
    const auto there = m_books.constFind(instanceId);
    if (there != m_books.cend() && *there == book)
        return;
    m_books.insert(instanceId, book);
    emit changed(instanceId);
}

void CrashWatch::edit(const QString& instanceId, const std::function<void(CrashBook::Book&)>& how)
{
    const BaseInstance* instance = APPLICATION->instances() ? APPLICATION->instances()->getInstanceById(instanceId) : nullptr;
    if (!instance)
        return;
    // Shown at once; the file follows on a worker, from what the file says then.
    if (const auto there = m_books.constFind(instanceId); there != m_books.cend()) {
        CrashBook::Book now = *there;
        how(now);
        learned(instanceId, now);
    }
    QPointer<CrashWatch> self(this);
    (void)QtConcurrent::run([self, instanceId, how, root = instance->instanceRoot()] {
        const CrashBook::Book book = CrashBook::change(root, how);
        QMetaObject::invokeMethod(
            qApp,
            [self, instanceId, book] {
                if (self)
                    self->learned(instanceId, book);
            },
            Qt::QueuedConnection);
    });
}

void CrashWatch::changedSince(const QString& instanceId, const QString& identity, const QStringList& changes)
{
    const CrashBook::Entry* entry = CrashBook::find(book(instanceId), identity);
    if (!entry || !entry->changed.isEmpty() || changes.isEmpty())
        return;
    edit(instanceId, [identity, changes](CrashBook::Book& book) {
        for (CrashBook::Entry& one : book.entries) {
            if (one.identity == identity && one.changed.isEmpty())
                one.changed = changes;
        }
    });
}

void CrashWatch::tried(const QString& instanceId, const CrashBook::Way& way)
{
    CrashBook::Way now = way;
    if (now.when <= 0)
        now.when = nowMs();
    edit(instanceId, [now](CrashBook::Book& book) { CrashBook::tried(book, now); });
    // Something was done about it, so the bell has nothing left to ask for.
    NoticeCentre::settle(noticeKey(instanceId));
}

void CrashWatch::untried(const QString& instanceId, const QString& mark)
{
    edit(instanceId, [mark](CrashBook::Book& book) { CrashBook::untried(book, mark); });
}

void CrashWatch::dismissed(const QString& instanceId, const QString& identity)
{
    edit(instanceId, [identity](CrashBook::Book& book) {
        for (CrashBook::Entry& one : book.entries) {
            if (one.identity == identity)
                one.dismissed = true;
        }
    });
    NoticeCentre::settle(noticeKey(instanceId));
}

void CrashWatch::found(const QString& instanceId, const QString& file, const QString& id, const QString& name, const QString& version)
{
    edit(instanceId, [file, id, name, version](CrashBook::Book& book) { CrashBook::foundBySearch(book, file, id, name, version); });
}

void CrashWatch::uploaded(const QString& instanceId, const QString& link)
{
    edit(instanceId, [link](CrashBook::Book& book) {
        if (!book.entries.isEmpty() && link.startsWith(QLatin1String("https://")))
            book.entries.first().link = link;
    });
}

#ifdef LAUNCHER_UI_DRIVER
void CrashWatch::lab(BaseInstance* instance)
{
    if (instance)
        read(instance);
}
#endif

}  // namespace Portal
