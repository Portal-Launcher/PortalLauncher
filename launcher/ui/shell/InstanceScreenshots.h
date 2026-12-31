// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QSize>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

#include "shots/ShotBook.h"

namespace Portal {

class InstanceItem;

// The screenshots folder of one instance. Each entry of `all` is
// { shotId, file, thumbnail, name, taken, world, placeKey }, newest first. `shotId` is the picture's path inside the
// folder, so it stays the same picture whatever else comes and goes. The thumbnails are decoded small by the image
// provider, only when shown.
class InstanceScreenshots : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(QVariantList all READ all NOTIFY allChanged)
    // How many there are. Asking `all` for its length makes the whole list anew.
    Q_PROPERTY(int count READ count NOTIFY allChanged)
    // The folder is being read for the first time.
    Q_PROPERTY(bool loading READ loading NOTIFY allChanged)
    // Where the pictures were taken: { key, kind (world, server, friend, realms), name, folder, count, last }, the place
    // with the newest picture first. A picture whose place is not certain is in none of them.
    Q_PROPERTY(QVariantList places READ places NOTIFY allChanged)
    // folder -> the picture the player chose for that world here, small; empty when that picture is gone since.
    Q_PROPERTY(QVariantMap worldPictures READ worldPictures NOTIFY allChanged)
    // shotId -> true for each favorite. Apart from `all`, so that a star does not make the list anew.
    Q_PROPERTY(QVariantMap favorites READ favorites NOTIFY favoritesChanged)

   public:
    explicit InstanceScreenshots(QObject* parent = nullptr);
    ~InstanceScreenshots() override;

    QObject* instance() const;
    void setInstance(QObject* instance);
    // The folder of the instance and of the game in it. setInstance does this; a test has no instance.
    void look(const QString& instanceRoot, const QString& gameRoot);
    QVariantList all() const { return m_all; }
    int count() const { return static_cast<int>(m_all.size()); }
    bool loading() const { return m_loading; }
    QVariantList places() const { return m_places; }
    QVariantMap favorites() const { return m_favorites; }
    QVariantMap worldPictures() const { return m_worldPictures; }

    // A game has closed. Its log says where the new pictures were taken, and the next game writes over it, so it is read
    // now and not only when somebody opens the page.
    static void afterGame(const QString& instanceRoot, const QString& gameRoot);
    // Takes the addresses of servers that are kept private out of what is remembered in these instances. With `shown`
    // one is not private any more, and its pictures get their place back from the logs. A file that something else has
    // open is tried again a few times.
    static void privacyChanged(const QStringList& instanceRoots, bool shown, int tries = 5);

    // The key a world or a server has in `places`.
    Q_INVOKABLE static QString worldKey(const QString& folder);
    Q_INVOKABLE static QString serverKey(const QString& address);

    // Whether a cover is a copy of this picture: Portal copies a chosen one whole and gives it another name. Pictures of
    // a game are never the same size to the byte by chance, so the files are not read.
    Q_INVOKABLE static bool samePicture(const QUrl& one, const QUrl& other);

    // The ids of the pictures in all of these.
    Q_INVOKABLE void favorite(const QStringList& ids, bool on);
    Q_INVOKABLE void useAsCover(const QVariant& shot);
    // The picture the game shows beside a world in its list. The answer is what takePictureBack wants, or 0.
    Q_INVOKABLE int useForWorld(const QVariant& shot, const QString& folder);
    Q_INVOKABLE bool takePictureBack(int token);
    // One picture goes to the clipboard as a picture, several as files.
    Q_INVOKABLE void copy(const QStringList& ids);
    // Asks for a folder and puts copies there.
    Q_INVOKABLE void saveTo(const QStringList& ids);
    Q_INVOKABLE void open(const QVariant& shot);
    Q_INVOKABLE void openFolder();
    // In the file manager, with the picture selected where the system can.
    Q_INVOKABLE void showInFolder(const QVariant& shot);
    // Reads the size of the picture from its file; nothing else needs it.
    Q_INVOKABLE static QSize sizeOf(const QVariant& shot);
    // What a drag out of the window carries.
    Q_INVOKABLE QString uriList(const QStringList& ids) const;

