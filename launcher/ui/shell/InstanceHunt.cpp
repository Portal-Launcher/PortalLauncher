// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceHunt.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QtConcurrentRun>

#include <algorithm>

#include "BaseInstance.h"
#include "HuntWorlds.h"
#include "InstanceContent.h"
#include "InstanceItem.h"
#include "ShellLibrary.h"
#include "ShellNotice.h"
#include "ShellNull.h"
#include "crashfix/ModHold.h"
#include "crashfix/RunStage.h"
#include "logs/CrashAnalyzer.h"
#include "logs/GameLogText.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/mod/ModFolderModel.h"
#include "minecraft/mod/Resource.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

double now()
{
    return static_cast<double>(QDateTime::currentMSecsSinceEpoch());
}

QString plain(QString name)
{
    if (name.endsWith(QLatin1String(".disabled")))
        name.chop(9);
    return name;
}

QString tailOf(const QString& path, qint64 bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    if (file.size() > bytes)
        file.seek(file.size() - bytes);
    return gameLogText(file.readAll());
}

// Every file in the mods folder, by the name it has when switched on.
QSet<QString> filesIn(const QString& dir)
{
    QSet<QString> out;
    for (const QString& name : QDir(dir).entryList(QDir::Files | QDir::Hidden))
        out.insert(plain(name));
    return out;
}

// What a test run left behind, read off the GUI thread.
struct Outcome {
    bool crashed = false;
    // The game ended with an error code, and nothing else says that it crashed or that it was closed.
    bool endedBadly = false;
    int stage = 0;
    QList<CrashAnalyzer::Requirement> needs;
};

Outcome readOutcome(const QString& game, double since, bool flagged)
{
    Outcome out;
    const QString log = RunStage::logSince(QDir(game).filePath(QStringLiteral("logs/latest.log")), since, 1536 * 1024);
    out.stage = RunStage::reached(log);
    QString report;
    const QFileInfoList reports = QDir(QDir(game).filePath(QStringLiteral("crash-reports"))).entryInfoList({ QStringLiteral("crash-*.txt") }, QDir::Files, QDir::Time);
    if (!reports.isEmpty() && static_cast<double>(reports.first().lastModified().toMSecsSinceEpoch()) >= since)
        report = tailOf(reports.first().absoluteFilePath(), 512 * 1024);
    // Java's fatal error file: the newest one decides.
    const QFileInfoList fatals = QDir(game).entryInfoList({ QStringLiteral("hs_err_pid*.log") }, QDir::Files, QDir::Time);
    const bool fatal = !fatals.isEmpty() && static_cast<double>(fatals.first().lastModified().toMSecsSinceEpoch()) >= since;
    out.crashed = fatal || !report.isEmpty() || CrashAnalyzer::endsInError(log);
    // Some games end with an error code after a proper quit too; the game says "Stopping!" when the player closes it.
    out.endedBadly = flagged && !out.crashed && !log.contains(QLatin1String("Stopping!"));
    if (out.crashed || out.endedBadly) {
        for (const CrashAnalyzer::Finding& finding : CrashAnalyzer::analyze(log + QLatin1Char('\n') + report)) {
            if (finding.kind == QLatin1String("dependency"))
                out.needs += finding.requirements;
        }
    }
    return out;
}

QString flat(const QString& text)
{
    QString out;
    for (const QChar c : text.toLower()) {
        if (c.isLetterOrNumber())
            out.append(c);
    }
    return out;
}

}  // namespace

InstanceHunt::InstanceHunt(QObject* parent) : QObject(parent), m_worlds(new HuntWorlds(this))
{
    connect(m_worlds, &HuntWorlds::changed, this, &InstanceHunt::changed);
    // While a test runs its log is looked at now and then, to see it get past where the crash was.
    m_peek.setInterval(1500);
    connect(&m_peek, &QTimer::timeout, this, &InstanceHunt::peek);
}

InstanceHunt::~InstanceHunt()
{
    // Closing the launcher in the middle: the files go back now, and the journal stays as a search to pick up.
    // With the test game still open nothing can move; the journal says what is off, and they go back when it closes.
    if (m_live && m_item && m_item->instance()) {
        QString why;
        putBack(&why);
    }
    ModHold::setLive(m_root, false);
}

QString InstanceHunt::root() const
{
    return m_item && m_item->instance() ? QDir::cleanPath(m_item->instance()->instanceRoot()) : QString();
}

QString InstanceHunt::modsDir() const
{
    auto* minecraft = m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr;
    return minecraft ? minecraft->modsRoot() : QString();
}

