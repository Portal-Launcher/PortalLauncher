// SPDX-License-Identifier: GPL-3.0-only
#include "SelfUpdate.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QVersionNumber>

#include <algorithm>
#include <climits>
#include <utility>

#include "UpdateSettings.h"
#include "WhatsNew.h"

namespace SelfUpdate {

bool Port::complete(const QString& staging) const
{
    return QFileInfo(staging).isDir();
}

namespace {

// A background try that did not get through is tried again after this long.
constexpr qint64 kRetry = 30 * 60;
// Seconds a waiting Restart now, or "updated", waits for this start to open. Past that, StartupGuard has said what is wrong.
constexpr int kOpenWait = 120;
// Looks without the installer until it counts as closed (it is briefly gone when it starts itself again as the person),
// and until one that was never seen counts as not started.
constexpr int kInstallerClosed = 2;
constexpr int kInstallerNeverCame = 15;

QString bare(const QString& version)
{
    QString out = version.trimmed();
    if (out.startsWith(QLatin1Char('v')) || out.startsWith(QLatin1Char('V')))
        out.remove(0, 1);
    return out;
}

QString numbersOf(const QString& version)
{
    return bare(version).section(QLatin1Char('-'), 0, 0);
}

// Two tests of the same version to come: their names say nothing about which is newer.
bool besideEachOther(const QString& a, const QString& b)
{
    const QString one = testOf(a);
    const QString other = testOf(b);
    return !one.isEmpty() && !other.isEmpty() && one != other && !newer(numbersOf(a), numbersOf(b)) && !newer(numbersOf(b), numbersOf(a));
}

bool later(const Release& a, const Release& b)
{
    return besideEachOther(a.version, b.version) ? a.published > b.published : newer(a.version, b.version);
}

}  // namespace

bool newer(const QString& a, const QString& b)
{
    const QString left = bare(a);
    const QString right = bare(b);
    qsizetype leftEnd = 0;
    qsizetype rightEnd = 0;
    const QVersionNumber l = QVersionNumber::fromString(left, &leftEnd).normalized();
    const QVersionNumber r = QVersionNumber::fromString(right, &rightEnd).normalized();
    if (l.isNull() || r.isNull())
        return false;
    if (const int order = QVersionNumber::compare(l, r); order != 0)
        return order > 0;
    // The same numbers: a release is newer than its own previews ("2.2.0" after "2.2.0-beta2"),
    // and previews follow each other by the number at their end.
    const QString leftTail = left.mid(leftEnd);
    const QString rightTail = right.mid(rightEnd);
    if (leftTail.isEmpty() || rightTail.isEmpty())
        return leftTail.isEmpty() && !rightTail.isEmpty();
    static const QRegularExpression s_number(QStringLiteral("(\\d+)$"));
    const auto lm = s_number.match(leftTail);
    const auto rm = s_number.match(rightTail);
    const QString leftWord = lm.hasMatch() ? leftTail.left(lm.capturedStart()) : leftTail;
    const QString rightWord = rm.hasMatch() ? rightTail.left(rm.capturedStart()) : rightTail;
    if (leftWord != rightWord)
        return leftWord.compare(rightWord, Qt::CaseInsensitive) > 0;
    return (lm.hasMatch() ? lm.captured(1).toLongLong() : 0) > (rm.hasMatch() ? rm.captured(1).toLongLong() : 0);
}

QString pageOf(const QString& notesBase, const QString& version)
{
    static const QRegularExpression plain(QStringLiteral("^[0-9]+(\\.[0-9]+){0,3}(-[0-9A-Za-z]+([.-][0-9A-Za-z]+)*)?\\z"));
    if (!notesBase.startsWith(QLatin1String("https://github.com/")) || version.size() > 40 || !plain.match(version).hasMatch())
        return {};
    return notesBase + version;
}

QString testOf(const QString& version)
{
    static const QRegularExpression s_test(QStringLiteral("^\\d+(?:\\.\\d+)*-([a-z]+)\\.?\\d*$"));
    return s_test.match(bare(version)).captured(1);
}

QString summaryOf(const QString& notes)
{
    // Release notes are Markdown: headings, lists and the generated sha256 comment are no summary.
    QString text = notes;
    text.remove(QRegularExpression(QStringLiteral("<!--.*?-->"), QRegularExpression::DotMatchesEverythingOption));
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    const QStringList blocks = text.split(QRegularExpression(QStringLiteral("\\n\\s*\\n")), Qt::SkipEmptyParts);
    for (const QString& block : blocks) {
        QString plain = block.trimmed();
        if (plain.startsWith(QLatin1Char('#')))
            continue;
        static const QRegularExpression s_bullet(QStringLiteral("(?m)^\\s*[-*+]\\s+"));
        static const QRegularExpression s_marks(QStringLiteral("[*_`]+"));
        static const QRegularExpression s_link(QStringLiteral("\\[([^\\]]*)\\]\\([^)]*\\)"));
        plain.replace(s_link, QStringLiteral("\\1"));
        plain.replace(s_bullet, QString());
        plain.remove(s_marks);
        plain = plain.simplified();
        if (!plain.isEmpty())
            return plain.length() > 280 ? plain.left(277).trimmed() + QChar(0x2026) : plain;
    }
    return {};
}

Flow::Flow(UpdateSettings* settings, Port* port, Places places, QObject* parent)
    : QObject(parent), m_settings(settings), m_port(port), m_places(std::move(places)), m_tester(m_places.tester), m_picked(m_places.picked)
{
    m_whatsNew = std::make_unique<WhatsNew>(m_places.cacheFile.isEmpty() ? QString() : QFileInfo(m_places.cacheFile).absoluteDir().filePath(QStringLiteral("whatsnew.json")));
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] { check(false); });
    m_openTimer.setInterval(1000);
    connect(&m_openTimer, &QTimer::timeout, this, [this] {
        if (opened())
            wasOpened();
        else if (++m_openTicks == kOpenWait)
            m_openTimer.setInterval(5000);  // a slow start: StartupGuard says what is wrong, and this keeps watching, gently
    });
    connect(&m_installerTimer, &QTimer::timeout, this, &Flow::lookForInstaller);
}

