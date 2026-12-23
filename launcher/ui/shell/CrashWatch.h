// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <optional>

#include "crashfix/CrashBook.h"
#include "crashfix/CrashCase.h"

class BaseInstance;

namespace Portal {

// What is known about the crashes of every instance, whether or not a page of it is open. When a game is over it reads
// how it went, writes it down (portal-crashes.json, see CrashBook) and says it once. The instance's page, its mod list,
// its log and Home all take what they show about a crash from here.
class CrashWatch : public QObject {
    Q_OBJECT

   public:
    static CrashWatch* get();

    // Where to look. Taken from the instance on its own thread, then read on a worker.
    struct Ask {
        QString id;
        QString name;
        QString root;
        QString game;
        QString mods;
        double launched = 0;
        // When a search for a broken mod ran, see CrashCase::lastRun.
        double quietFrom = 0;
        double quietTo = 0;
        // The game was started without the boost, to see whether that is what crashes it.
        bool plain = false;
        // The other instances on this PC, for a way that helped there.
        QStringList others;
    };
    struct Look {
        CrashCase::Read read;
        CrashBook::Book book;
        std::optional<CrashBook::Way> cure;
    };
    static Ask askFor(const BaseInstance* instance);
    // Reads the last game and writes down what it says, a crash and a good game alike. On a worker. Asking twice about the
    // same game changes nothing.
    static Look look(const Ask& ask);

    // The game of an instance ended. Says nothing for a test of a search and for a trial.
    void gameOver(BaseInstance* instance);

    // What is known now. Empty until the file has been read; `changed` follows when it was.
    const CrashBook::Book& book(const QString& instanceId);
    void learned(const QString& instanceId, const CrashBook::Book& book);

    // The player took a way out of the newest crash, or took it back.
    void tried(const QString& instanceId, const CrashBook::Way& way);
    void untried(const QString& instanceId, const QString& mark);
    // What was different from the last game that went well, in words. Written down once for a crash.
    void changedSince(const QString& instanceId, const QString& identity, const QStringList& changes);
    void dismissed(const QString& instanceId, const QString& identity);
    // The search ended with one mod, which is off now or not.
    void found(const QString& instanceId, const QString& file, const QString& id, const QString& name, const QString& version);
    // The player uploaded the log of this crash.
    void uploaded(const QString& instanceId, const QString& link);

    static QString noticeKey(const QString& instanceId);

#ifdef LAUNCHER_UI_DRIVER
    // For scripted runs, which cannot start the game: reads what lies in the instance's folder as if its game had just ended.
    void lab(BaseInstance* instance);
#endif

   signals:
    void changed(const QString& instanceId);
    // How its last game ran is summed up (see RunNotes).
    void summedUp(const QString& instanceId);

   private:
    explicit CrashWatch(QObject* parent);

    void read(BaseInstance* instance);
    void say(const Ask& ask, const Look& look);
    // The game that ran without the boost got past the crash: it stays off for this instance.
    void leaveBoostOff(const Ask& ask, const Look& look);
    void edit(const QString& instanceId, const std::function<void(CrashBook::Book&)>& how);

    QHash<QString, CrashBook::Book> m_books;
    QSet<QString> m_asked;
};

}  // namespace Portal