    // To the recycle bin. They leave the list at once and `removed` says when it is done; what the bin does not take
    // comes back to the list, and `refused` says which.
    Q_INVOKABLE void remove(const QStringList& ids);
    // Only for what the bin refused, once the player has been asked.
    Q_INVOKABLE void removeForGood(const QStringList& ids);
    // Brings back the pictures that `removed` gave this number for, when the recycle bin still has them.
    Q_INVOKABLE bool undoRemove(int token);

    // What the player calls the servers of this instance, by serverKey.
    void setServerNames(const QHash<QString, QString>& names);
    // A world of this instance goes by another name from now on.
    void worldRenamed(const QString& root, const QString& folder, const QString& formerName);

    // Every picture in the folder of a game, newest first. Reads the disk: for a worker.
    struct Found {
        QString id;
        QString path;
        qint64 taken = 0;
    };
    static QList<Found> found(const QString& gameRoot);

    // "2026-10-02_14.31.52.png" is when it was taken; anything else falls back to the file's time.
    static double takenFromName(const QString& fileName, double fallback);

   signals:
    void instanceChanged();
    void allChanged();
    void favoritesChanged();
    // Pictures were deleted. `token` is what undoRemove takes to bring them back, or 0 when they are gone for good.
    void removed(const QString& name, int count, int token);
    void refused(const QStringList& ids);

   private:
    struct Shot {
        QString id;
        QString path;
        QString name;
        QString world;
        double taken = 0;
    };

    QString folder() const;
    // The file of a picture in the list; empty for anything that is not.
    QString pathFor(const QString& id) const;
    static QList<Shot> scan(const QString& root, QStringList* folders);
    void reload();
    void readLogs(int generation);
    // Makes what the page sees from what is known.
    void show();
    void showFavorites();
    void keep();
    // The other pages of an instance show what was just written in its book.
    void tellOthers(const std::shared_ptr<Shots::Book>& book);
    void dropFromList(const QStringList& ids);
    // The book of the instance the pictures belong to, which the page may have left by now.
    void inBook(const QString& root, const std::function<void(Shots::Book&)>& change);

    QPointer<InstanceItem> m_item;
    QString m_root;
    QString m_game;
    QList<Shot> m_shots;
    // Shared with every other page that shows this instance.
    std::shared_ptr<Shots::Book> m_book;
    QList<Shots::Book::World> m_worlds;
    QVariantList m_all;
    QVariantList m_places;
    QVariantMap m_favorites;
    QVariantMap m_worldPictures;
    bool m_loading = false;
    // What `loading` was when the page was last told.
    bool m_toldLoading = false;
    QFileSystemWatcher m_watcher;
    QTimer m_timer;
    // Saving what the book holds, a moment after a change and again while something has the file.
    QTimer m_saving;
    int m_generation = 0;
    // Where each deleted screenshot was, and where the recycle bin put it.
    struct Binned {
        QString path;
        QString inBin;
        QString id;
        QString root;
        bool favorite = false;
    };
    void binned(const QString& root, const QList<Binned>& gone, const QList<Binned>& stayed, bool undoable);
    QHash<int, QList<Binned>> m_binned;
    // On their way to the bin, by path.
    QHash<QString, Shot> m_leaving;
    // What the player calls the servers, by their key.
    QHash<QString, QString> m_serverNames;
    struct Picture {
        QString worldDir;
        QByteArray before;
        QString root;
        QString folder;
        QString seed;
        // What was chosen before, by its id.
        QString chosen;
    };
    QHash<int, Picture> m_pictures;
    int m_lastToken = 0;
};

}  // namespace Portal
