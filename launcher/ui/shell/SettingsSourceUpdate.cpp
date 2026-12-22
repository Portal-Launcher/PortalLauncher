// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsSourceUpdate.h"

#include <QTimer>
#include <QUrl>

#include "Application.h"
#include "BuildConfig.h"
#include "DesktopServices.h"
#include "UiDriver.h"
#include "updater/ForkUpdater.h"

namespace Portal {

namespace {

// Scripted runs only: PORTAL_SOURCE_UPDATE=current, available or failed stands in
// for the upgrade script and for GitHub's answer, so the row can be looked at on a
// PC that has neither. Nothing is started and nobody is asked.
QString pretend()
{
#ifdef LAUNCHER_UI_DRIVER
    if (UiDriver::requested())
        return qEnvironmentVariable("PORTAL_SOURCE_UPDATE");
#endif
    return {};
}

}  // namespace

SourceUpdate::SourceUpdate(QObject* parent) : QObject(parent) {}

SourceUpdate* SourceUpdate::of(QObject* window)
{
    if (!window)
        return nullptr;
    if (auto* there = window->findChild<SourceUpdate*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new SourceUpdate(window);
}

bool SourceUpdate::offered() const
{
    if (!pretend().isEmpty())
        return true;
    // A build with the updater program checks through that, in the row above.
    if (APPLICATION->updaterEnabled())
        return false;
    if (way() == QLatin1String("download"))
        return !BuildConfig.UPDATER_GITHUB_REPO.isEmpty();
#ifdef PORTAL_SOURCE_UPDATES
    return ForkUpdater::available();
#else
    return false;
#endif
}

QString SourceUpdate::way() const
{
#ifdef LAUNCHER_UI_DRIVER
    // Scripted runs: PORTAL_SOURCE_WAY=download shows the Mac row on any PC, and the other row needs no build of its own.
    if (UiDriver::requested() && qEnvironmentVariable("PORTAL_SOURCE_WAY") == QLatin1String("download"))
        return QStringLiteral("download");
    if (!pretend().isEmpty())
        return QStringLiteral("script");
#endif
#ifdef Q_OS_MACOS
    return QStringLiteral("download");
#elif defined(PORTAL_SOURCE_UPDATES)
    return QStringLiteral("script");
#else
    return {};
#endif
}

QString SourceUpdate::running() const
{
    return BuildConfig.printableVersionString().section(QLatin1Char('-'), 0, 0);
}

void SourceUpdate::set(const QString& state, const QString& latest, const QString& error)
{
    m_state = state;
    m_latest = latest;
    m_error = error;
    emit changed();
}

void SourceUpdate::check()
{
    if (m_state == QLatin1String("checking"))
        return;
    const int run = ++m_run;
    set(QStringLiteral("checking"));

    const QString stood = pretend();
    if (!stood.isEmpty()) {
        QTimer::singleShot(700, this, [this, run, stood] {
            if (run != m_run)
                return;
            if (stood == QLatin1String("available"))
                set(QStringLiteral("available"), QStringLiteral("99.0.0"));
            else if (stood == QLatin1String("failed"))
                set(QStringLiteral("failed"), QString(), tr("GitHub could not be reached: the connection timed out."));
            else
                set(QStringLiteral("current"), running());
        });
        return;
    }

    ForkUpdater::ask(this, [this, run](const ForkUpdater::Answer& answer) {
        if (run != m_run)
            return;
        if (!answer.ok)
            set(QStringLiteral("failed"), QString(), answer.error);
        else
            set(answer.newer ? QStringLiteral("available") : QStringLiteral("current"), answer.latest);
    });
}

void SourceUpdate::watch()
{
    if (m_watching || !offered() || way() != QLatin1String("download") || !pretend().isEmpty())
        return;
#ifdef LAUNCHER_UI_DRIVER
    if (UiDriver::requested())
        return;
#endif
    m_watching = true;
    QTimer::singleShot(20 * 1000, this, &SourceUpdate::look);
    auto* again = new QTimer(this);
    connect(again, &QTimer::timeout, this, &SourceUpdate::look);
    again->start(6 * 3600 * 1000);
}

void SourceUpdate::look()
{
    // Somebody is asking right now, or the answer is already on the page.
    if (m_state == QLatin1String("checking") || m_state == QLatin1String("available"))
        return;
    ForkUpdater::ask(this, [this](const ForkUpdater::Answer& answer) {
        if (!answer.ok || !answer.newer || m_state == QLatin1String("checking") || m_told == answer.latest)
            return;
        m_told = answer.latest;
        set(QStringLiteral("available"), answer.latest);
        emit out(answer.latest);
    });
}

void SourceUpdate::rebuild()
{
    if (m_state != QLatin1String("available") || !pretend().isEmpty())
        return;
    if (way() == QLatin1String("download")) {
        // The release names its disk image after its tag (release.yml), and the tags the
        // update check accepts are plain versions (UpdateTagFilter.h), which is what m_latest is.
        const QUrl image(BuildConfig.UPDATER_GITHUB_REPO + QStringLiteral("/releases/download/%1/PortalLauncher-macOS-%1.dmg").arg(m_latest));
        if (!DesktopServices::openUrl(image))
            set(QStringLiteral("failed"), m_latest, tr("The download could not be opened. Portal %1 is on %2.").arg(m_latest, BuildConfig.UPDATER_GITHUB_REPO + QStringLiteral("/releases")));
        return;
    }
#ifdef PORTAL_SOURCE_UPDATES
    const QString problem = ForkUpdater::startUpgrade();
    if (!problem.isEmpty())
        set(QStringLiteral("failed"), m_latest, problem);
#endif
}

}  // namespace Portal
