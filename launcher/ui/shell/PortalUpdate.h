// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace SelfUpdate {
class Service;
}

namespace Portal {

class App;

// Portal's own updates as the window shows them: the notice in Notifications, its toast, and the
// rows in Settings > General. Everything here reads and moves the one service the process has
// (SelfUpdate::Service), so the bell, the notice, Settings and the installer always agree.
class PortalUpdate : public QObject {
    Q_OBJECT
    // There is a way to update this copy: PortalUpdate.exe, or the old updater program.
    Q_PROPERTY(bool offered READ offered NOTIFY changed)
    // "helper" (PortalUpdate.exe, from 2.2.0), "old" (the old updater, which fetches the whole version) or "none"
    Q_PROPERTY(QString way READ way NOTIFY changed)
    // The installer's copy is in the install, for another version and for repairs.
    Q_PROPERTY(bool installer READ installer NOTIFY changed)
    // idle, checking, current, out, fetching, ready, pinned, failed, unopened
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // Unopened: the version before the update. Going back: pinned to an older version than the one that runs.
    Q_PROPERTY(QString backTo READ backTo NOTIFY changed)
    Q_PROPERTY(bool goingBack READ goingBack NOTIFY changed)
    // Update was pressed for this release: it goes in on close, even with Update automatically off.
    Q_PROPERTY(bool requested READ requested NOTIFY changed)
    // Handed over (to PortalUpdate.exe or the installer): nothing more goes in from here.
    Q_PROPERTY(bool handedOver READ handedOver NOTIFY changed)
    // The installer took over this install (another version, a repair).
    Q_PROPERTY(bool leftToInstaller READ leftToInstaller NOTIFY changed)
    // A version handed over that did not go in (PortalUpdate.exe said 13: undone, or 14: repaired). Empty: none.
    Q_PROPERTY(QString notIn READ notIn NOTIFY changed)
    Q_PROPERTY(bool repaired READ repaired NOTIFY changed)
    // The version that runs, and the newer one when there is one.
    Q_PROPERTY(QString running READ running CONSTANT)
    Q_PROPERTY(QString version READ version NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString notesUrl READ notesUrl NOTIFY changed)
    // Release notes to read here, newest first, each {version, date, intro, sections}: what the last update brought, what
    // the next one will bring, and what every version up to this one brought. Empty until a check has found them.
    Q_PROPERTY(QVariantList news READ news NOTIFY changed)
    Q_PROPERTY(QVariantList nextNews READ nextNews NOTIFY changed)
    Q_PROPERTY(QVariantList history READ history NOTIFY changed)
    // The fetch: 0 to 1, or -1 while its size is not known yet. Bytes, and bytes a second.
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(double done READ done NOTIFY changed)
    Q_PROPERTY(double total READ total NOTIFY changed)
    Q_PROPERTY(double speed READ speed NOTIFY changed)
    // A fetch nobody waits on, held while a game runs.
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Update automatically: the shared Auto value.
    Q_PROPERTY(bool autoUpdate READ autoUpdate WRITE setAutoUpdate NOTIFY changed)
    // The version chosen on purpose, empty when none.
    Q_PROPERTY(QString pinned READ pinned NOTIFY changed)
    // "none", "launching" or "running": a game from Portal.
    Q_PROPERTY(QString game READ game NOTIFY changed)
    // Restart now was pressed while a game ran; it goes when the game closes.
    Q_PROPERTY(bool restartArmed READ restartArmed NOTIFY changed)
    // When Portal or the installer last looked, in milliseconds since 1970; 0 for never.
    Q_PROPERTY(double lastCheck READ lastCheck NOTIFY changed)
    // This player tests Portal: early versions are offered in Settings, and to nobody else.
    Q_PROPERTY(bool tester READ tester NOTIFY changed)
    // Which early versions come: every one, or those of the tests in `picked`; neither, and only finished ones do.
    Q_PROPERTY(bool everyEarly READ everyEarly WRITE setEveryEarly NOTIFY changed)
    Q_PROPERTY(QStringList picked READ picked NOTIFY changed)
    // The tests that are running: [{ name, version, about }], the one that moved last first.
    Q_PROPERTY(QVariantList tests READ tests NOTIFY changed)
    // The version that runs is an early one.
    Q_PROPERTY(bool runsEarly READ runsEarly CONSTANT)
    // Something is waiting on you: the bell's dot counts it.
    Q_PROPERTY(bool waiting READ waiting NOTIFY changed)

   public:
    explicit PortalUpdate(QObject* parent = nullptr);

    // The one that belongs to a window, made the first time it is asked for.
    static PortalUpdate* of(QObject* window);

    bool offered() const;
    QString way() const;
    bool installer() const;
    QString state() const;
    QString backTo() const;
    bool goingBack() const;
    bool requested() const;
    bool handedOver() const;
    bool leftToInstaller() const;
    QString notIn() const;
    bool repaired() const;
    QString running() const;
    QString version() const;
    QString summary() const;
    QString notesUrl() const;
    QVariantList news() const;
    QVariantList nextNews() const;
    QVariantList history() const;
    double progress() const;
    double done() const;
    double total() const;
    double speed() const;
    bool paused() const;
    QString error() const;
    bool autoUpdate() const;
    void setAutoUpdate(bool on);
    QString pinned() const;
    QString game() const;
    bool restartArmed() const;
    double lastCheck() const;
    bool waiting() const;
    bool tester() const;
    bool everyEarly() const;
    void setEveryEarly(bool on);
    QStringList picked() const;
    // One test on or off. Off while every early version comes leaves the others on.
    Q_INVOKABLE void pick(const QString& test, bool on);
    QVariantList tests() const;
    bool runsEarly() const;

    Q_INVOKABLE void check();
    // Opens what the last update brought, what the "next" one will, or one version's notes.
    Q_INVOKABLE void showNews(const QString& which = QString()) { emit newsWanted(which); }
    // "Update": fetch it now (or, without the installer, hand over to the old updater).
    Q_INVOKABLE void update();
    Q_INVOKABLE void restartNow();
    // Portal asked before closing, and stays open: a restart asked for is off.
    Q_INVOKABLE void stay();
    Q_INVOKABLE void cancelRestart();
    // Stop a fetch asked for with Update.
    Q_INVOKABLE void stopFetch();
    // After an update whose first start never opened: back to the version before (pinned), or keep this one.
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void keep();
    // Go back to updates: forgets the pinned version.
    Q_INVOKABLE void unpin();
    // The installer's window, to choose another version.
    Q_INVOKABLE bool chooseVersion();
    // The installer checks every file and fetches the broken ones. Portal closes for it.
    Q_INVOKABLE bool repair();
    // What the last hand-over would start, for a scripted run.
    Q_INVOKABLE QStringList lastStart() const;

   signals:
    void changed();
    // Main.qml has the window for it.
    void newsWanted(const QString& which);

   private:
    void tellNews();
    SelfUpdate::Service* service() const;
    void announce(const QString& what);
    void sayHeld();
    void askAccount();
    App* app() const;

    // A toast that waits for the game to close.
    QString m_held;
};

}  // namespace Portal