Flow::~Flow() = default;

QString Flow::stateName() const
{
    switch (m_state) {
        case State::Idle:
            return QStringLiteral("idle");
        case State::Checking:
            return QStringLiteral("checking");
        case State::Current:
            return QStringLiteral("current");
        case State::Out:
            return QStringLiteral("out");
        case State::Fetching:
            return QStringLiteral("fetching");
        case State::Ready:
            return QStringLiteral("ready");
        case State::Pinned:
            return QStringLiteral("pinned");
        case State::Failed:
            return QStringLiteral("failed");
        case State::Unopened:
            return QStringLiteral("unopened");
    }
    return QStringLiteral("idle");
}

Flow::Way Flow::way() const
{
    if (!m_places.helper.isEmpty() && m_port->exists(m_places.helper))
        return Way::Helper;
    if (!m_places.prismUpdater.isEmpty() && m_port->exists(m_places.prismUpdater))
        return Way::OldUpdater;
    return Way::None;
}

qint64 Flow::lastCheck() const
{
    return m_settings->lastCheck();
}

QString Flow::stagingFor(const QString& version) const
{
    return QDir(m_places.stagingRoot).filePath(version);
}

bool Flow::goingBack() const
{
    // Only a way back chosen here: a version pinned in the installer is the installer's to put in.
    const QString pinned = m_settings->pinned();
    return !m_goBackTo.isEmpty() && bare(pinned) == bare(m_goBackTo) && bare(pinned) != bare(m_places.running);
}

bool Flow::wanted(const Release& release) const
{
    if (!m_settings->pinned().isEmpty())
        return goingBack() && bare(release.version) == bare(m_settings->pinned());
    return ahead(release);
}

bool Flow::ahead(const Release& release) const
{
    if (!besideEachOther(release.version, m_places.running))
        return newer(release.version, m_places.running);
    // Over to another test: the one that runs is no longer followed, or the other came out after it.
    return !taken(m_places.running) || m_runningPublished.isEmpty() || release.published > m_runningPublished;
}

bool Flow::early() const
{
    return m_tester && m_settings->channel() == QLatin1String("beta");
}

bool Flow::taken(const QString& version) const
{
    const QString test = testOf(version);
    return test.isEmpty() || (early() && (m_picked.isEmpty() || m_picked.contains(test)));
}

QString Flow::track() const
{
    return !early() ? QStringLiteral("stable") : (QStringList{ QStringLiteral("beta") } + m_picked).join(QLatin1Char(' '));
}

void Flow::setTester(bool on)
{
    if (m_tester == on)
        return;
    m_tester = on;
    if (!on)
        m_tests.clear();
    settingsChanged();
    // Which tests there are is shown before one is chosen.
    if (on && !early()) {
        m_lookAgain = m_checking;
        check(false);
    }
}

void Flow::follow(const QStringList& tests)
{
    QStringList picked = tests;
    picked.removeDuplicates();
    picked.sort();
    if (m_picked == picked)
        return;
    m_picked = picked;
    settingsChanged();
}

bool Flow::opened() const
{
    const QString state = m_port->startup();
    return state.isEmpty() || state == QLatin1String("open");
}

void Flow::watchOpen()
{
    if (opened()) {
        wasOpened();
        return;
    }
    m_openTicks = 0;
    m_openTimer.setInterval(1000);
    m_openTimer.start();
}

void Flow::wasOpened()
{
    m_openTimer.stop();
    if (m_sayUpdated) {
        // The new version is open: only now is it true that it updated.
        m_sayUpdated = false;
        writeApplied({}, {}, 0);
        if (!m_wentBack)
            m_whatsNew->went(m_backTo, m_places.running);
        emit changed();
        emit announce(QStringLiteral("updated"));
    }
    if (m_sayNotIn) {
        m_sayNotIn = false;
        emit announce(QStringLiteral("notin"));
    }
    if (m_sayReady) {
        m_sayReady = false;
        if (m_state == State::Ready)
            tell(QStringLiteral("ready"));
    }
    if (m_restartArmed && m_game == Game::None)
        armedGo();
}

