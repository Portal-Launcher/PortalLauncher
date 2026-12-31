// SPDX-License-Identifier: GPL-3.0-only
#include "PortalUpdate.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QLocale>
#include <QUrl>
#include <algorithm>

#include "ActivityLedger.h"
#include "Application.h"
#include "NoticesBackend.h"
#include "ShellApp.h"
#include "ShellWindow.h"
#include "minecraft/auth/AccountList.h"
#include "portalaccount/Service.h"
#include "settings/SettingsObject.h"
#include "updater/SelfUpdate.h"
#include "updater/SelfUpdateService.h"
#include "updater/UpdateSettings.h"
#include "updater/WhatsNew.h"

namespace Portal {

using SelfUpdate::Flow;

namespace {

QVariantList readable(const QList<SelfUpdate::KeptNotes>& all)
{
    QVariantList out;
    for (const SelfUpdate::KeptNotes& one : all) {
        const SelfUpdate::Notes notes = SelfUpdate::readNotes(one.notes);
        if (notes.empty())
            continue;
        QVariantList sections;
        for (const SelfUpdate::NoteSection& section : notes.sections) {
            QVariantList lines;
            for (const SelfUpdate::NoteLine& line : section.lines)
                lines.append(QVariantMap{ { "lead", line.lead }, { "text", line.text }, { "go", line.go }, { "item", line.item } });
            sections.append(QVariantMap{ { "title", section.title }, { "lines", lines } });
        }
        const QDateTime published = QDateTime::fromString(one.published, Qt::ISODate);
        out.append(QVariantMap{ { "version", one.version },
                                { "date", published.isValid() ? QLocale().toString(published.toLocalTime().date(), QLocale::LongFormat) : QString() },
                                { "intro", notes.intro },
                                { "sections", sections } });
    }
    return out;
}

}  // namespace

PortalUpdate::PortalUpdate(QObject* parent) : QObject(parent)
{
    SelfUpdate::Service* updates = SelfUpdate::Service::get();
    connect(updates, &SelfUpdate::Service::changed, this, &PortalUpdate::changed);
    connect(updates, &SelfUpdate::Service::changed, this, &PortalUpdate::sayHeld);
    connect(updates, &SelfUpdate::Service::changed, this, &PortalUpdate::tellNews);
    connect(updates, &SelfUpdate::Service::announce, this, &PortalUpdate::announce);
    // The rule AppWindow's onClosing asks by.
    updates->setCloseWaits([] {
        const Activity* activity = Activity::current();
        return activity && activity->busy() > 0 && !activity->leaving();
    });
    if (PortalAccount::Service* account = PortalAccount::Service::get()) {
        connect(account, &PortalAccount::Service::meChanged, this, &PortalUpdate::askAccount);
        connect(account, &PortalAccount::Service::stateChanged, this, &PortalUpdate::askAccount);
        askAccount();  // the account may have answered before this window was there
    }
    if (App* shell = app()) {
        connect(shell, &App::toastActionTriggered, this, [this](const QString& key) {
            if (key == QLatin1String("portal.update.restart")) {
                restartNow();
            } else if (key == QLatin1String("portal.update.get")) {
                update();
            } else if (key == QLatin1String("portal.update.notes")) {
                if (!service()->flow()->whatsNew().since(running()).isEmpty())
                    showNews();
                else if (const QString url = service()->notesUrl(running()); !url.isEmpty())
                    QDesktopServices::openUrl(QUrl(url));
            }
        });
    }
}

// Whether this player tests Portal. While nobody has answered (every start, and no connection) what was known stands;
// without an account there is no badge. A start says "off" and "no account" before it has looked, which counts for nothing.
void PortalUpdate::askAccount()
{
    const PortalAccount::Service* account = PortalAccount::Service::get();
    using State = PortalAccount::Service::State;
    const bool off = account->state() == State::Off && !APPLICATION->settings()->get("PortalAccountEnabled").toBool();
    const bool nobody = account->state() == State::NoAccount && APPLICATION->accounts()->wasRead();
    if (off || nobody)
        service()->setTester(false);
    else if (account->signedIn() && !account->me().isEmpty())
        service()->setTester(account->me().value(QStringLiteral("tester")).toBool());
}

bool PortalUpdate::tester() const
{
    return service()->flow()->tester();
}

bool PortalUpdate::everyEarly() const
{
    return service()->following() == QLatin1String("beta");
}

void PortalUpdate::setEveryEarly(bool on)
{
    service()->follow(on ? QStringLiteral("beta") : QStringLiteral("stable"));
}

QStringList PortalUpdate::picked() const
{
    return service()->following() == QLatin1String("stable") ? QStringList() : service()->flow()->picked();
}

void PortalUpdate::pick(const QString& test, bool on)
{
    QStringList picked = this->picked();
    if (everyEarly()) {
        for (const SelfUpdate::Release& one : service()->flow()->tests())
            picked.append(SelfUpdate::testOf(one.version));
    }
    picked.removeAll(test);
    if (on)
        picked.append(test);
    service()->follow(QStringLiteral("tests:") + picked.join(QLatin1Char(',')));
}

QVariantList PortalUpdate::tests() const
{
    QVariantList out;
    for (const SelfUpdate::Release& one : service()->flow()->tests())
        out.append(QVariantMap{ { "name", SelfUpdate::testOf(one.version) }, { "version", one.version }, { "about", SelfUpdate::summaryOf(one.notes) },
                                { "at", QDateTime::fromString(one.published, Qt::ISODate).toMSecsSinceEpoch() } });
    return out;
}

bool PortalUpdate::runsEarly() const
{
    return !SelfUpdate::testOf(running()).isEmpty();
}

PortalUpdate* PortalUpdate::of(QObject* window)
{
    if (!window)
        return nullptr;
    if (auto* there = window->findChild<PortalUpdate*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new PortalUpdate(window);
}

SelfUpdate::Service* PortalUpdate::service() const
{
    return SelfUpdate::Service::get();
}

App* PortalUpdate::app() const
{
    auto* window = qobject_cast<Window*>(parent());
    return window ? window->app() : nullptr;
}

bool PortalUpdate::offered() const
{
    return service()->offered();
}

QString PortalUpdate::way() const
{
    switch (service()->flow()->way()) {
        case Flow::Way::Helper:
            return QStringLiteral("helper");
        case Flow::Way::OldUpdater:
            return QStringLiteral("old");
        case Flow::Way::None:
            break;
    }
    return QStringLiteral("none");
}

bool PortalUpdate::installer() const
{
    return service()->hasInstaller();
}

QString PortalUpdate::state() const
{
    return service()->flow()->stateName();
}

QString PortalUpdate::backTo() const
{
    return service()->flow()->backTo();
}

bool PortalUpdate::goingBack() const
{
    return service()->flow()->goingBack();
}

bool PortalUpdate::requested() const
{
    return service()->flow()->requested();
}

bool PortalUpdate::handedOver() const
{
    return service()->flow()->handedOver();
}

bool PortalUpdate::leftToInstaller() const
{
    return service()->flow()->leftToInstaller();
}

QString PortalUpdate::notIn() const
{
    return service()->flow()->notIn();
}

bool PortalUpdate::repaired() const
{
    return service()->flow()->repaired();
}

QString PortalUpdate::running() const
{
    return service()->flow()->places().running;
}

QString PortalUpdate::version() const
{
    return service()->flow()->release().version;
}

QString PortalUpdate::summary() const
{
    return SelfUpdate::summaryOf(service()->flow()->release().notes);
}

QString PortalUpdate::notesUrl() const
{
    return service()->notesUrl(version());
}

QVariantList PortalUpdate::news() const
{
    return readable(service()->flow()->whatsNew().since(running()));
}

QVariantList PortalUpdate::nextNews() const
{
    return version().isEmpty() || goingBack() ? QVariantList() : readable(service()->flow()->whatsNew().between(running(), version()));
}

QVariantList PortalUpdate::history() const
{
    return readable(service()->flow()->whatsNew().upTo(running()));
}

// One quiet line under the bell after an update, once the notes are there: at once when the check before the update
// kept them, or after the first check of the new version.
void PortalUpdate::tellNews()
{
    SelfUpdate::WhatsNew& kept = service()->flow()->whatsNew();
    if (!kept.waiting(running()))
        return;
    const QList<SelfUpdate::KeptNotes> since = kept.since(running());
    kept.said();
    Notices::Notice notice;
    notice.key = QStringLiteral("portal.new");
    notice.stamp = running();
    notice.act = Notices::Act::See;
    notice.weight = Notices::Weight::Quiet;
    notice.icon = QStringLiteral("sparkles");
    notice.title = tr("What's new in Portal %1").arg(running());
    const QString line = SelfUpdate::summaryOf(since.first().notes);
    notice.detail = since.size() > 1 ? tr("And in the %n versions before it that you skipped.", nullptr, static_cast<int>(since.size()) - 1) : line.left(160);
    notice.button = tr("See what's new");
    notice.action = QStringLiteral("portal.new");
    notice.until = QDateTime::currentMSecsSinceEpoch() + 14LL * 24 * 3600 * 1000;
    NoticeCentre::tell(notice);
}

double PortalUpdate::progress() const
{
    const SelfUpdate::Progress& p = service()->flow()->progress();
    if (p.total <= 0)
        return -1;
    return std::clamp(static_cast<double>(p.done) / static_cast<double>(p.total), 0.0, 1.0);
}

double PortalUpdate::done() const
{
    return static_cast<double>(service()->flow()->progress().done);
}

double PortalUpdate::total() const
{
    return static_cast<double>(service()->flow()->progress().total);
}

double PortalUpdate::speed() const
{
    return service()->flow()->progress().bytesPerSecond;
}

bool PortalUpdate::paused() const
{
    return service()->flow()->paused();
}

QString PortalUpdate::error() const
{
    return service()->flow()->error();
}

bool PortalUpdate::autoUpdate() const
{
    return service()->settings()->autoUpdate();
}

void PortalUpdate::setAutoUpdate(bool on)
{
    service()->settings()->setAutoUpdate(on);
}

QString PortalUpdate::pinned() const
{
    return service()->settings()->pinned();
}

QString PortalUpdate::game() const
{
    switch (service()->flow()->game()) {
        case Flow::Game::Launching:
            return QStringLiteral("launching");
        case Flow::Game::Running:
            return QStringLiteral("running");
        case Flow::Game::None:
            break;
    }
    return QStringLiteral("none");
}

bool PortalUpdate::restartArmed() const
{
    return service()->flow()->restartArmed();
}

double PortalUpdate::lastCheck() const
{
    return static_cast<double>(service()->flow()->lastCheck()) * 1000.0;
}

bool PortalUpdate::waiting() const
{
    const Flow::State s = service()->flow()->state();
    return s == Flow::State::Ready || s == Flow::State::Out || s == Flow::State::Unopened ||
           (s == Flow::State::Failed && (!version().isEmpty() || goingBack()));
}

void PortalUpdate::check()
{
    service()->flow()->check(true);
}

void PortalUpdate::update()
{
    service()->flow()->fetch();
}

void PortalUpdate::restartNow()
{
    service()->flow()->restartNow();
}

void PortalUpdate::stay()
{
    service()->flow()->stay();
}

void PortalUpdate::cancelRestart()
{
    service()->flow()->cancelRestart();
}

void PortalUpdate::stopFetch()
{
    service()->flow()->stopFetch();
}

void PortalUpdate::goBack()
{
    service()->flow()->goBack();
}

void PortalUpdate::keep()
{
    service()->flow()->keep();
}

void PortalUpdate::unpin()
{
    service()->flow()->unpin();
}

bool PortalUpdate::chooseVersion()
{
    QString why;
    if (service()->chooseVersion(&why))
        return true;
    if (App* shell = app())
        shell->toast(QStringLiteral("warning"), tr("The installer did not open"), why);
    return false;
}

bool PortalUpdate::repair()
{
    QString why;
    if (service()->repair(&why))
        return true;
    if (App* shell = app())
        shell->toast(QStringLiteral("warning"), tr("Portal cannot be repaired right now"), why);
    return false;
}

QStringList PortalUpdate::lastStart() const
{
    return service()->lastStart();
}

// The notice in Notifications stays; the toast says it once, gently, and never over a game.
void PortalUpdate::announce(const QString& what)
{
    m_held = what;
    sayHeld();
}

void PortalUpdate::sayHeld()
{
    if (m_held.isEmpty() || service()->flow()->game() != Flow::Game::None)
        return;
    App* shell = app();
    if (!shell)
        return;
    const QString what = m_held;
    m_held.clear();
    const QString v = version();
    // The toast is only said while it is still true.
    if (what == QLatin1String("updated")) {
        // Said only once the new version's start is open.
        if (service()->flow()->wentBack()) {
            shell->toast(QStringLiteral("success"), tr("You're back on Portal %1").arg(running()),
                         tr("Portal stays on it until you go back to updates."));
        } else {
            const QString from = backTo();
            shell->toastAction(
                QStringLiteral("success"), tr("You're on Portal %1").arg(running()),
                from.isEmpty() ? tr("The update was installed.") : tr("Updated from %1.").arg(from),
                tr("What's new"), QStringLiteral("portal.update.notes"));
        }
    } else if (what == QLatin1String("notin") && !notIn().isEmpty()) {
        // Said once Portal is open again; the notice keeps it, with Try again.
        shell->toast(QStringLiteral("warning"), tr("Portal %1 couldn't be installed").arg(notIn()),
                     repaired() ? tr("The update failed partway, so the installer repaired Portal. You're on %1.").arg(running())
                                : tr("The update was undone. You're still on %1.").arg(running()));
    } else if (what == QLatin1String("ready") && state() == QLatin1String("ready") && notIn() != v) {
        const bool onClose = autoUpdate() || requested();
        shell->toastAction(
            QStringLiteral("info"), tr("Portal %1 is ready").arg(v),
            onClose ? tr("It installs when you close Portal, or now if you restart.") : tr("It installs when you restart Portal."),
            tr("Restart now"), QStringLiteral("portal.update.restart"));
    } else if (what == QLatin1String("out") && state() == QLatin1String("out")) {
        const QString line = summary();
        shell->toastAction(QStringLiteral("info"), tr("Portal %1 is out").arg(v),
                           line.isEmpty() ? tr("See what's new in your notifications.") : line, tr("Update"), QStringLiteral("portal.update.get"));
    }
}

}  // namespace Portal
