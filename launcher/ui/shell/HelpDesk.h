// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <functional>

#include "portalaccount/People.h"
#include "portalsocial/HelpNotes.h"
#include "portalsocial/HelpReport.h"

namespace Portal {

class InstanceItem;
class Library;
class PackCrew;
class Window;

// A friend helps with a pack that crashes or runs badly.
//
// Who has the trouble sees the very sentences the friend will read, takes out what they like and presses send, each
// time. What goes is a HelpReport: fixed fields and no log. The friend's launcher works out the likely causes and
// sends back what Portal could do about them, and that is a proposal too: each one waits for a press on the PC it
// changes, and can be undone there, however much later (HelpNotes).
class HelpDesk : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    // Read it before letter() and letters(): what those return is new each time this is.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

   public:
    static HelpDesk* of(Window* window);

    bool available() const;
    int revision() const { return m_revision; }

    // Newest first, as letter() has them.
    Q_INVOKABLE QVariantList letters() const;
    // { id, mine, ask, compare, about, who: { id, name, uuid }, at, share, name, instanceId, lines: [{ group, text }], partly, causes: [{ title, why,
    //   likely, fixes: [{ do, to, text }] }], answered, fixes: [{ key, index, text, state, problem, back }] }, or an empty map.
    // `mine` is whether the trouble is on this PC. A fix's state: "", working, done, failed. `compare`: it is only there
    // to compare with, and `about` is the call for help it belongs to. A call for help has the ones asked for that as
    // others: [{ id, name, uuid, waiting, how, lines }].
    Q_INVOKABLE QVariantMap letter(const QString& id) const;
    // Friends who could help with this instance, those who have the same pack first: [{ id, name, uuid, owner }]
    Q_INVOKABLE QVariantList friendsFor(const QString& instanceId) const;
    // A friend who plays the pack of this instance, or was seen playing it since Portal started: { id, name, same }.
    // `same` when it is the very version that is here. Empty for nobody, and for an instance that is no pack.
    Q_INVOKABLE QVariantMap playsToo(const QString& instanceId) const;

    // Whom to tell that the pack of this instance crashes, when somebody else made it and is a friend: { id, name, told }.
    // `told` when they know of this very crash on this version. Empty when there is nobody to tell.
    Q_INVOKABLE QVariantMap owner(const QString& instanceId) const;
    // What they would be told, answered with prepared() like prepare(): which version, how it ended and the mod. No log.
    Q_INVOKABLE void prepareCrash(const QString& instanceId);
    // Sends what prepareCrash() showed.
    Q_INVOKABLE void tellOwner(const QString& instanceId);
    // What friends told about the pack of this instance, by version and mod, the newest first:
    // [{ version, mod, names, letter }]. `mod` is empty when their reports point at none or at several.
    Q_INVOKABLE QVariantList crashesOf(const QString& instanceId) const;

    // Friends who could be asked how the pack of this call for help runs for them, those who look after it first.
    Q_INVOKABLE QVariantList comparable(const QString& id) const;
    // Asks them.
    Q_INVOKABLE void compare(const QString& id, const QStringList& who);
    // What friends still see of this instance: [{ id, name, at, answered, compare }]
    Q_INVOKABLE QVariantList seenBy(const QString& instanceId) const;

    // Gathers how the instance runs here: answered with prepared(). Nothing leaves this PC.
    Q_INVOKABLE void prepare(const QString& instanceId);
    // Sends what prepared() last showed, without the lines left out. asked is the letter it answers, or empty.
    Q_INVOKABLE void send(const QString& instanceId, const QString& who, const QStringList& leftOut, const QString& asked = {});
    // Would you show me how it runs for you?
    Q_INVOKABLE void ask(const QString& who, const QString& share, const QString& name);
    // Works out how the pack runs here, to compare with.
    Q_INVOKABLE void look(const QString& id);
    // fixes: [{ do, to }]; none says that nothing was found.
    Q_INVOKABLE void answer(const QString& id, const QVariantList& fixes);
    Q_INVOKABLE void close(const QString& id);