void Flow::readApplied()
{
    if (m_places.cacheFile.isEmpty() || !QFileInfo::exists(m_places.cacheFile))
        return;
    QSettings cache(m_places.cacheFile, QSettings::IniFormat);
    cache.beginGroup(QStringLiteral("portal"));
    const QString from = cache.value(QStringLiteral("applied_from")).toString();
    const QString to = cache.value(QStringLiteral("applied_to")).toString();
    const int starts = cache.value(QStringLiteral("applied_starts")).toInt();
    m_wentBack = cache.value(QStringLiteral("applied_back")).toBool();
    m_goBackTo = cache.value(QStringLiteral("going_back")).toString();
    const qint64 appliedPid = cache.value(QStringLiteral("applied_pid")).toLongLong();
    const qint64 appliedAt = cache.value(QStringLiteral("applied_at")).toLongLong();
    m_notIn = cache.value(QStringLiteral("not_in")).toString();
    m_repaired = cache.value(QStringLiteral("not_in_repaired")).toBool();
    if (!m_notIn.isEmpty() && bare(m_notIn) == bare(m_places.running)) {
        // It went in after all.
        m_notIn.clear();
        m_repaired = false;
        cache.remove(QStringLiteral("not_in"));
        cache.remove(QStringLiteral("not_in_repaired"));
    }
    if (!m_goBackTo.isEmpty() && !goingBack()) {
        // There now, or the pin moved on: the way back is done.
        m_goBackTo.clear();
        cache.remove(QStringLiteral("going_back"));
    }
    cache.endGroup();
    if (to.isEmpty())
        return;
    if (bare(to) != bare(m_places.running)) {
        writeApplied({}, {}, 0);
        // PortalUpdate.exe says why (tools/dev/INSTALLER.md): 13, undone; 14, not undone, so the installer repaired
        // it. 3 (you closed its window while it waited, or Portal was open) and 4 (the installer was at work) tried
        // nothing, so it goes in at the next close as if never handed over. Without a code, another version came some
        // other way.
        const int code = appliedPid > 0 ? m_port->applyExit(appliedPid, to, appliedAt) : -1;
        if (code > 0 && code != 3 && code != 4) {
            writeNotIn(to, code == 14);
            m_sayNotIn = true;
        }
        return;
    }
    // A way back keeps no `from`: going back never offers to go "back" to the version that did not open.
    if (starts > 0 && !from.isEmpty()) {
        // A start of this version began before and never opened.
        m_unopened = true;
        m_backTo = from;
        writeApplied(from, to, starts + 1, m_wentBack);
        return;
    }
    writeApplied(from, to, starts + 1, m_wentBack);
    m_backTo = from;  // said in "updated"; going back is offered only when Unopened
    m_sayUpdated = true;
}

void Flow::writeApplied(const QString& from, const QString& to, int starts, bool back)
{
    if (m_places.cacheFile.isEmpty())
        return;
    QSettings cache(m_places.cacheFile, QSettings::IniFormat);
    cache.beginGroup(QStringLiteral("portal"));
    if (to.isEmpty()) {
        cache.remove(QStringLiteral("applied_from"));
        cache.remove(QStringLiteral("applied_to"));
        cache.remove(QStringLiteral("applied_starts"));
        cache.remove(QStringLiteral("applied_back"));
        cache.remove(QStringLiteral("applied_pid"));
        cache.remove(QStringLiteral("applied_at"));
        return;
    }
    cache.setValue(QStringLiteral("applied_from"), from);
    cache.setValue(QStringLiteral("applied_to"), to);
    cache.setValue(QStringLiteral("applied_starts"), starts);
    cache.setValue(QStringLiteral("applied_back"), back);
    if (starts == 0) {
        cache.setValue(QStringLiteral("applied_pid"), m_places.pid);
        cache.setValue(QStringLiteral("applied_at"), m_port->now());
    }
}

void Flow::goBack()
{
    if (m_state != State::Unopened || m_backTo.isEmpty())
        return;
    m_unopened = false;
    writeApplied({}, {}, 0);
    m_goBackTo = m_backTo;
    if (!m_places.cacheFile.isEmpty()) {
        QSettings cache(m_places.cacheFile, QSettings::IniFormat);
        cache.setValue(QStringLiteral("portal/going_back"), m_goBackTo);
    }
    // Pinned, so it stays there until a fixed version is chosen; settingsChanged fetches it.
    m_settings->setPinned(m_backTo);
}

void Flow::keep()
{
    if (m_state != State::Unopened)
        return;
    m_unopened = false;
    m_backTo.clear();
    writeApplied({}, {}, 0);
    m_release = {};
    decide();
    schedule(m_places.startDelayMs / 1000);
}

void Flow::set(State state)
{
    m_state = state;
    emit changed();
}