void InstanceHunt::setInstance(InstanceItem* item)
{
    if (item == m_item)
        return;
    if (m_live) {
        // Another instance on the page: this one is put back and its search waits. With the test game still
        // open nothing can move; the journal says what is off, and they go back when the game closes.
        QString why;
        putBack(&why);
        leave(true);
    }
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    m_item = item;
    if (m_item)
        connect(m_item, &InstanceItem::activityChanged, this, &InstanceHunt::onActivity);
    readPaused();
    emit changed();
}

void InstanceHunt::setContent(InstanceContent* content)
{
    m_content = content;
}

void InstanceHunt::setCrash(const QVariantMap& crash)
{
    m_crash = crash;
}

int InstanceHunt::suspectCount() const
{
    int count = 0;
    if (m_content) {
        for (ContentItem* item : m_content->all()) {
            if (item->kind() == QLatin1String("mod") && item->enabled())
                count++;
        }
    }
    return count;
}

void InstanceHunt::readPaused()
{
    m_pausedTests = -1;
    m_pausedOf = 0;
    if (m_live || root().isEmpty() || ModHold::live(root()))
        return;
    const QJsonObject journal = ModHold::read(root());
    if (journal.isEmpty())
        return;
    const CrashHunt::State state = CrashHunt::fromJson(journal.value(QStringLiteral("state")).toObject());
    if (state.mods.isEmpty())
        return;
    m_pausedTests = state.tests;
    m_pausedOf = state.tests + CrashHunt::testsLeft(state);
}

bool InstanceHunt::write()
{
    if (!m_live)
        return true;
    QJsonArray baseline;
    for (const QString& file : std::as_const(m_baseline))
        baseline.append(file);
    QStringList off(m_off.cbegin(), m_off.cend());
    off.sort();
    return ModHold::write(m_root, QJsonObject{ { "formatVersion", 1 },
                                               { "instanceId", m_item ? m_item->instanceId() : QString() },
                                               { "startedAt", m_startedAt },
                                               { "crashStage", m_crashStage },
                                               { "applied", !off.isEmpty() },
                                               { "off", QJsonArray::fromStringList(off) },
                                               { "baseline", baseline },
                                               { "state", CrashHunt::toJson(m_state) } });
}

// Everything the search switched off goes back on. A mod somebody else switched off meanwhile stays off.
bool InstanceHunt::putBack(QString* why)
{
    if (m_off.isEmpty())
        return true;
    const QDir dir(modsDir());
    QStringList on;
    for (const CrashHunt::Mod& mod : m_state.mods) {
        if (m_off.contains(mod.file) || QFileInfo::exists(dir.filePath(mod.file)))
            on.append(mod.file);
    }
    return apply(on, why);
}

bool InstanceHunt::apply(const QStringList& on, QString* why)
{
    BaseInstance* inst = m_item ? m_item->instance() : nullptr;
    auto* minecraft = dynamic_cast<MinecraftInstance*>(inst);
    ModFolderModel* model = minecraft ? minecraft->loaderModList() : nullptr;
    if (!model) {
        *why = tr("The mods of this instance could not be read.");
        return false;
    }
    // The folder model asks in a dialog when the game is open; a search never switches under a running game.
    if (inst->isRunning()) {
        *why = tr("Close the game first.");
        return false;
    }
    QSet<QString> suspects;
    for (const CrashHunt::Mod& mod : m_state.mods)
        suspects.insert(mod.file);
    const QSet<QString> lit(on.begin(), on.end());
    const QDir dir(model->dir());
    // Written down before a single file moves: from here a closed launcher still knows what to put back.
    QSet<QString> off = m_off;
    for (const QString& file : std::as_const(suspects)) {
        if (!lit.contains(file) && QFileInfo::exists(dir.filePath(file)))
            off.insert(file);
    }
    if (off != m_off) {
        std::swap(off, m_off);
        if (!write()) {
            std::swap(off, m_off);
            *why = tr("The search could not be saved in the instance folder, so no mod was switched off. The disk may be full.");
            return false;
        }
    }
    // What is on disk decides, not what the model last read: it reads the folder again on its own after every
    // rename, and a read that started before a switch can land after it.
    QSet<QString> done;
    QModelIndexList up;
    QModelIndexList down;
    for (int row = 0; row < model->rowCount(); row++) {
        const Resource& resource = model->at(row);
        const QString file = plain(resource.internalId());
        if (!suspects.contains(file) || done.contains(file))
            continue;
        const bool onDisk = QFileInfo::exists(dir.filePath(file));
        const bool wanted = lit.contains(file);
        // The model's row is used when it agrees with the disk, so the Content tab's rows follow at once.
        if (resource.enabled() == onDisk && resource.fileinfo().exists()) {
            done.insert(file);
            if (onDisk != wanted)
                (wanted ? up : down).append(model->index(row, 0));
        }
    }
    // The base class on purpose: the mod model's own version asks questions in a dialog.
    bool ok = true;
    if (!down.isEmpty())
        ok = model->ResourceFolderModel::setResourceEnabled(down, EnableAction::DISABLE) && ok;
    if (!up.isEmpty())
        ok = model->ResourceFolderModel::setResourceEnabled(up, EnableAction::ENABLE) && ok;
    // Rows the model has not caught up with get the same rename it would make; it reads the folder after.
    bool renamed = false;
    for (const QString& file : std::as_const(suspects)) {
        if (done.contains(file))
            continue;
        const QString enabled = dir.filePath(file);
        const QString disabled = enabled + QStringLiteral(".disabled");
        const bool onDisk = QFileInfo::exists(enabled);
        const bool wanted = lit.contains(file);
        if (onDisk == wanted || (!onDisk && !QFileInfo::exists(disabled)))
            continue;
        ok = (wanted ? QFile::rename(disabled, enabled) : QFile::rename(enabled, disabled)) && ok;
        renamed = true;
    }
    if (renamed)
        model->update();
    // Checked on disk at the end: a test must never run with a set other than the one it says.
    for (const QString& file : std::as_const(suspects)) {
        const bool present = QFileInfo::exists(dir.filePath(file)) || QFileInfo::exists(dir.filePath(file) + QStringLiteral(".disabled"));
        if (present && QFileInfo::exists(dir.filePath(file)) != lit.contains(file))
            ok = false;
    }
    // What is still off, as the disk says it.
    const auto isBack = [&dir](const QString& file) {
        return QFileInfo::exists(dir.filePath(file)) || !QFileInfo::exists(dir.filePath(file) + QStringLiteral(".disabled"));
    };
    if (m_off.removeIf(isBack) > 0 && !write())
        qWarning() << "The search for a broken mod could not write down which mods are back on in" << m_root;
    if (!ok)
        *why = tr("Some files could not be renamed. They may be open in another program.");
    return ok;
}

