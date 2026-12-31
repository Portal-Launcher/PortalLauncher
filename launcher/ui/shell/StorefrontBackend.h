// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

#include "discover/FrontPicks.h"
#include "discover/FrontPlan.h"

namespace Portal {

class Discover;
class InstanceItem;
class Library;
class Window;

// Discover's front page: what is on it today, for each kind of project. It asks Modrinth,
// CurseForge and Portal's own service, settles the page in one go (discover/FrontPlan.h), and
// keeps it on disk, so the page is there in the first frame the next time and still there with
// no connection. A page that is being looked at is never changed: a newer one waits until
// Discover is opened again or is asked for.
class StorefrontBackend : public QObject {
    Q_OBJECT
    // Moves when a page is there or another one took its place.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    // "idle", "loading" (nothing to show yet), "ready" or "error", for the kind asked for last.
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // Why there is no page: "offline", "rateLimited" or "server".
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // The page shown is from an earlier day because the sites could not be reached.
    Q_PROPERTY(bool saved READ saved NOTIFY changed)
    Q_PROPERTY(double savedAt READ savedAt NOTIFY changed)
    // A newer page is ready while an older one is being looked at.
    Q_PROPERTY(bool waiting READ waiting NOTIFY changed)
    // Moves when the size of a picture somebody asked look() about is known.
    Q_PROPERTY(int looks READ looks NOTIFY looksChanged)
    // Moves when collectionsOf() or collection() has something new to say.
    Q_PROPERTY(int collected READ collected NOTIFY collectedChanged)

   public:
    StorefrontBackend(Library* library, Discover* discover, QObject* parent = nullptr);
    static StorefrontBackend* of(Window* window);

    int revision() const { return m_revision; }
    int looks() const { return m_looks; }
    int collected() const { return m_collected; }
    QString state() const;
    QString problem() const { return m_problem; }
    bool saved() const;
    double savedAt() const;
    bool waiting() const { return m_next.contains(m_type); }

    // The kind of project the page shows now. Shows what is known at once and asks for the rest.
    Q_INVOKABLE void load(const QString& type);
    // The newer page takes the place of the one on screen.
    Q_INVOKABLE void showNew();
    Q_INVOKABLE void retry();
    // { type, made, sections: [{ key, form, title, reason, more, items, … }] }
    Q_INVOKABLE QVariantMap page(const QString& type) const;
    // Moves when what page() gives for this kind does, and only then, so a page is not taken again for nothing.
    Q_INVOKABLE int stampOf(const QString& type) const { return m_stamps.value(type); }
    // Everything a section was chosen from, for the page behind its "See all".
    Q_INVOKABLE QVariantMap whole(const QString& type, const QString& key) const;
    // What to look at after this project: { state, title, reason, items }. For a pack, packs that share the mods that
    // make it what it is; for a mod, what packs that carry it carry as well; for the rest, the best of the same kind.
    // Asked for the first time it is read; `state` is "loading" until it is here and "none" when there is nothing to say.
    Q_INVOKABLE QVariantMap related(const QVariantMap& hit);
    // A picture's own size, { w, h }: zeros until it is here (it is fetched when asked about), -1 when it could not
    // be had. One that could not is asked for again by itself, and takes its place when it comes. `l` is how light a small
    // one is, from 0 to 1.
    Q_INVOKABLE QVariantMap look(const QString& picture);

    // What the service said today: ratings, curated lists. Empty until it has answered once.
    const QJsonObject& document() const { return m_document; }

    // A section that is about now, not about today, added to the page each time it is opened:
    // what followed creators released, what friends are playing.
    using Live = std::function<QList<Discovery::Front::Shelf>(const QString& type)>;
    void addLive(const Live& live) { m_live.append(live); }
    // Something a live section is made from has changed; the page takes it in the next time it is opened.
    void liveChanged() { m_liveMoved = true; }
    // Somebody was blocked: what is on the page because of them does not wait for that.
    void hide(const QSet<QString>& people);

    // Projects by key from both sites, as entries' hits. For lists that only hold IDs. `missed` is set when a site
    // could not answer, which is another thing than a project that is no longer there.
    void resolve(QObject* context, const QStringList& keys, const QString& type, const std::function<void(const QHash<QString, QVariantMap>&)>& done, const std::shared_ptr<bool>& missed = {});
    // The same for more than one kind of thing at once.
    void resolve(QObject* context, const QHash<QString, QStringList>& keys, const std::function<void(const QHash<QString, QVariantMap>&)>& done, const std::shared_ptr<bool>& missed = {});

    // What somebody has published: { state, items }, each like one of a "collections" section. Asked for the first time it
    // is read. An entry has only the first of what is in it, `rest` for the keys of the others, and `count` for all.
    Q_INVOKABLE QVariantMap collectionsOf(const QString& person, const QString& name);
    // What Discover had in the last weeks of this kind and does not have now, in the same form.
    Q_INVOKABLE QVariantMap earlierCollections(const QString& type);
    // Every collection of this kind that is not for a holiday, this week's among them: { state, items }.
    Q_INVOKABLE QVariantMap everyCollection(const QString& type);
    Q_INVOKABLE void retryEvery(const QString& type);
    // The collection whose name answers what was typed into the search: { id, title, text, cover, coverSmall, count, … }, or
    // nothing. It comes from what the launcher knows, so it can be read at every letter.
    Q_INVOKABLE QVariantMap collectionFor(const QString& type, const QString& typed) const;
    // One collection by its ID, whether or not this week has it: { state, items } with that one. `state` is "loading",
    // "ready", "gone", "offline" or "failed".
    Q_INVOKABLE QVariantMap collection(const QString& id);
    // Asks again at once for one that could not be had.
    Q_INVOKABLE void retryCollection(const QString& id);
    Q_INVOKABLE void retryEarlier(const QString& type);

