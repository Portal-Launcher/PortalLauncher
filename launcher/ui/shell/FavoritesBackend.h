// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "favorites/FavoritePlan.h"
#include "favorites/FavoriteStore.h"

namespace Portal {

class App;
class Discover;
class FavoritesBackend;
class Library;
class Window;

// The favorites the Favorites place shows: searched, narrowed and sorted here so
// a long list never goes through JavaScript whole. Rows are keyed, and a change
// that adds or takes one row away moves only that row.
class FavoritesModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY shapeChanged)
    Q_PROPERTY(QString kind READ kind WRITE setKind NOTIFY shapeChanged)
    Q_PROPERTY(QString listId READ listId WRITE setListId NOTIFY shapeChanged)
    Q_PROPERTY(QString sort READ sort WRITE setSort NOTIFY shapeChanged)
    Q_PROPERTY(QString instanceId READ instanceId WRITE setInstanceId NOTIFY shapeChanged)
    Q_PROPERTY(bool hideInstalled READ hideInstalled WRITE setHideInstalled NOTIFY shapeChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // How many the instance already has and are left out because of hideInstalled.
    Q_PROPERTY(int hidden READ hidden NOTIFY countChanged)

   public:
    enum Role { KeyRole = Qt::UserRole + 1, TitleRole, AuthorRole, SummaryRole, TypeRole, IconRole, GoneRole, ListsRole, AddedRole, KnownRole, FormerRole };

    explicit FavoritesModel(FavoritesBackend* owner);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString query() const { return m_query; }
    QString kind() const { return m_kind; }
    QString listId() const { return m_listId; }
    // the model's own sort(column, order) stays in sight next to the property
    using QAbstractListModel::sort;
    QString sort() const { return m_sort; }
    QString instanceId() const { return m_instanceId; }
    bool hideInstalled() const { return m_hideInstalled; }
    int count() const { return static_cast<int>(m_keys.size()); }
    int hidden() const { return m_hidden; }

    void setQuery(const QString& query);
    void setKind(const QString& kind);
    void setListId(const QString& id);
    void setSort(const QString& sort);
    void setInstanceId(const QString& id);
    void setHideInstalled(bool on);

    Q_INVOKABLE QString keyAt(int row) const;
    Q_INVOKABLE int rowOf(const QString& key) const;
    // The keys in the order shown, for adding what is on screen in one go.
    Q_INVOKABLE QStringList keys() const { return m_keys; }

    // Takes the store's state again. `refit` when only facts that rows are drawn from changed.
    void rebuild();

   signals:
    void shapeChanged();
    void countChanged();

   private:
    void reshape();

    FavoritesBackend* m_owner;
    QStringList m_keys;
    QString m_query;
    QString m_kind = QStringLiteral("all");
    QString m_listId;
    QString m_sort = QStringLiteral("added");
    QString m_instanceId;
    bool m_hideInstalled = false;
    int m_hidden = 0;
    QTimer m_later;
};