bool InstanceHunt::unchanged(QString* what) const
{
    const QSet<QString> now = filesIn(modsDir());
    if (now == m_baseline)
        return true;
    QStringList came;
    QStringList went;
    for (const QString& file : now) {
        if (!m_baseline.contains(file))
            came.append(file);
    }
    for (const QString& file : m_baseline) {
        if (!now.contains(file))
            went.append(file);
    }
    came.sort(Qt::CaseInsensitive);
    went.sort(Qt::CaseInsensitive);
    QStringList parts;
    if (!came.isEmpty())
        parts.append(came.size() == 1 ? tr("%1 was added").arg(came.first()) : tr("%1 files were added").arg(came.size()));
    if (!went.isEmpty())
        parts.append(went.size() == 1 ? tr("%1 was removed").arg(went.first()) : tr("%1 files were removed").arg(went.size()));
    *what = parts.join(QLatin1String(", "));
    return false;
}

void InstanceHunt::goLive(const CrashHunt::State& state)
{
    m_state = state;
    m_live = true;
    m_root = root();
    m_off.clear();
    m_upAt = 0;
    ModHold::setLive(m_root, true);
    m_run++;
    m_reading = false;
    m_testing = false;
    m_up = false;
    m_seenPast = false;
    m_last.clear();
    m_ask.clear();
    m_note.clear();
    m_changed.clear();
    m_pausedTests = -1;
}

bool InstanceHunt::start(QString* why)
{
    if (m_live)
        return true;
    if (!m_item || !m_item->instance() || !m_content || m_content->loading()) {
        *why = tr("The mods are still being read.");
        return false;
    }
    if (m_item->running() || m_item->launching()) {
        *why = tr("Close the game first.");
        return false;
    }
    // An earlier search that was cut off: its mods go back on first, or they would not be among the suspects.
    if (ModHold::held(root())) {
        QStringList stuck;
        const ModHold::Answer answer = ModHold::settle(root(), modsDir(), false, &stuck);
        *why = answer == ModHold::Answer::Free ? tr("The mods an earlier search had switched off are back on and being read. Try again in a moment.")
                                               : ModHold::reason(answer, stuck);
        return false;
    }
    // The suspects are the mods on now; each with the mods it needs among them.
    QHash<QString, ContentItem*> byFileId;
    for (ContentItem* item : m_content->all())
        byFileId.insert(item->fileId(), item);
    QList<CrashHunt::Mod> mods;
    for (ContentItem* item : m_content->all()) {
        if (item->kind() != QLatin1String("mod") || !item->enabled())
            continue;
        CrashHunt::Mod mod;
        mod.file = item->resourceId();
        mod.name = item->name().isEmpty() ? item->fileName() : item->name();
        mod.version = item->version();
        for (const QString& fileId : item->ties().needs) {
            ContentItem* needed = byFileId.value(fileId);
            if (needed && needed->kind() == QLatin1String("mod") && needed->enabled())
                mod.needs.append(needed->resourceId());
        }
        mods.append(mod);
    }
    if (mods.size() < 2) {
        *why = tr("At least two mods have to be turned on.");
        return false;
    }
    goLive(CrashHunt::begin(mods));
    m_baseline = filesIn(modsDir());
    m_crashStage = m_crash.value(QStringLiteral("stage")).toInt();
    m_startedAt = now();
    if (!apply(CrashHunt::onNow(m_state), why)) {
        QString ignored;
        putBack(&ignored);
        leave(false);
        return false;
    }
    copyWorlds();
    emit changed();
    return true;
}