    Q_INVOKABLE void apply(const QString& id, int index);
    // What friends' help changed in this instance and can still be undone, newest first: [{ key, by, at, text, state, problem, back }]
    Q_INVOKABLE QVariantList changesIn(const QString& instanceId) const;
    Q_INVOKABLE void undo(const QString& instanceId, const QString& key);
    // It stays as it is, and is not asked about again.
    Q_INVOKABLE void keep(const QString& instanceId);
    Q_INVOKABLE void showChanges(const QString& instanceId) { emit changesWanted(instanceId); }

    // Scripted runs only.
    Q_INVOKABLE void lab(const QVariantMap& command);

   signals:
    void changed();
    // { failed, lines: [{ group, text }] }
    void prepared(const QString& instanceId, const QVariantMap& what);
    // what is send, ask, compare, answer or close; problem is empty when it went.
    void told(const QString& what, const QString& problem);
    void showWanted(const QString& id);
    void changesWanted(const QString& instanceId);
    // Another version of the pack is the cure: its own window shows what comes.
    void packWanted(const QString& share);

   private:
    struct Letter {
        QString id;
        bool mine = false;
        bool ask = false;
        bool compare = false;
        QString other;
        QString otherName;
        double at = 0;
        QString share;
        QString name;
        PortalSocial::HelpReport report;
        double answered = 0;
        QList<PortalSocial::HelpFix> fixes;
    };
    struct Done {
        QString state;
        QString problem;
    };
    // What prepared() showed. The name is the one friends know the pack by.
    struct Ready {
        PortalSocial::HelpReport report;
        QString share;
        QString name;
    };

    HelpDesk(Window* window, Library* library, PackCrew* crew);

    void read(const QJsonArray& letters);
    void announce(const Letter& one) const;
    const Letter* find(const QString& id) const;
    // Of a call for help, those asked to compare with it; of one of those, the call it is for.
    QList<const Letter*> comparisons(const Letter& one) const;
    const Letter* calledFor(const Letter& one) const;
    QString instanceFor(const Letter& one) const;
    void gather(const QString& instanceId, const std::function<void(const QString& problem, const PortalSocial::HelpReport&)>& then);
    void call(const QByteArray& verb, const QString& path, const QJsonObject& body, const QString& what, const std::function<void()>& then = {});
    void show(const QString& instanceId, const PortalSocial::HelpReport& report);
    void mark(const QString& key, const QString& state, const QString& problem = {});
    PortalSocial::HelpNotes& notes(const QString& instanceId) const;
    // Writes down how to undo it; called before anything is changed, which only happens when this went well.
    bool note(const QString& instanceId, const PortalSocial::HelpChange& change, const QJsonObject& was);
    // Undone, or never done: nothing is left to undo.
    void unnote(const QString& instanceId, const QString& key);
    void swap(const QString& instanceId, const PortalSocial::HelpChange& change, const QString& file, Sync::OptionsDocument::Syntax syntax, const QString& option, const QString& to);
    void swapBack(const QString& instanceId, const QString& key, const QString& file, Sync::OptionsDocument::Syntax syntax, const QString& option, const QString& from, const QString& to);
    void switchOff(const QString& instanceId, const PortalSocial::HelpChange& change);
    QString nameOf(const QString& project) const;
    // Keeps what friends are seen playing: a crash is looked at after everybody has gone to bed.
    void notePlaying();
    QString words(const PortalSocial::HelpFix& fix) const;
    // Which crash of which version it is about, so nobody is told the same twice.
    QString crashNow(const QString& instanceId) const;

    Window* m_window;
    Library* m_library;
    PackCrew* m_crew;
    int m_revision = 0;
    // What available() was when it was last said.
    bool m_offered = false;
    bool m_lab = false;
    QList<Letter> m_letters;
    QHash<QString, PortalAccount::Game> m_seen;
    QHash<QString, Ready> m_ready;                    // by instance
    QHash<QString, PortalSocial::HelpReport> m_here;  // by letter: how the pack runs for the one who helps
    QHash<QString, Done> m_done;                      // by letter and index: what happens to it right now, or didn't
    mutable QHash<QString, PortalSocial::HelpNotes> m_notes;  // by instance
    // The one that puts the pack right now, or takes that back.
    struct Righting {
        QString key;
        QString instanceId;
        bool undo = false;
    };
    Righting m_righting;
};

}  // namespace Portal