void Flow::begin()
{
    m_lastAuto = m_settings->autoUpdate();
    m_lastPinned = m_settings->pinned();
    m_lastTrack = track();
    connect(m_settings, &UpdateSettings::changed, this, &Flow::settingsChanged);
    if (way() == Way::None)
        return;

    readApplied();
    // An update that came some other way, from the installer or by hand, is news as well.
    if (!m_unopened)
        m_whatsNew->ran(m_places.running, !m_sayUpdated && !m_wentBack);
    if (m_unopened) {
        // Nothing else is fetched or said until you choose: go back, or keep it. Nothing goes from a start that
        // is not open either.
        set(State::Unopened);
        watchOpen();
        return;
    }
    if (m_sayUpdated || m_sayNotIn)
        watchOpen();
    readCache();
    if (readStaged()) {
        // It waits since an earlier start: said again, unless this start already says why it didn't go in.
        set(State::Ready);
        m_sayReady = !m_sayNotIn;
        watchOpen();
        if (tester())
            schedule(m_places.startDelayMs / 1000);
        return;
    }
    // Chosen on purpose: said at once. The check still runs, to say whether something newer is out.
    if (!m_settings->pinned().isEmpty() && !goingBack())
        set(State::Pinned);
    const qint64 now = m_port->now();
    const qint64 last = m_settings->lastCheck();
    // Every start looks, so a version that came out since the last look is not missed until hours later.
    // A tester's look also says which tests there are, and that is not kept.
    if (tester() || now - last >= kJustChecked || last > now) {
        schedule(m_places.startDelayMs / 1000);
        return;
    }
    // Checked a moment ago, here or by the installer: what was found then still holds. The
    // installer checks as it installs, so after it there is nothing newer than what runs.
    if (m_cacheCheckedAt >= last - 60 && m_release.valid() && ahead(m_release)) {
        decide();
    } else {
        m_release = {};
        decide();
    }
    schedule(last + kInterval - now);
}

void Flow::schedule(qint64 inSeconds)
{
    const qint64 ms = std::clamp<qint64>(inSeconds * 1000, 1000, INT_MAX);
    m_timer.start(static_cast<int>(ms));
}

void Flow::check(bool byHand)
{
    if (m_checking || way() == Way::None)
        return;
    // A fetch that is being stopped comes back first.
    if (m_staging) {
        m_checkWaiting = true;
        return;
    }
    // A staged update goes in first; what came after it is looked for once it is in. A tester is still shown which
    // tests there are.
    if (m_stagedReady && !byHand && !tester())
        return;
    // Never while a game starts, and nothing by itself while one runs.
    if (m_game == Game::Launching || (m_game == Game::Running && !byHand)) {
        m_checkWaiting = true;
        return;
    }
    m_checkWaiting = false;
    m_checking = true;
    m_checkByHand = byHand;
    // A retry nobody asked for leaves what went wrong said until it has an answer.
    if (byHand)
        m_error.clear();
    if (byHand || m_state == State::Idle)
        set(State::Checking);
    // A tester who takes finished versions only is still shown which tests there are; the old updater names one version.
    m_port->releases(early() || (m_tester && way() == Way::Helper),
                     [this](const QList<Release>& releases, const QString& error) { found(releases, error); });
}

void Flow::found(const QList<Release>& releases, const QString& error)
{
    m_checking = false;
    if (std::exchange(m_lookAgain, false)) {
        check(m_checkByHand);
        return;
    }
    if (!error.isEmpty()) {
        m_error = error;
        schedule(kRetry);
        if (m_stagedReady) {
            // The update that waits is still whole: it stays ready, with what went wrong beside it.
            decide();
        } else if (m_checkByHand) {
            set(State::Failed);
        } else if (m_state == State::Checking) {
            // Nobody asked: what was known before stands.
            if (m_release.valid())
                decide();
            else
                set(State::Idle);
        } else if (m_paused && m_game == Game::None) {
            // A fetch held for a game goes on with what was known.
            decide();
        } else {
            emit changed();
        }
        return;
    }
    const qint64 now = m_port->now();
    m_settings->setLastCheck(now);
    m_cacheCheckedAt = now;
    Release best;
    findTests(releases);
    m_lookedFor = m_settings->pinned();
    m_whatsNew->learn(releases, early() || m_places.running.contains(QLatin1Char('-')));
    for (const Release& r : releases) {
        if (bare(r.version) == bare(m_places.running))
            m_runningPublished = r.published;
    }
    for (const Release& r : releases) {
        if (goingBack()) {
            // Back to the pinned version, whatever its channel.
            if (wanted(r))
                best = r;
            continue;
        }
        // one that GitHub calls early without a test's name goes with every early version
        if (!taken(r.version) || (r.prerelease && !early()))
            continue;
        if (ahead(r) && (!best.valid() || later(r, best)))
            best = r;
    }
    // A newer release than the one staged replaces it only once that one went in.
    if (!m_stagedReady) {
        if (best.version != m_release.version)
            m_requested = false;
        m_release = best;
    }
    writeCache();
    schedule(kInterval);
    decide();
}

// The newest of every test, newest first. A test ends with a finished version that is newer than all of it.
void Flow::findTests(const QList<Release>& releases)
{
    m_tests.clear();
    if (!m_tester)
        return;
    QString finished;
    for (const Release& r : releases) {
        if (testOf(r.version).isEmpty() && !r.prerelease && (finished.isEmpty() || newer(r.version, finished)))
            finished = r.version;
    }
    for (const Release& r : releases) {
        const QString test = testOf(r.version);
        if (test.isEmpty() || (!finished.isEmpty() && newer(finished, r.version)))
            continue;
        const auto same = std::find_if(m_tests.begin(), m_tests.end(), [&test](const Release& one) { return testOf(one.version) == test; });
        if (same == m_tests.end())
            m_tests.append(r);
        else if (newer(r.version, same->version))
            *same = r;
    }
    std::stable_sort(m_tests.begin(), m_tests.end(), [](const Release& a, const Release& b) { return a.published > b.published; });
}