bool InstanceHunt::resume(QString* why)
{
    if (m_live)
        return true;
    if (!m_item || !m_item->instance() || m_item->running() || m_item->launching()) {
        *why = tr("Close the game first.");
        return false;
    }
    QStringList stuck;
    if (const ModHold::Answer answer = ModHold::settle(root(), modsDir(), false, &stuck); answer != ModHold::Answer::Free) {
        *why = ModHold::reason(answer, stuck);
        return false;
    }
    const QJsonObject journal = ModHold::read(root());
    const CrashHunt::State state = CrashHunt::fromJson(journal.value(QStringLiteral("state")).toObject());
    if (state.mods.isEmpty()) {
        forget();
        *why = tr("The unfinished search could not be read. Start a new one.");
        return false;
    }
    QSet<QString> baseline;
    for (const QJsonValue& v : journal.value(QStringLiteral("baseline")).toArray())
        baseline.insert(v.toString());
    // Everything the search had off is back on by now, so a suspect that is off was switched off by the player.
    const QDir mods(modsDir());
    const bool switchedOff = std::any_of(state.mods.cbegin(), state.mods.cend(), [&mods](const CrashHunt::Mod& mod) { return !QFileInfo::exists(mods.filePath(mod.file)); });
    if (switchedOff || filesIn(modsDir()) != baseline) {
        forget();
        *why = tr("The mods have changed since the search stopped. Start a new search.");
        return false;
    }
    goLive(state);
    m_baseline = baseline;
    m_crashStage = journal.value(QStringLiteral("crashStage")).toInt();
    m_startedAt = journal.value(QStringLiteral("startedAt")).toDouble();
    if (!CrashHunt::over(m_state) && !apply(CrashHunt::onNow(m_state), why)) {
        QString ignored;
        putBack(&ignored);
        leave(true);
        return false;
    }
    copyWorlds();
    emit changed();
    return true;
}

void InstanceHunt::play()
{
    if (!m_live || m_reading || CrashHunt::over(m_state) || !m_item || m_item->running() || m_item->launching() || !m_worlds->settled())
        return;
    QString what;
    if (!unchanged(&what)) {
        endChanged(what);
        return;
    }
    // A test never runs with a set other than the one shown: what an earlier step could not rename is tried again.
    QString why;
    if (!apply(CrashHunt::onNow(m_state), &why)) {
        m_note = why;
        emit changed();
        return;
    }
    m_note.clear();
    m_last.clear();
    m_ask.clear();
    // A test never pulls the owner's version of a shared pack or pushes this half of it to anybody.
    m_item->library()->launch(m_item, QVariantMap{ { "test", true } });
}

void InstanceHunt::onActivity()
{
    // Once it has ended there is nothing a run can tell it.
    if (!m_live || !m_item || CrashHunt::over(m_state) || !m_changed.isEmpty())
        return;
    const bool busy = m_item->running() || m_item->launching();
    if (busy && !m_testing) {
        // Any start of this instance while the search is on is a test of the set that is on.
        m_testing = true;
        // The one before is not waited for any more.
        m_run++;
        m_reading = false;
        m_up = false;
        m_seenPast = false;
        m_ask.clear();
        // From now on, not a moment before: the last test's report can be seconds old and must not count again.
        m_testStarted = now();
        if (m_item->instance())
            m_item->instance()->setCrashed(false);
        emit changed();
    }
    if (!m_testing)
        return;
    if (m_item->running()) {
        if (!m_up) {
            m_up = true;
            m_upAt = now();
            m_peek.start();
            emit changed();
        }
        return;
    }
    if (m_item->launching())
        return;
    if (!m_up) {
        // It never came up: not a test of anything.
        m_testing = false;
        if (m_item->launchEnd() == QLatin1String("failed"))
            m_note = tr("The game did not start. %1").arg(m_item->launchEndDetail());
        emit changed();
        return;
    }
    testEnded();
}