    // Says that something is wrong with a collection. `why` is rude, sexual, spam, pretending or other.
    Q_INVOKABLE void reportCollection(const QString& id, const QString& why);

   signals:
    void changed();
    // related() has an answer for this project.
    void relatedChanged(const QString& id);
    void looksChanged();
    void collectedChanged();
    void documentChanged();
    // `message` is the service's own sentence when it could not be taken, else empty.
    void collectionReported(const QString& message);

   private:
    struct Page {
        qint64 made = 0;
        // The day it is the whole page of; empty when something could not be had, and it is to be tried again.
        QString day;
        QString about;  // the instance "Because you play" is about, and what it had then
        QVariantList sections;
        QVariantMap wholes;
    };
    // Collections asked for on their own.
    struct Asked {
        QString state = QStringLiteral("loading");
        qint64 at = 0;
        QVariantList items;
        // Of somebody's: whether they have the Curator badge now.
        bool curator = false;
    };
    struct Run;
    using RunPtr = std::shared_ptr<Run>;

    bool have(const QVariantMap& hit) const;
    QString fileFor(const QString& type) const;
    bool read(const QString& type, Page* out) const;
    void write(const QString& type, const Page& page) const;
    void show(const QString& type, const Page& page);
    void rememberAll(const QVariantList& sections) const;

    // Another language: every page has its words in the one it was made in.
    void reword();
    bool due(const QString& type) const;
    void build(const QString& type);
    void fetchLook(const QString& picture);
    // The full-size picture of these projects, by key. `missed` when the site could not say.
    void askPictures(QStringList keys, const std::function<void(const QHash<QString, QString>&, bool missed)>& done);
    void askCollections(QHash<QString, Asked> StorefrontBackend::*where, const QString& key, const QString& path, const QJsonObject& by);
    void putTogether(QHash<QString, Asked> StorefrontBackend::*where, const QString& key, const QList<Discovery::Front::Collection>& found);
    void lookAgain(bool now);
    void ask(const RunPtr& run, const QString& list, const QUrl& url, bool flame);
    void askPicks();
    void keepDocument(const QJsonObject& document);
    void askDocument(const RunPtr& run);
    void askBecause(const RunPtr& run);
    void becauseOf(const RunPtr& run, QStringList keys);
    void relatedKinds(const RunPtr& run);
    void finishRelated(const RunPtr& run);
    void becauseCounts(const RunPtr& run, const QList<QVariantMap>& mods);
    void becausePacks(const RunPtr& run, const QStringList& marks);
    void becauseMods(const RunPtr& run, const QStringList& marks);
    void askFits(const RunPtr& run);
    void step(const RunPtr& run);
    void finish(const RunPtr& run);
    void finishPictures(const RunPtr& run, Page page, QVariantList wanted);
    // Which five stand at the top, and which of them is large, once their pictures are known. `tiles` are waited for with them.
    void chooseLead(const RunPtr& run, const QVariantList& candidates, const QVariantList& tiles, const std::function<void(const QVariantList&)>& done);
    void tryLarge(const RunPtr& run, const QVariantList& good, const QHash<QString, QString>& pictures, qsizetype at, const std::function<void(qsizetype)>& done);
    bool fillsFrame(const QVariant& entry);
    void whenSeen(const QStringList& pictures, int tenths, const std::function<void()>& done);
    void publish(const RunPtr& run, const Page& page);
    QList<InstanceItem*> aboutInstances() const;

    Library* m_library;
    Discover* m_discover;
    int m_revision = 0;
    int m_looks = 0;
    int m_collected = 0;
    QHash<QString, Asked> m_madeBy;
    QHash<QString, Asked> m_opened;
    QHash<QString, Asked> m_earlier;
    QHash<QString, Asked> m_every;
    // Of projects on Modrinth: the full-size picture that stands for each, the small ones of its gallery, and by the
    // address of any full-size one its small one.
    QHash<QString, QString> m_large;
    QHash<QString, QStringList> m_shots;
    QHash<QString, QString> m_smalls;
    QString m_type;
    QString m_problem;
    QHash<QString, Page> m_pages;
    QHash<QString, QVariantList> m_shown;
    // People whose collections are left out: the player blocked them.
    QSet<QString> m_hidden;
    QHash<QString, int> m_stamps;
    int m_lastStamp = 0;
    QHash<QString, Page> m_next;
    QHash<QString, RunPtr> m_runs;
    // Goes up with every other language, so a run begun in the one before ends with nothing.
    int m_wording = 0;
    QHash<QString, bool> m_stale;
    // The last projects somebody looked at, newest last.
    QHash<QString, QVariantMap> m_related;
    QStringList m_relatedOrder;
    // What goes with these could not be asked, and when that was.
    QHash<QString, qint64> m_relatedMissed;
    QList<Live> m_live;
    bool m_liveMoved = false;
    QJsonObject m_document;
    QString m_documentDay;
    // When it was asked for last, and when the picks in it last became others.
    qint64 m_documentAsked = 0;
    qint64 m_picksMoved = 0;
    QHash<QString, QVariantMap> m_seen;
    QHash<QString, QVariantMap> m_facts;
    QSet<QString> m_looking;
    // Pictures that could not be had though they are there.
    QSet<QString> m_unseen;
    int m_looksTried = 0;
    QTimer m_looksLater;
    QTimer m_looksAgain;
    // In how many packs a mod is. Changes slowly, so it is asked once a month.
    QJsonObject m_packsWith;
};

}  // namespace Portal