void Flow::decide()
{
    if (m_unopened) {
        set(State::Unopened);
        return;
    }
    // A staged version Portal no longer wants (back to updates while going back, or the other way) goes.
    if (m_stagedReady && !wanted(m_release)) {
        dropStaged();
        m_release = {};
    }
    if (goingBack() && way() == Way::Helper) {
        // Pinned to the version before: it is fetched like an update asked for, and goes in with Restart now.
        const QString pinned = m_settings->pinned();
        if (m_stagedReady && bare(m_release.version) == bare(pinned)) {
            set(State::Ready);
            return;
        }
        if (m_staging && bare(m_release.version) != bare(pinned)) {
            m_paused = false;
            m_port->stop();
        }
        if (m_stagedReady)
            dropStaged();
        if (bare(m_release.version) != bare(pinned)) {
            if (m_lookedFor == pinned && !m_checking) {
                m_error = tr("Portal %1 is not among the releases any more.").arg(pinned);
                set(State::Failed);
                return;
            }
            m_release = {};
            check(true);
            return;
        }
        if (m_staging) {
            set(State::Fetching);
            return;
        }
        m_requested = true;
        stageNow(false);
        return;
    }
    if (!m_settings->pinned().isEmpty()) {
        if (m_staging) {
            m_paused = false;
            m_port->stop();
        }
        if (m_stagedReady)
            dropStaged();
        m_restartArmed = false;
        set(State::Pinned);
        return;
    }
    if (m_stagedReady) {
        set(State::Ready);
        return;
    }
    if (!m_release.valid()) {
        set(m_state == State::Failed && !m_error.isEmpty() ? State::Failed : State::Current);
        return;
    }
    if (m_staging) {
        set(State::Fetching);
        return;
    }
    if (way() == Way::Helper && (m_settings->autoUpdate() || m_requested)) {
        const bool background = !m_requested;
        // A fetch nobody waits on keeps out of a game's way; one asked for only out of its start.
        const bool held = background ? m_game != Game::None : m_game == Game::Launching;
        if (held) {
            m_paused = true;
            set(State::Fetching);
            return;
        }
        stageNow(background);
        return;
    }
    set(State::Out);
    tell(QStringLiteral("out"));
}

void Flow::stageNow(bool background)
{
    m_staging = true;
    m_stagingBackground = background;
    m_paused = false;
    m_error.clear();
    m_progress = Progress{};
    set(State::Fetching);
    const QString version = m_release.version;
    m_port->stage(
        m_release, stagingFor(version), background,
        [this](const Progress& progress) {
            m_progress = progress;
            emit changed();
        },
        [this](const QString& error, bool stopped) { staged(error, stopped); });
}

void Flow::staged(const QString& error, bool stopped)
{
    m_staging = false;
    if (stopped) {
        if (m_checkWaiting && m_game == Game::None) {
            check(true);
            return;
        }
        decide();
        return;
    }
    if (!error.isEmpty()) {
        m_error = error;
        if (m_requested) {
            // Asked for: it says what went wrong and waits for Update to be pressed again.
            m_requested = false;
            set(State::Failed);
        } else {
            // Nobody waits on a background fetch. The notice offers Update, and it tries again later.
            set(State::Out);
            schedule(kRetry);
        }
        return;
    }
    m_stagedReady = true;
    writeStaged();
    set(State::Ready);
    tell(QStringLiteral("ready"));
}

void Flow::fetch()
{
    if (m_state != State::Out && m_state != State::Failed)
        return;
    if (!m_release.valid()) {
        check(true);
        return;
    }
    switch (way()) {
        case Way::Helper:
            m_requested = true;
            decide();
            break;
        case Way::OldUpdater:
            // The old updater downloads the whole version itself, with Portal closed.
            if (m_game != Game::None) {
                m_restartArmed = true;
                emit changed();
            } else {
                handOverToOldUpdater();
            }
            break;
        case Way::None:
            break;
    }
}

void Flow::restartNow()
{
    if (m_state != State::Ready)
        return;
    if (m_game != Game::None || !opened()) {
        // Waits for the game to close, or for Portal to finish starting.
        m_restartArmed = true;
        emit changed();
        if (!opened())
            watchOpen();
        return;
    }
    // Asked for again by hand: what went wrong last time is not said any more.
    if (!m_notIn.isEmpty() && bare(m_notIn) == bare(m_release.version))
        writeNotIn({}, false);
    handOver(true);
}

void Flow::stopFetch()
{
    if (m_state != State::Fetching || !m_requested)
        return;
    // Asked for, and taken back: it waits for Update again. What was checked is kept.
    m_requested = false;
    m_paused = false;
    if (m_staging)
        m_port->stop();  // staged() then says it stopped, and decide() says it is out
    else
        decide();
}

void Flow::leave()
{
    // The installer takes over the install: nothing goes in from here, now or on close.
    m_handedOver = true;
    m_leftToInstaller = true;
    m_restartArmed = false;
    m_installerSeen = false;
    m_installerAway = 0;
    m_installerTimer.start(m_places.installerLookMs);
    emit changed();
}