// The projects the player starred, kept for the whole launcher in
// portal-favorites.json beside the other portal-*.json files. Everything that
// shows a star reads `has`, so every star changes in the same frame.
class FavoritesBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(QVariantList lists READ lists NOTIFY changed)
    Q_PROPERTY(QVariantMap kindCounts READ kindCounts NOTIFY changed)
    // "ok", "restored" (the file was damaged; the copy from before the last change is shown) or
    // "unreadable" (it was damaged and nothing older could be read). `setAside` is where it was moved.
    Q_PROPERTY(QString fileState READ fileState NOTIFY changed)
    Q_PROPERTY(QString setAside READ setAside NOTIFY changed)
    Q_PROPERTY(double restoredFrom READ restoredFrom NOTIFY changed)
    // "" (nothing asked yet), "checking", "offline" (the sites could not be reached), "done".
    Q_PROPERTY(QString refreshState READ refreshState NOTIFY refreshChanged)
    Q_PROPERTY(double checkedAt READ checkedAt NOTIFY refreshChanged)
    Q_PROPERTY(QObject* model READ model CONSTANT)

   public:
    FavoritesBackend(Library* library, App* app, QObject* parent = nullptr);
    ~FavoritesBackend() override;

    static FavoritesBackend* of(Window* window);
    static QString storePath();

    int revision() const { return m_revision; }
    int count() const { return m_store.count(); }
    QVariantList lists() const;
    QVariantMap kindCounts() const;
    QString fileState() const;
    QString setAside() const { return m_store.setAside(); }
    double restoredFrom() const { return static_cast<double>(m_store.restoredFrom()); }
    QString refreshState() const { return m_refreshState; }
    double checkedAt() const { return static_cast<double>(m_checkedAt); }
    QObject* model() const;

    // `what` is a Discover hit or a project key.
    Q_INVOKABLE bool has(const QVariant& what) const;
    // The favorite a hit or key stands for, or "".
    Q_INVOKABLE QString keyOf(const QVariant& what) const;
    Q_INVOKABLE void toggle(const QVariant& what);
    Q_INVOKABLE void add(const QVariant& what);
    Q_INVOKABLE void remove(const QString& key);
    Q_INVOKABLE QVariantMap entry(const QString& key) const;

    // A file in an instance's Content tab: starred when a site keeps track of it.
    Q_INVOKABLE QString contentKey(QObject* item) const;
    Q_INVOKABLE bool hasContent(QObject* item) const;
    Q_INVOKABLE void toggleContent(QObject* item);

    Q_INVOKABLE QStringList listsOf(const QString& key) const;
    Q_INVOKABLE void setInList(const QVariant& what, const QString& listId, bool on);
    // Makes a list and, when given something, puts it there (starring it first if need be).
    Q_INVOKABLE QString addList(const QString& name, const QVariant& what = QVariant());
    Q_INVOKABLE void renameList(const QString& id, const QString& name);
    // `starred` are favorites that were only given for this list: they go with it, unless another list has them.
    Q_INVOKABLE void removeList(const QString& id, const QStringList& starred = {});
    Q_INVOKABLE QString listName(const QString& id) const;

    // What a favorite is to an instance, in Discover's words, plus "gone" for one taken down.
    Q_INVOKABLE QVariantMap statusFor(const QString& key, const QString& instanceId);
    Q_INVOKABLE QVariantList installedIn(const QString& key);
    // A Discover hit made from what was saved, for the pages that want one.
    Q_INVOKABLE QVariant hitFor(const QString& key);

    // Adding many at once: what would happen, then the one job that does it.
    // `world` is the folder of the world data packs go into, the one played last without it. The plan names it, with the
    // `worlds` there are, when there is a data pack among them; `iris` says that a shader there needs Iris first.
    // `lasting`: some of it changes the land of a world for good. Then no world is taken by itself: `choose` is true until
    // one was, which is what `chosen` says of `world`.
    Q_INVOKABLE QVariantMap plan(const QString& instanceId, const QString& listId, const QString& world = {}, bool chosen = false);
    Q_INVOKABLE QObject* addToInstance(const QString& instanceId, const QStringList& keys, const QString& listId, const QString& world = {});
    // The same for projects that need not be favorites, like everything in one of Discover's collections.
    // With `iris`, Iris goes in first. `careful`: its data packs are meant for a new world, whatever they are.
    Q_INVOKABLE QVariantMap planOf(const QString& instanceId, const QVariantList& hits, const QString& world = {}, bool chosen = false, bool careful = false);
    Q_INVOKABLE QObject* addHits(const QString& instanceId, const QVariantList& hits, const QStringList& keys, const QString& title, const QString& world = {}, bool iris = false, bool careful = false);
    // All of them into an instance that was made for them a moment ago, once it is known what it runs. `oneOf`: one
    // of the first so many is enough, such as with shaders, and the mods beside it go along; 0 for all of them. What
    // doesn't fit is named at the end.
    Q_INVOKABLE void fillNew(const QString& instanceId, const QVariantList& hits, const QString& title, int oneOf = 0);
    // Instances to offer in the dialog, those played last first: [{ id, name, mcVersion, loader, icon, running }].
    Q_INVOKABLE QVariantList instances() const;
    // The same for these projects, made for this version and loader: the instances that are exactly that first, then those
    // most of them fit, with `exact`, `fits` and `has`, the number that is there already.
    Q_INVOKABLE QVariantList instancesFor(const QVariantList& hits, const QString& game, const QString& loader);

    // Asks both sites what they say about the favorites now, in batches. Without `force`
    // only what was not looked at in the last hours.
    Q_INVOKABLE void refresh(bool force = false);
    Q_INVOKABLE void removeGone();
    Q_INVOKABLE int goneCount() const;

    // For the command palette: [{ key, title, type, icon, score }].
    Q_INVOKABLE QVariantList find(const QString& text, int limit) const;

    Q_INVOKABLE void exportList(const QString& listId);
    // Reads a shared list chosen by the person: { ok, error, name, count, fresh, already, file }.
    Q_INVOKABLE QVariantMap chooseImport();
    Q_INVOKABLE void confirmImport(bool asList);
    Q_INVOKABLE void retryFile();
    Q_INVOKABLE void revealFile();

    Q_INVOKABLE void lab(const QVariantMap& command);

    const Favorites::Store& store() const { return m_store; }
    // The status of a row as the model sorts and hides by it.
    QString stateFor(const QString& key, const QString& instanceId);
    QString iconFor(const Favorites::Entry& entry) const;

   signals:
    void changed();
    void refreshChanged();

   private:
    Discover* discover();
    QVariantMap hitOf(const QVariant& what) const;
    int matchIndex(const QVariantMap& hit) const;
    void touch();
    void save();
    void writeNow();
    QVariantMap planFor(const QString& instanceId, const QList<Favorites::Entry>& entries, const QString& world, bool chosen, bool careful);
    void tellDiscover(const Favorites::Entry& entry) const;
    void saveIcons();
    void askSites(const QStringList& keys);
    void finishRefresh();
    void undoRemove(const QString& token);
    QVariantMap readImport(const QString& path);
    QString chooseFile(bool save, const QString& suggested);
    qint64 now() const;

    Library* m_library;
    App* m_app;
    Favorites::Store m_store;
    FavoritesModel* m_model = nullptr;
    int m_revision = 0;
    QTimer m_saveTimer;
    QFutureWatcher<bool>* m_writing = nullptr;
    bool m_writeAgain = false;
    bool m_dirty = false;

    QString m_refreshState;
    qint64 m_checkedAt = 0;
    int m_pending = 0;
    bool m_problem = false;
    bool m_refreshAgain = false;
    bool m_iconsBusy = false;

    // Removed favorites and lists kept for Undo, by the key the toast's button sends.
    struct Removed {
        Favorites::Entry entry;
        int at = 0;
        Favorites::List list;
        QStringList members;
        bool isList = false;
        // Favorites that went with a list, each with the place it had, in the order they went.
        QList<std::pair<Favorites::Entry, int>> along;
    };
    QHash<QString, Removed> m_removed;
    int m_undoSerial = 0;

    QPointer<Discover> m_hooked;
    // Favorites by their boiled-down name, for telling the other half of a folded row; made again after a change.
    mutable QHash<QString, QList<int>> m_byName;
    mutable int m_namesAt = -1;
    Favorites::Import m_import;
    qint64 m_clock = 0;
};

}  // namespace Portal