void InstanceHunt::peek()
{
    if (!m_live || !m_up || m_seenPast || !m_item || !m_item->instance()) {
        m_peek.stop();
        return;
    }
    const QString log = QDir(m_item->instance()->gameRoot()).filePath(QStringLiteral("logs/latest.log"));
    const int run = ++m_peekRun;
    QPointer<InstanceHunt> self(this);
    (void)QtConcurrent::run([self, log, run, since = m_testStarted] {
        const int stage = RunStage::reached(RunStage::logSince(log, since, 1536 * 1024));
        QMetaObject::invokeMethod(
            qApp,
            [self, stage, run] {
                if (!self || run != self->m_peekRun || !self->m_up || self->m_seenPast)
                    return;
                if (RunStage::past(self->m_crashStage, stage)) {
                    self->m_seenPast = true;
                    emit self->changed();
                }
            },
            Qt::QueuedConnection);
    });
}

void InstanceHunt::testEnded()
{
    m_testing = false;
    // Reading what the game left takes a moment. Until then nobody else answers for this test.
    m_reading = true;
    const int run = ++m_run;
    m_up = false;
    m_peek.stop();
    const QString game = m_item->instance()->gameRoot();
    const double since = m_testStarted;
    const bool flagged = m_item->instance()->hasCrashed();
    QPointer<InstanceHunt> self(this);
    emit changed();
    (void)QtConcurrent::run([self, game, since, flagged, run] {
        const Outcome outcome = readOutcome(game, since, flagged);
        QMetaObject::invokeMethod(
            qApp,
            [self, outcome, run] {
                if (!self || run != self->m_run)
                    return;
                self->m_reading = false;
                if (!self->m_live || CrashHunt::over(self->m_state))
                    return;
                QString what;
                if (!self->unchanged(&what)) {
                    self->endChanged(what);
                    return;
                }
                const bool gotPast = self->m_seenPast || RunStage::past(self->m_crashStage, outcome.stage);
                if (outcome.crashed || (outcome.endedBadly && !gotPast)) {
                    // A crash the search caused itself: a mod needs one that this test had off. Learnt, and the test is set up again.
                    QHash<QString, QString> fileOfId;
                    if (self->m_content) {
                        for (ContentItem* item : self->m_content->all()) {
                            if (item->kind() == QLatin1String("mod") && !item->modId().isEmpty())
                                fileOfId.insert(flat(item->modId()), item->resourceId());
                        }
                    }
                    const QStringList on = CrashHunt::onNow(self->m_state);
                    for (const CrashAnalyzer::Requirement& need : outcome.needs) {
                        const QString needy = fileOfId.value(flat(need.requesterId));
                        const QString needed = fileOfId.value(flat(need.id));
                        if (needy.isEmpty() || needed.isEmpty() || !on.contains(needy) || on.contains(needed))
                            continue;
                        CrashHunt::learn(self->m_state, needy, needed);
                        self->m_note = tr("%1 needs %2, which was off in that test, so the test didn't count. They'll be tested together from now on.")
                                           .arg(need.requesterName.isEmpty() ? need.requesterId : need.requesterName, need.name.isEmpty() ? need.id : need.name);
                        self->m_last.clear();
                        QString why;
                        if (!self->apply(CrashHunt::onNow(self->m_state), &why))
                            self->m_note = why;
                        self->keepAnswer();
                        emit self->changed();
                        return;
                    }
                    self->answer(true);
                    return;
                }
                // Past the point of the crash and then an error code: that could be another crash, so the player says.
                if (gotPast && !outcome.endedBadly) {
                    self->answer(false);
                    return;
                }
                // It closed without crashing, and nothing says it got past where it crashed: only the player knows.
                self->m_ask = QStringLiteral("ask");
                emit self->changed();
            },
            Qt::QueuedConnection);
    });
}

void InstanceHunt::keepAnswer()
{
    if (!write() && m_note.isEmpty())
        m_note = tr("That answer could not be saved in the instance folder. You can go on, but if Portal closes now, you'll have to answer it again.");
}

void InstanceHunt::answer(bool crashed)
{
    if (!m_live || CrashHunt::over(m_state) || m_testing || m_reading)
        return;
    CrashHunt::answer(m_state, crashed);
    m_last = crashed ? QStringLiteral("crashed") : QStringLiteral("worked");
    m_ask.clear();
    m_seenPast = false;
    QString why;
    if (CrashHunt::over(m_state)) {
        // Everything is back on while the player reads what was found; their choice comes after.
        if (!putBack(&why))
            m_note = why;
    } else if (!apply(CrashHunt::onNow(m_state), &why)) {
        // Said where the next test is set up, so nobody tests a set other than the one shown.
        m_note = why;
    }
    keepAnswer();
    emit changed();
}