void Flow::lookForInstaller()
{
    if (m_port->installerOpen()) {
        m_installerSeen = true;
        m_installerAway = 0;
        return;
    }
    if (++m_installerAway < (m_installerSeen ? kInstallerClosed : kInstallerNeverCame))
        return;
    // Closed, and Portal is still the version it was: updates are this launcher's again.
    m_installerTimer.stop();
    m_handedOver = false;
    m_leftToInstaller = false;
    lostStaged(true);
    emit changed();
}

bool Flow::lostStaged(bool lookAgain)
{
    // The installer takes every staged update away when it is done, and leaves Portal open when it had nothing to change.
    if (!m_stagedReady || m_port->complete(stagingFor(m_release.version)))
        return false;
    dropStaged();
    if (lookAgain) {
        check(true);
        if (!m_checking)
            decide();
    }
    return true;
}

void Flow::cancelRestart()
{
    if (!m_restartArmed)
        return;
    m_restartArmed = false;
    emit changed();
}

void Flow::unpin()
{
    m_settings->setPinned(QString());
    check(true);
}

void Flow::setGame(Game game)
{
    if (game == m_game)
        return;
    m_game = game;
    if (game != Game::None) {
        if (m_staging && (m_stagingBackground || game == Game::Launching)) {
            m_paused = true;
            m_port->stop();
        }
        emit changed();
        return;
    }
    if (m_restartArmed) {
        armedGo();
        return;
    }
    if (m_checkWaiting) {
        check(false);
        return;
    }
    if (m_paused || m_state == State::Fetching) {
        decide();
        return;
    }
    emit changed();
}

void Flow::armedGo()
{
    m_restartArmed = false;
    if (goesIn())
        handOver(true);
    else if (way() == Way::OldUpdater && m_release.valid())
        handOverToOldUpdater();
    else
        emit changed();
}

void Flow::settingsChanged()
{
    const bool autoOn = m_settings->autoUpdate();
    const QString pinned = m_settings->pinned();
    const QString track = this->track();
    const bool autoMoved = autoOn != m_lastAuto;
    const bool pinMoved = pinned != m_lastPinned;
    const bool trackMoved = track != m_lastTrack;
    m_lastAuto = autoOn;
    m_lastPinned = pinned;
    m_lastTrack = track;

    if (trackMoved) {
        // What was found, and an early version that was staged, belong to what was followed before.
        if (m_staging) {
            m_paused = false;
            m_port->stop();
        }
        if (m_stagedReady && !goingBack() && !(taken(m_release.version) && wanted(m_release)))
            dropStaged();
        if (!m_stagedReady) {
            m_release = {};
            m_requested = false;
        }
        writeCache();
    }
    if (autoMoved && !autoOn && !m_requested && (m_staging || m_paused)) {
        // Off: Portal tells you and waits. What was fetched so far is kept for later.
        m_paused = false;
        if (m_staging)
            m_port->stop();
    }
    // Back to updates, or another test: what is newest is looked for again before anything is
    // fetched. A pin, or the switch, moves what is known at once.
    const bool lookAgain = trackMoved || (pinMoved && pinned.isEmpty());
    if (lookAgain) {
        m_lookAgain = m_checking;
        check(true);
    }
    if ((pinMoved || autoMoved || lookAgain) && !m_checking)
        decide();
    emit changed();
}

void Flow::stay()
{
    m_restartAtClose = false;
}

bool Flow::leftForClose(bool atClose)
{
    if (atClose || !m_port->closeWaits())
        return false;
    m_restartAtClose = true;
    m_port->quit();
    return true;
}

bool Flow::handOver(bool relaunch, bool atClose)
{
    // Never while Portal is still starting: a hand-over then could leave nothing open.
    if (m_handedOver || way() != Way::Helper || !m_stagedReady || !opened())
        return false;
    // With Portal closing for a restart it is handed over all the same: PortalUpdate.exe then opens Portal again.
    if (!atClose && lostStaged(relaunch))
        return false;
    if (relaunch && leftForClose(atClose))
        return true;
    QStringList args{ QStringLiteral("--apply"), QDir::toNativeSeparators(stagingFor(m_release.version)), QStringLiteral("--pid"),
                      QString::number(m_places.pid) };
    if (relaunch)
        args.append(QStringLiteral("--relaunch"));
    writeWords(stagingFor(m_release.version));
    m_lastStart = QStringList{ m_places.helper } + args;
    if (!m_port->start(m_places.helper, args)) {
        m_error = tr("The update could not be started.");
        emit changed();
        return false;
    }
    m_handedOver = true;
    const bool back = goingBack();
    writeApplied(back ? QString() : m_places.running, m_release.version, 0, back);
    emit changed();
    if (relaunch && !atClose)
        m_port->quit();
    return true;
}

bool Flow::handOverToOldUpdater(bool atClose)
{
    if (m_handedOver || !m_release.valid() || !opened())
        return false;
    if (leftForClose(atClose))
        return true;
    QStringList args{ QStringLiteral("--dir"), QDir::toNativeSeparators(m_places.dataDir), QStringLiteral("--install-version"),
                      m_release.version };
    if (early())
        args.append(QStringLiteral("--pre-release"));
    m_lastStart = QStringList{ m_places.prismUpdater } + args;
    if (!m_port->start(m_places.prismUpdater, args)) {
        m_error = tr("The updater could not be started.");
        set(State::Failed);
        return false;
    }
    m_handedOver = true;
    writeApplied(m_places.running, m_release.version, 0);
    emit changed();
    if (!atClose)
        m_port->quit();
    return true;
}

