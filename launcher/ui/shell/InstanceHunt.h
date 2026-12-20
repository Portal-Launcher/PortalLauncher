// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariant>
#include <QVariantMap>

#include "crashfix/CrashHunt.h"

namespace Portal {

class InstanceItem;
class InstanceContent;
class Library;

// The search for the mod that breaks an instance, on its real files: switches the suspects of each
// test through the mods folder model (the rename the Content tab makes, never a write into a jar),
// starts the test, reads how it went, and puts the instance back exactly as it was at the end. Every
// step is written to `.portal-hunt.json` in the instance folder before the files move, so a launcher
// that is closed or killed half way leaves nothing switched off for good (HuntKeeper puts it back at
// the next start) and the search can be picked up again.
class InstanceHunt : public QObject {
    Q_OBJECT

   public:
    explicit InstanceHunt(QObject* parent = nullptr);
    ~InstanceHunt() override;

    void setInstance(InstanceItem* item);
    void setContent(InstanceContent* content);
    // How far the crash being looked for got (RunStage), and what the page calls the suspect, for the words.
    void setCrash(const QVariantMap& crash);

    // What the dialog shows, or null when there is no search and none left half way.
    QVariant view() const;
    bool live() const { return m_live; }
    // A search from an earlier run of the launcher, put back at its start and waiting to be picked up.
    bool paused() const { return !m_live && m_pausedTests >= 0; }
    int pausedTest() const { return m_pausedTests + 1; }
    int pausedOf() const { return m_pausedOf; }
    int suspectCount() const;

    bool start(QString* why);
    bool resume(QString* why);
    // Starts the test, without pulling or pushing a shared pack.
    void play();
    void answer(bool crashed);
    void takeBack();
    // Ends the search: the instance goes back to how it was, then `offFile` (if any) is switched off
    // through the Content backend so that one change is in History. Returns { title, detail, undo }.
    QVariantMap finish(const QString& offFile);
    // Ends it with everything put back and nothing changed.
    void stop();
    // Drops a search left half way.
    void forget();
    // Puts the files back and keeps the search to be picked up later (the dialog was closed half way).
    void pause();

    // A search with its files switched is on for this instance folder right now.
    static bool testing(const QString& instanceRoot);
    // The journal says files are still switched (a search left while its test game still ran).
    static bool switched(const QString& instanceRoot);
    static QString journalOf(const QString& instanceRoot);
    // Puts back the files a journal switched off, with the same rename the folder model makes. Returns
    // how many came back, -1 when there was no journal. Leaves the journal as a paused search.
    static int restore(const QString& instanceRoot, const QString& modsDir);

#ifdef LAUNCHER_UI_DRIVER
    // The scripted stand-in for the game: { what: "standin", crashWhen: [file parts], together, stage, missing: { needy, needs } }.
    QVariantMap lab(const QVariantMap& command);
#endif

   signals:
    void changed();

   private:
    QString root() const;
    QString modsDir() const;
    QStringList modFiles() const;
    bool apply(const QStringList& on, QString* why);
    bool unchanged(QString* what) const;
    void write();
    void readPaused();
    void onActivity();
    void testEnded();
    void peek();
    void endChanged(const QString& what);
    void goLive(const CrashHunt::State& state);
    void leave(bool keepJournal, bool putBack = true);
    QStringList namesOf(const QStringList& files, int most) const;

    QPointer<InstanceItem> m_item;
    QPointer<InstanceContent> m_content;
    QVariantMap m_crash;
    CrashHunt::State m_state;
    bool m_live = false;
    // The files the search began with: the suspects, and the mods that were off (to notice a change).
    QSet<QString> m_baseline;
    int m_crashStage = 0;
    double m_startedAt = 0;
    // The current test: started, game seen up, and seen past where the crash was.
    bool m_testing = false;
    bool m_up = false;
    bool m_seenPast = false;
    double m_testStarted = 0;
    // "", "crashed", "worked": how the last test went; "ask" while that is the player's to say.
    QString m_last;
    QString m_ask;
    QString m_note;
    QString m_changed;
    int m_pausedTests = -1;
    int m_pausedOf = 0;
    QTimer m_peek;
    int m_peekRun = 0;
    static QSet<QString> s_live;
};

// Puts back, at start, any search the launcher was closed in the middle of, so no instance is ever
// played with half its mods switched off by a search nobody is watching.
class HuntKeeper : public QObject {
    Q_OBJECT
   public:
    explicit HuntKeeper(Library* library, QObject* parent = nullptr);

   private:
    void sweep();

    Library* m_library;
    bool m_done = false;
};

}  // namespace Portal