void InstanceHunt::takeBack()
{
    if (!m_live || m_testing || m_reading || !CrashHunt::takeBack(m_state))
        return;
    m_last.clear();
    m_ask.clear();
    m_note.clear();
    QString why;
    if (!apply(CrashHunt::onNow(m_state), &why))
        m_note = why;
    keepAnswer();
    emit changed();
}

// A test is played until the game crashes, in whichever world it crashed: each is copied before anybody is asked to play.
void InstanceHunt::copyWorlds()
{
    if (auto* minecraft = dynamic_cast<MinecraftInstance*>(m_item->instance()); minecraft && !CrashHunt::over(m_state))
        m_worlds->copy(m_root, minecraft->worldDir());
}

void InstanceHunt::copyWorldsAgain()
{
    m_worlds->again();
}

void InstanceHunt::goWithoutCopy()
{
    m_worlds->goWithout();
}

void InstanceHunt::endChanged(const QString& what)
{
    // What was learnt was about files that are not all there any more. Everything that can be put back is.
    QString why;
    if (putBack(&why))
        QFile::remove(ModHold::journalOf(m_root));
    else
        m_note = why;
    m_changed = what;
    m_testing = false;
    m_reading = false;
    m_run++;
    m_peek.stop();
    ModHold::setLive(m_root, false);
    emit changed();
}

QVariantMap InstanceHunt::finish(const QString& offFile)
{
    if (!m_live)
        return {};
    QString why;
    if (!putBack(&why)) {
        say(QStringLiteral("warning"), tr("Not finished yet"), why);
        return {};
    }
    leave(false);
    if (offFile.isEmpty() || !m_content)
        return QVariantMap{ { "title", tr("Your mods are back the way they were") }, { "undo", false } };
    for (ContentItem* item : m_content->all()) {
        if (item->kind() == QLatin1String("mod") && item->resourceId() == offFile) {
            const QString name = item->name().isEmpty() ? item->fileName() : item->name();
            // Through the Content backend, so it is the one change in History and can be undone.
            m_content->setEnabled({ QVariant::fromValue(static_cast<QObject*>(item)) }, false);
            return QVariantMap{ { "title", tr("%1 is off").arg(name) }, { "detail", tr("Everything else is back the way it was.") }, { "undo", true } };
        }
    }
    return QVariantMap{ { "title", tr("Your mods are back the way they were") }, { "undo", false } };
}

void InstanceHunt::stop()
{
    if (!m_live && m_changed.isEmpty())
        return;
    if (m_live) {
        QString why;
        if (!putBack(&why)) {
            say(QStringLiteral("warning"), tr("The search is still running"), why);
            return;
        }
        const bool tested = m_state.tests > 0 && !CrashHunt::over(m_state);
        leave(false);
        if (tested)
            say(QStringLiteral("success"), tr("Your mods are back the way they were"), QString());
        return;
    }
    leave(false);
}

void InstanceHunt::pause()
{
    // A search that has ended, or whose files changed, has nothing to come back to.
    if (!m_live || CrashHunt::over(m_state) || !m_changed.isEmpty()) {
        stop();
        return;
    }
    if (m_testing || m_reading)
        return;
    QString why;
    if (!putBack(&why)) {
        say(QStringLiteral("warning"), tr("The search is still running"), why);
        return;
    }
    leave(true);
}

void InstanceHunt::forget()
{
    if (m_live)
        return;
    const QString r = root();
    if (!r.isEmpty()) {
        QStringList stuck;
        const ModHold::Answer answer = ModHold::settle(r, modsDir(), m_item->running(), &stuck);
        if (answer != ModHold::Answer::Free) {
            // The journal is all that knows what is off, so it stays until everything is back on.
            say(QStringLiteral("warning"), tr("The search is still running"), ModHold::reason(answer, stuck));
            return;
        }
        QFile::remove(ModHold::journalOf(r));
    }
    m_changed.clear();
    readPaused();
    emit changed();
}

void InstanceHunt::leave(bool keepJournal)
{
    // While a file is still off, the journal is what puts it back: it stays, whatever was asked.
    if (keepJournal || !m_off.isEmpty())
        write();
    else if (!m_root.isEmpty())
        QFile::remove(ModHold::journalOf(m_root));
    ModHold::setLive(m_root, false);
    m_worlds->drop();
    m_live = false;
    m_root.clear();
    m_off.clear();
    m_state = CrashHunt::State();
    m_testing = false;
    m_reading = false;
    m_run++;
    m_up = false;
    m_seenPast = false;
    m_last.clear();
    m_ask.clear();
    m_note.clear();
    m_changed.clear();
    m_peek.stop();
    readPaused();
    emit changed();
}

