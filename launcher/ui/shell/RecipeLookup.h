// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <QQuickAsyncImageProvider>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

#include "recipes/ItemPictures.h"
#include "recipes/RecipeBook.h"
#include "tasks/Task.h"

namespace Portal {

class InstanceItem;

// The pictures of items: image://recipe/<book>/<item>.
class RecipeImages : public QQuickAsyncImageProvider {
   public:
    RecipeImages();
    ~RecipeImages() override;
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;

   private:
    QThreadPool m_pool;
};

// The items of an instance that are in a recipe, or the ones a search found.
class RecipeItems : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

   public:
    enum Roles { NameRole = Qt::UserRole + 1, OwnerRole, NumberRole, PictureRole };
    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return static_cast<int>(m_items.size()); }
    Q_INVOKABLE int numberAt(int row) const { return m_items.value(row, -1); }
    Q_INVOKABLE int rowOf(int number) const { return static_cast<int>(m_items.indexOf(number)); }

    void show(const std::shared_ptr<Recipes::Book>& book, const QString& pictures, const QList<int>& items);

   signals:
    void countChanged();

   private:
    std::shared_ptr<Recipes::Book> m_book;
    QString m_pictures;
    QList<int> m_items;
};

// How things are made in one instance, or what one mod would bring. Read by the tab that shows it, the first time it is
// opened.
class RecipeLookup : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY targetChanged)
    // In place of an instance: a file on a mod site, see Discover.fileToLookInto. Only what is about its items is fetched.
    Q_PROPERTY(QVariantMap file READ file WRITE setFile NOTIFY targetChanged)
    // On while the tab is on screen: that is when the files are looked at again.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY targetChanged)

    // "none", "fetching", "reading", "ready", "empty", "old" (before 1.13 the game has no such files), "failed"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(int read READ read NOTIFY progressed)
    Q_PROPERTY(int files READ files NOTIFY progressed)
    Q_PROPERTY(int recipes READ recipes NOTIFY changed)
    // Recipes of mods that say things in a way Portal doesn't know.
    Q_PROPERTY(int leftOut READ leftOut NOTIFY changed)
    // A mod whose scripts can change recipes in the game, or nothing.
    Q_PROPERTY(QString scripts READ scripts NOTIFY changed)
    // The game itself isn't on this PC yet, so its own recipes aren't either.
    Q_PROPERTY(bool gameMissing READ gameMissing NOTIFY changed)

    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    // What a place in a recipe takes, while the list shows that: "Any of these", or nothing.
    Q_PROPERTY(QString group READ group NOTIFY searchChanged)
    Q_PROPERTY(Portal::RecipeItems* items READ items CONSTANT)

    Q_PROPERTY(int item READ item NOTIFY itemChanged)
    Q_PROPERTY(QString itemName READ itemName NOTIFY itemChanged)
    Q_PROPERTY(QString itemOwner READ itemOwner NOTIFY itemChanged)
    Q_PROPERTY(QString itemId READ itemId NOTIFY itemChanged)
    Q_PROPERTY(QString itemPicture READ itemPicture NOTIFY itemChanged)
    Q_PROPERTY(int made READ made NOTIFY itemChanged)
    Q_PROPERTY(int used READ used NOTIFY itemChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY itemChanged)

   public:
    explicit RecipeLookup(QObject* parent = nullptr);
    ~RecipeLookup() override;
    static void registerTypes(const char* uri);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QVariantMap file() const { return m_file; }
    void setFile(const QVariantMap& file);
    bool active() const { return m_active; }
    void setActive(bool active);

    QString state() const { return m_state; }
    int read() const { return m_read; }
    int files() const { return m_files; }
    int recipes() const { return !m_book ? 0 : m_file.isEmpty() ? m_book->recipes() : m_book->ofMods(); }
    int leftOut() const { return m_book ? m_book->unreadable() : 0; }
    QString scripts() const;
    bool gameMissing() const { return m_gameMissing; }
    QString search() const { return m_search; }
    void setSearch(const QString& search);
    QString group() const { return m_group; }
    RecipeItems* items() { return &m_items; }

    int item() const { return m_item; }
    QString itemName() const { return m_book && m_item >= 0 ? m_book->name(m_item) : QString(); }
    QString itemOwner() const { return m_book && m_item >= 0 ? m_book->ownerOf(m_book->thing(m_item)) : QString(); }
    QString itemId() const;
    QString itemPicture() const;
    int made() const { return static_cast<int>(m_made.size()); }
    int used() const { return static_cast<int>(m_used.size()); }
    bool canGoBack() const { return !m_back.isEmpty(); }

    Q_INVOKABLE void retry();
    Q_INVOKABLE void open(int item);
    // To the item before, or to none.
    Q_INVOKABLE void back();
    // A recipe of the item: { kind, title, detail, world, width, height, in, out }, and each place in it is
    // { item, picture, count, many, tip }, or empty.
    Q_INVOKABLE QVariantMap card(bool used, int index) const;
    // What was clicked in a recipe: the item, or the list of all that fit there.
    Q_INVOKABLE void openPlace(bool used, int index, bool out, int place);

    // For scripted runs: how long the last reading took and how much of it was new.
    Q_INVOKABLE QVariantMap probe() const;

   signals:
    void targetChanged();
    void changed();
    void progressed();
    void searchChanged();
    void itemChanged();

   private:
    struct Job;
    void begin();
    void beginFile();
    void fetch(const QString& to, bool whole);
    void readFile(const QString& jar);
    void run(const std::shared_ptr<Job>& job);
    void setState(const QString& state);
    void drop();
    void take(const std::shared_ptr<Job>& job);
    void show(int item);
    void list();
    QVariantMap placeOf(const Recipes::Slot& slot) const;

    QPointer<InstanceItem> m_instance;
    QVariantMap m_file;
    Task::Ptr m_fetch;
    bool m_active = false;
    QString m_state = QStringLiteral("none");
    int m_read = 0;
    int m_files = 0;
    qint64 m_took = 0;
    bool m_gameMissing = false;
    QByteArray m_stamp;
    std::shared_ptr<Job> m_job;
    QTimer m_tell;
    std::shared_ptr<Recipes::Book> m_book;
    std::shared_ptr<Recipes::ItemPictures> m_drawn;
    QString m_pictures;
    QString m_search;
    QString m_group;
    QList<int> m_grouped;
    RecipeItems m_items;
    int m_item = -1;
    QList<int> m_back;
    QList<int> m_made;
    QList<int> m_used;
};

}  // namespace Portal