void Flow::closing()
{
    const bool restart = m_restartAtClose;
    m_restartAtClose = false;
    if (m_handedOver || m_game != Game::None)
        return;
    // Restart now was pressed, and Portal asked about a download before it closed.
    if (restart && !m_port->sessionEnding()) {
        if (goesIn())
            handOver(true, true);
        else if (way() == Way::OldUpdater)
            handOverToOldUpdater(true);
        return;
    }
    if (!goesIn())
        return;
    // With Auto off it waits to be asked, unless Update was pressed for it.
    if (!m_settings->autoUpdate() && !m_requested)
        return;
    // A version that did not go in last time goes in again only when asked: never a try at every close.
    if (!m_notIn.isEmpty() && bare(m_notIn) == bare(m_release.version))
        return;
    // Closing because Windows is logging off or shutting down: it would be cut off half way. It stays staged
    // and goes in at the next close.
    if (m_port->sessionEnding())
        return;
    // The installer is open, and may be closing Portal to change this install itself. The update goes in at the next
    // close, if it is still wanted then.
    if (m_port->installerOpen())
        return;
    handOver(false);
}

void Flow::writeNotIn(const QString& version, bool repaired)
{
    m_notIn = version;
    m_repaired = !version.isEmpty() && repaired;
    if (m_places.cacheFile.isEmpty())
        return;
    QSettings cache(m_places.cacheFile, QSettings::IniFormat);
    cache.beginGroup(QStringLiteral("portal"));
    if (version.isEmpty()) {
        cache.remove(QStringLiteral("not_in"));
        cache.remove(QStringLiteral("not_in_repaired"));
    } else {
        cache.setValue(QStringLiteral("not_in"), version);
        cache.setValue(QStringLiteral("not_in_repaired"), m_repaired);
    }
}

void Flow::writeWords(const QString& staging) const
{
    // apply-words.json: PortalUpdate.exe shows these instead of its English ones. {version} is the version it
    // brings. A key it does not find stays English; so does everything, when this file cannot be written.
    // The keys are installer/ui/DESIGN.md's ("Words"); PortalUpdate.exe fills in {version} and {holder}. `lang`
    // is BCP 47, so a right-to-left language mirrors its window.
    QString language = m_port->language();
    language.replace(QLatin1Char('_'), QLatin1Char('-'));
    const QJsonObject words{
        { QStringLiteral("lang"), language.isEmpty() ? QStringLiteral("en") : language },
        { QStringLiteral("title.updating"), tr("Updating Portal") },
        { QStringLiteral("title.failed"), tr("Portal didn’t update") },
        { QStringLiteral("title.done"), tr("Portal updated") },
        { QStringLiteral("line.swapping"), tr("Portal {version} · putting files in place") },
        { QStringLiteral("line.slow"), tr("Still putting files in place. This can take a while on a slow disk.") },
        { QStringLiteral("line.opening"), tr("Opening Portal") },
        { QStringLiteral("line.rolledBack"), tr("Nothing changed. Opening the version you had.") },
        { QStringLiteral("line.waiting"), tr("Waiting for {holder} to close") },
        { QStringLiteral("line.waitingLong"), tr("Close {holder} to finish, or cancel to update Portal later") },
        { QStringLiteral("line.unchanged"), tr("Nothing changed.") },
        { QStringLiteral("line.broken"), tr("Opening the installer to repair it.") },
        { QStringLiteral("holder.minecraft"), tr("Minecraft") },
        { QStringLiteral("holder.other"), tr("another program") },
        { QStringLiteral("button.cancel"), tr("Cancel") },
    };
    QSaveFile file(QDir(staging).filePath(QStringLiteral("apply-words.json")));
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(words).toJson(QJsonDocument::Indented));
    file.commit();
}

// ---- what waits between starts

namespace {

QString markerOf(const QString& root)
{
    return QDir(root).filePath(QStringLiteral("staged.json"));
}

}  // namespace

bool Flow::readStaged()
{
    QFile file(markerOf(m_places.stagingRoot));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject marker = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    Release release;
    release.version = marker.value(QStringLiteral("version")).toString();
    release.published = marker.value(QStringLiteral("published")).toString();
    release.notes = marker.value(QStringLiteral("notes")).toString();
    release.manifestUrl = marker.value(QStringLiteral("manifestUrl")).toString();
    release.manifestSha256 = marker.value(QStringLiteral("manifestSha256")).toString();
    release.prerelease = marker.value(QStringLiteral("prerelease")).toBool();
    release.page = marker.value(QStringLiteral("page")).toString();
    release.archiveUrl = marker.value(QStringLiteral("archiveUrl")).toString();
    release.archiveSha256 = marker.value(QStringLiteral("archiveSha256")).toString();
    release.archiveSize = marker.value(QStringLiteral("archiveSize")).toInteger();
    const QString from = marker.value(QStringLiteral("from")).toString();
    // It waits for the version it was fetched for. Once it went in, or another version came
    // in some other way, the folder is old news.
    const bool fits = release.valid() && bare(from) == bare(m_places.running) && wanted(release) &&
                      m_port->complete(stagingFor(release.version)) &&
                      (goingBack() || (taken(release.version) && (!release.prerelease || early())));
    if (!fits) {
        dropStaged();
        return false;
    }
    m_release = release;
    m_requested = marker.value(QStringLiteral("requested")).toBool();
    m_stagedReady = true;
    return true;
}