QStringList InstanceHunt::namesOf(const QStringList& files, int most) const
{
    QHash<QString, QString> names;
    for (const CrashHunt::Mod& mod : m_state.mods)
        names.insert(mod.file, mod.name);
    QStringList out;
    for (const QString& file : files) {
        out.append(names.value(file, file));
        if (most > 0 && out.size() >= most)
            break;
    }
    return out;
}

QVariant InstanceHunt::view() const
{
    if (!m_changed.isEmpty())
        return QVariantMap{ { "state", "changed" }, { "changed", m_changed }, { "note", m_note } };
    if (!m_live) {
        if (m_pausedTests >= 0)
            return QVariantMap{ { "state", "paused" }, { "round", m_pausedTests + 1 }, { "rounds", m_pausedOf } };
        return jsNull();
    }
    const bool over = CrashHunt::over(m_state);
    QString state;
    if (over)
        state = CrashHunt::phaseName(m_state.phase);
    else if (m_testing || m_reading)
        state = QStringLiteral("testing");
    else if (!m_ask.isEmpty())
        state = QStringLiteral("ask");
    else
        state = QStringLiteral("ready");

    // The suspects still in play: what is being searched, or the one being tried alone.
    int under = 0;
    if (m_state.phase == CrashHunt::Phase::Search || m_state.phase == CrashHunt::Phase::AllOn) {
        for (int i = m_state.lo; i < m_state.hi && i < m_state.order.size(); i++)
            under += static_cast<int>(m_state.units.value(m_state.order.at(i)).size());
    } else if (m_state.phase == CrashHunt::Phase::Confirm && m_state.hi >= 1) {
        under = static_cast<int>(m_state.units.value(m_state.order.at(m_state.hi - 1)).size());
    }
    const QStringList on = over ? QStringList() : CrashHunt::onNow(m_state);
    const QStringList off = over ? QStringList() : CrashHunt::offNow(m_state);

    QVariantList culprits;
    for (const QString& file : CrashHunt::culprits(m_state)) {
        QVariantMap row{ { "file", file } };
        for (const CrashHunt::Mod& mod : m_state.mods) {
            if (mod.file == file) {
                row.insert(QStringLiteral("name"), mod.name);
                row.insert(QStringLiteral("version"), mod.version);
            }
        }
        if (m_content) {
            for (ContentItem* item : m_content->all()) {
                if (item->kind() == QLatin1String("mod") && item->resourceId() == file) {
                    row.insert(QStringLiteral("fileId"), item->fileId());
                    row.insert(QStringLiteral("updateVersion"), item->updateVersion());
                    row.insert(QStringLiteral("source"), item->source());
                }
            }
        }
        culprits.append(row);
    }
    const QVariantMap first = culprits.isEmpty() ? QVariantMap() : culprits.first().toMap();
    return QVariantMap{
        { "state", state },
        { "phase", CrashHunt::phaseName(m_state.phase) },
        { "round", m_state.tests + 1 },
        { "rounds", m_state.tests + CrashHunt::testsLeft(m_state) },
        { "tests", m_state.tests },
        { "total", m_state.mods.size() },
        { "suspects", under },
        { "on", on.size() },
        { "off", off.size() },
        { "offNames", namesOf(off, 6) },
        // The mod tried alone in a confirming test, by name.
        { "tried", m_state.phase == CrashHunt::Phase::Confirm && m_state.hi >= 1 ? namesOf(m_state.units.value(m_state.order.at(m_state.hi - 1)), 3) : QStringList() },
        { "last", m_last },
        { "up", m_up },
        { "reading", m_reading },
        { "seenPast", m_seenPast },
        // Whether a test that gets further than the crash did can answer itself.
        { "detects", m_crashStage < RunStage::World },
        { "canTakeBack", !m_state.before.isEmpty() && !m_testing && !m_reading && !over },
        { "note", m_note },
        { "worlds", m_worlds->view() },
        { "culprits", culprits },
        { "culprit", first.value(QStringLiteral("name")).toString() },
        { "culpritVersion", first.value(QStringLiteral("version")).toString() },
        { "member", m_item && m_item->shareRole() == QLatin1String("member") },
        { "owner", m_item && m_item->shareRole() == QLatin1String("owner") },
    };
}

