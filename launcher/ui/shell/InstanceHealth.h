// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "PlayMods.h"
#include "ShellNull.h"
#include "crashfix/CrashBook.h"
#include "crashfix/CrashCase.h"
#include "linkcheck/PlayedGaps.h"

namespace Portal {

class InstanceItem;
class InstanceContent;
class InstanceHunt;
class InstanceSettings;
class InstanceSharing;
class ContentItem;

// What is wrong with an instance right now, in plain words, from what is on
// disk: mods that appear twice, files built for another game version or
// loader, and the last crash with every way out of it the launcher can stand
// behind. Nothing here asks the network until something is to be put right.
class InstanceHealth : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(QObject* content READ content WRITE setContent NOTIFY contentChanged)
    Q_PROPERTY(QVariantList problems READ problems NOTIFY problemsChanged)
    Q_PROPERTY(QString fixing READ fixing NOTIFY fixingChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY checkingChanged)
    Q_PROPERTY(double lastChecked READ lastChecked NOTIFY lastCheckedChanged)
    // The last crash: { when, afterSeconds, cause, trigger, suspect, suspectVersion, suspectNote, suspectFileId,
    // kind, stage, culprit, identity, fixLabel }, or null. `line` is the line of the log it was read from, `others` what
    // else was found, `story` what is known from the crashes before it, and `waiting` says that something was changed
    // since and only a game can tell whether that was it.
    Q_PROPERTY(QVariant crash READ crash NOTIFY crashChanged)
    // The search for the mod that breaks the game: see InstanceHunt::view. Null when there is none.
    Q_PROPERTY(QVariant hunt READ hunt NOTIFY huntChanged)
    // After a crash: the newest set saved at a clean exit before it, when going back to it would change
    // something, or null; and what it would change, see InstanceContent::snapshotDiff.
    Q_PROPERTY(QVariant lastGood READ lastGood NOTIFY wayOutChanged)
    Q_PROPERTY(QVariantList lastGoodDiff READ lastGoodDiff NOTIFY wayOutChanged)
    // Every way out of the last crash the launcher can take, the one most likely to help first:
    // [{ key, label, icon, detail }]. See CrashLadder for the keys and their order.
    Q_PROPERTY(QVariantList crashActions READ crashActions NOTIFY wayOutChanged)
    // The Java the crash asks for, being fetched from the crash row: { state, major, step, progress, build, error,
    // waiting } (see CrashJava::view), or empty when nothing was asked.
    Q_PROPERTY(QVariantMap javaFetch READ javaFetch NOTIFY javaFetchChanged)
    // For the rows of the mods list: { fileId: "Stopped the game on Friday with 6.2" }.
    Q_PROPERTY(QVariantMap modCrashes READ modCrashes NOTIFY modCrashesChanged)
    // What the fix of the crash row is doing right now, while `fixing` is "crash".
    Q_PROPERTY(QString fixStage READ fixStage NOTIFY fixStageChanged)