void Flow::writeStaged()
{
    QDir().mkpath(m_places.stagingRoot);
    const QJsonObject marker{ { QStringLiteral("version"), m_release.version },
                              { QStringLiteral("from"), m_places.running },
                              { QStringLiteral("published"), m_release.published },
                              { QStringLiteral("notes"), m_release.notes },
                              { QStringLiteral("manifestUrl"), m_release.manifestUrl },
                              { QStringLiteral("manifestSha256"), m_release.manifestSha256 },
                              { QStringLiteral("prerelease"), m_release.prerelease },
                              { QStringLiteral("page"), m_release.page },
                              { QStringLiteral("archiveUrl"), m_release.archiveUrl },
                              { QStringLiteral("archiveSha256"), m_release.archiveSha256 },
                              { QStringLiteral("archiveSize"), m_release.archiveSize },
                              { QStringLiteral("requested"), m_requested },
                              { QStringLiteral("staging"), QDir::toNativeSeparators(stagingFor(m_release.version)) },
                              { QStringLiteral("stagedAt"), m_port->now() } };
    QFile file(markerOf(m_places.stagingRoot));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(marker).toJson());
}

void Flow::dropStaged()
{
    m_stagedReady = false;
    // Only the folder Portal staged goes: the installer may be staging another version beside it,
    // to change version, and it keeps its own.
    QString version;
    QFile file(markerOf(m_places.stagingRoot));
    if (file.open(QIODevice::ReadOnly)) {
        version = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("version")).toString();
        file.close();
    }
    if (version.isEmpty())
        version = m_release.version;
    QFile::remove(markerOf(m_places.stagingRoot));
    if (!version.isEmpty() && QFileInfo::exists(stagingFor(version)))
        m_port->discard(stagingFor(version));
}

void Flow::readCache()
{
    if (m_places.cacheFile.isEmpty() || !QFileInfo::exists(m_places.cacheFile))
        return;
    QSettings cache(m_places.cacheFile, QSettings::IniFormat);
    cache.beginGroup(QStringLiteral("portal"));
    m_cacheCheckedAt = cache.value(QStringLiteral("checked_at")).toLongLong();
    if (const QStringList runs = cache.value(QStringLiteral("running_published")).toStringList(); runs.size() == 2 && runs.at(0) == m_places.running)
        m_runningPublished = runs.at(1);
    if (cache.value(QStringLiteral("channel")).toString() != track())
        return;
    Release release;
    release.version = cache.value(QStringLiteral("version")).toString();
    release.published = cache.value(QStringLiteral("published")).toString();
    release.notes = cache.value(QStringLiteral("notes")).toString();
    release.manifestUrl = cache.value(QStringLiteral("manifest_url")).toString();
    release.manifestSha256 = cache.value(QStringLiteral("manifest_sha256")).toString();
    release.prerelease = cache.value(QStringLiteral("prerelease")).toBool();
    release.page = cache.value(QStringLiteral("page")).toString();
    release.archiveUrl = cache.value(QStringLiteral("archive_url")).toString();
    release.archiveSha256 = cache.value(QStringLiteral("archive_sha256")).toString();
    release.archiveSize = cache.value(QStringLiteral("archive_size")).toLongLong();
    if (release.valid() && taken(release.version) && ahead(release))
        m_release = release;
}

void Flow::writeCache()
{
    if (m_places.cacheFile.isEmpty())
        return;
    QSettings cache(m_places.cacheFile, QSettings::IniFormat);
    cache.beginGroup(QStringLiteral("portal"));
    cache.setValue(QStringLiteral("checked_at"), m_cacheCheckedAt);
    cache.setValue(QStringLiteral("channel"), track());
    cache.setValue(QStringLiteral("running_published"), QStringList{ m_places.running, m_runningPublished });
    cache.setValue(QStringLiteral("version"), m_release.version);
    cache.setValue(QStringLiteral("published"), m_release.published);
    cache.setValue(QStringLiteral("notes"), m_release.notes);
    cache.setValue(QStringLiteral("manifest_url"), m_release.manifestUrl);
    cache.setValue(QStringLiteral("manifest_sha256"), m_release.manifestSha256);
    cache.setValue(QStringLiteral("prerelease"), m_release.prerelease);
    cache.setValue(QStringLiteral("page"), m_release.page);
    cache.setValue(QStringLiteral("archive_url"), m_release.archiveUrl);
    cache.setValue(QStringLiteral("archive_sha256"), m_release.archiveSha256);
    cache.setValue(QStringLiteral("archive_size"), m_release.archiveSize);
}

void Flow::tell(const QString& what)
{
    const QString key = what + QLatin1Char(':') + m_release.version;
    if (m_told == key)
        return;
    m_told = key;
    emit announce(what);
}

}  // namespace SelfUpdate