#ifdef LAUNCHER_UI_DRIVER
QVariantMap InstanceHunt::lab(const QVariantMap& command)
{
    if (!UiDriver::requested() || !m_item || !m_item->instance())
        return {};
    const QString what = command.value(QStringLiteral("what")).toString();
    if (what == QLatin1String("huntProbe"))
        return view().toMap();
    // Something else changing the mods folder while the search is on, the way an update landing would.
    if (what == QLatin1String("dropFile")) {
        QFile file(QDir(modsDir()).filePath(command.value(QStringLiteral("name")).toString()));
        if (file.open(QIODevice::WriteOnly))
            file.write(QByteArray(22, '\0'));
        return {};
    }
    if (what != QLatin1String("standin") || m_item->running() || m_item->launching() || (m_live && CrashHunt::over(m_state)))
        return {};
    // Plays the game's part: what it would load is what is on in the mods folder right now.
    QStringList loaded;
    for (const QString& name : QDir(modsDir()).entryList(QDir::Files)) {
        if (!name.endsWith(QLatin1String(".disabled")))
            loaded.append(name.toLower());
    }
    const auto isOn = [&loaded](const QString& part) {
        return std::any_of(loaded.begin(), loaded.end(), [&part](const QString& file) { return file.contains(part.toLower()); });
    };
    const QStringList crashWhen = command.value(QStringLiteral("crashWhen")).toStringList();
    const bool together = command.value(QStringLiteral("together")).toBool();
    int hits = 0;
    for (const QString& part : crashWhen)
        hits += isOn(part) ? 1 : 0;
    bool crash = !crashWhen.isEmpty() && (together ? hits == crashWhen.size() : hits > 0);
    // The player answering the question truthfully: what the game would have done with these files.
    if (command.value(QStringLiteral("answer")).toBool()) {
        answer(crash);
        return QVariantMap{ { "crash", crash } };
    }
    const QVariantMap missing = command.value(QStringLiteral("missing")).toMap();
    const bool needsMissing = !missing.isEmpty() && isOn(missing.value(QStringLiteral("needyFile")).toString()) && !isOn(missing.value(QStringLiteral("needsFile")).toString());
    crash = crash || needsMissing;

    const QString stageWord = command.value(QStringLiteral("stage")).toString();
    QStringList lines{ QStringLiteral("[main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.9"),
                       QStringLiteral("[main/INFO]: Loading %1 mods").arg(loaded.size()) };
    if (needsMissing) {
        lines << QStringLiteral("[main/ERROR]: Incompatible mods found!")
              << QStringLiteral("\t - Mod '%1' (%2) 1.0 requires any version of mod '%3' (%4), which is missing!")
                     .arg(missing.value(QStringLiteral("needyName")).toString(), missing.value(QStringLiteral("needyId")).toString(),
                          missing.value(QStringLiteral("needsName")).toString(), missing.value(QStringLiteral("needsId")).toString())
              << QStringLiteral("Exception in thread \"main\" java.lang.RuntimeException: Some of your mods are incompatible with the game or each other!");
    } else if (!crash) {
        lines << QStringLiteral("[Render thread/INFO]: Backend library: LWJGL version 3.3.3-snapshot");
        if (stageWord != QLatin1String("window"))
            lines << QStringLiteral("[Render thread/INFO]: Sound engine started");
        if (stageWord == QLatin1String("title") || stageWord == QLatin1String("world"))
            lines << QStringLiteral("[Render thread/INFO]: [portal] title-screen 21480");
        if (stageWord == QLatin1String("world"))
            lines << QStringLiteral("[Server thread/INFO]: Preparing spawn area: 0%");
        lines << QStringLiteral("[Render thread/INFO]: Stopping!");
    }
    const QString game = m_item->instance()->gameRoot();
    QPointer<InstanceItem> item(m_item);
    m_item->stageLaunch(QStringLiteral("preparing"), 0, QString());
    QTimer::singleShot(250, this, [item] {
        if (item)
            item->stageLaunch(QStringLiteral("running"), 0, QString());
    });
    QTimer::singleShot(900, this, [item, game, lines, crash, needsMissing] {
        if (!item || !item->instance())
            return;
        QDir(game).mkpath(QStringLiteral("logs"));
        QFile log(QDir(game).filePath(QStringLiteral("logs/latest.log")));
        if (log.open(QIODevice::WriteOnly | QIODevice::Truncate))
            log.write(lines.join(QLatin1Char('\n')).toUtf8() + '\n');
        log.close();
        if (crash && !needsMissing) {
            QDir(game).mkpath(QStringLiteral("crash-reports"));
            QFile report(QDir(game).filePath(QStringLiteral("crash-reports/crash-%1-client.txt").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH.mm.ss")))));
            if (report.open(QIODevice::WriteOnly))
                report.write("---- Minecraft Crash Report ----\nDescription: Rendering overlay\n\njava.lang.NullPointerException: Cannot invoke \"net.minecraft.class_1087.method_4709()\" because \"model\" is null\n");
        }
        item->instance()->setCrashed(crash);
        item->stageLaunch(QStringLiteral("closed"), 0, QString());
    });
    return QVariantMap{ { "crash", crash }, { "loaded", loaded.size() } };
}
#endif

}  // namespace Portal