   public:
    explicit InstanceHealth(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QObject* content() const;
    void setContent(QObject* content);
    // Memory and Java are changed through the instance's own settings; a pack's owner is named from its sharing.
    void setSettings(InstanceSettings* settings);
    void setSharing(InstanceSharing* sharing);
    QVariantList problems() const { return m_problems; }
    QString fixing() const { return m_fixing; }
    bool checking() const { return m_checking; }
    double lastChecked() const { return m_lastChecked; }
    QVariant crash() const { return m_crash.isEmpty() ? jsNull() : QVariant(m_crash); }
    QVariant hunt() const;
    QVariant lastGood() const { return m_lastGood.isEmpty() ? jsNull() : QVariant(m_lastGood); }
    QVariantList lastGoodDiff() const { return m_lastGoodDiff; }
    QVariantList crashActions() const { return m_crashActions; }
    QVariantMap modCrashes() const { return m_modCrashes; }
    QString fixStage() const { return m_fixStage; }

    Q_INVOKABLE void fix(const QString& problemId);
    Q_INVOKABLE void check();
    Q_INVOKABLE void dismissCrash();
    // One of crashActions was taken, or taken back. The crash stays until a game says whether that was it.
    Q_INVOKABLE void crashTried(const QString& key);
    Q_INVOKABLE void crashUntried(const QString& mark);
    // One line of the last working set was put back, by its key. Returns the mark to take it back with.
    Q_INVOKABLE QString crashPutBack(const QString& key, const QString& name);
    // Starts the game once without the boost.
    Q_INVOKABLE void playPlain();
    // Gets everything that kept the game from opening, in one go, and then starts it.
    Q_INVOKABLE void mendAndPlay();
    // Carries out a way out that needs nothing of the page: memory, java, update, updateDependency, look, note.
    // Returns { title, detail, undo, token } for the message; undoAct(token) takes it back.
    Q_INVOKABLE QVariantMap act(const QString& key);
    Q_INVOKABLE void undoAct(const QString& token);
    // A short note for a shared pack's owner, on the clipboard.
    Q_INVOKABLE void copyNote();
    // The crash written up for people who can help (see CrashPost), with nothing in it that names the player: { text, link,
    // issues, mod }. `issues` is the page of the mod where its author wants to hear of it; only for a mod the log or a
    // search names, in its newest version.
    Q_INVOKABLE QVariantMap post() const;
    Q_INVOKABLE void copyPost();
    // Fetches the Java the crash asks for and sets this instance to it (getJava), or stops waiting for it.
    Q_INVOKABLE void getJava();
    Q_INVOKABLE void cancelJava();
    QVariantMap javaFetch() const;

    // The search. finishHunt returns { title, detail, undo } like act().
    Q_INVOKABLE bool startHunt();
    Q_INVOKABLE bool resumeHunt();
    Q_INVOKABLE void playHunt();
    Q_INVOKABLE void answerHunt(bool crashed);
    Q_INVOKABLE void takeBackHunt();
    // The worlds are copied before the first test. When that failed: once more, or on without a copy.
    Q_INVOKABLE void copyHuntWorlds();
    Q_INVOKABLE void huntWithoutCopy();
    Q_INVOKABLE QVariantMap finishHunt(const QString& offFile);
    Q_INVOKABLE void stopHunt();
    Q_INVOKABLE void forgetHunt();
    Q_INVOKABLE void pauseHunt();

#ifdef LAUNCHER_UI_DRIVER
    // Hooks for scripted runs: the stand-in game for a search test, and a probe of the search.
    Q_INVOKABLE QVariantMap lab(const QVariantMap& command);
#endif

    // What the log and the crash report of the last run say went wrong, as
    // { cause, trigger, suspect, kind, ... }. Empty when nothing did.
    static QVariantMap explain(const QString& logText, const QString& crashReport, const QStringList& installedIds);
    // The same for a run in which Java itself died (an hs_err file).
    static QVariantMap explainFatal(const QString& hsErrText);
    // What the files a run launched at `launchedAt` left behind say crashed it, read the way the crash notice reads
    // them: explain() or explainFatal(), or empty. Reads files: on a worker.
    static QVariantMap lastCrashOf(const QString& gameRoot, double launchedAt, const QStringList& installedIds);
    // The order the fixes for a crash are offered in, given which of them are possible (the first three rungs).
    static QStringList crashFixOrder(bool canUndoUpdate, bool canGoBack, bool canTurnOff);
    // The Java of a major version this launcher has in its own Java folder: { path, major }, or empty.
    static QVariantMap javaIn(const QString& javaRoot, int major);

   signals:
    void instanceChanged();
    void contentChanged();
    void problemsChanged();
    void lastCheckedChanged();
    void fixingChanged();
    void checkingChanged();
    void crashChanged();
    void wayOutChanged();
    void huntChanged();
    void javaFetchChanged();
    void modCrashesChanged();
    void fixStageChanged();

   private:
    // The Java version the crash asks for, or the one the game version runs on when the log does not say.
    int javaWanted() const;
    void rebuild();
    void findWaysOut();
    void readCrash();
    // What the record of crashes says about the one shown, and about each mod here.
    void readBook();
    // What would stop the game before it opens, as Play would say it. Read on another thread, then rebuild() again.
    void readMods();
    void mend(const QString& problemId);
    ContentItem* suspectItem() const;
    ContentItem* modItem(const QString& id) const;
    QString dismissKey() const;
    QString ownerName() const;
    QVariantMap javaChoice(int major) const;

    QPointer<InstanceItem> m_item;
    QPointer<InstanceContent> m_content;
    QPointer<InstanceSettings> m_settings;
    QPointer<InstanceSharing> m_sharing;
    InstanceHunt* m_hunt;
    QVariantList m_problems;
    QVariantMap m_crash;
    QVariantMap m_lastGood;
    QVariantList m_lastGoodDiff;
    QVariantList m_crashActions;
    // The way that ended this very crash before, in any instance on this PC.
    QString m_cureKey;
    double m_curedAt = 0;
    QVariantMap m_modCrashes;
    QString m_fixStage;
    // The crash for which getting everything in one go did not work out.
    QString m_mendFailed;
    QString m_fixing;
    bool m_checking = false;
    double m_lastChecked = 0;
    int m_generation = 0;
    bool m_huntWasLive = false;
    // When the last test's game came up, as written down for this search.
    double m_huntUpAt = 0;
    QTimer m_soon;
    ModTroubles m_stops;
    LinkCheck::PlayedGaps m_gaps;
    // The instance page asks again on every small change; one reading at a time, and one more when it was asked meanwhile.
    bool m_readingMods = false;
    bool m_readModsAgain = false;
};

}  // namespace Portal
