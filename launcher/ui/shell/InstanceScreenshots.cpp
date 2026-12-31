// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceScreenshots.h"
#include "SystemWords.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QMimeData>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrentRun>

#include <algorithm>

#include "BaseInstance.h"
#include "ContentImageProvider.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "PrivateServers.h"
#include "ShellBin.h"
#include "ShellLibrary.h"
#include "ShellNotice.h"
#include "minecraft/World.h"
#include "minecraft/WorldEdit.h"
#include "portalaccount/PlaySession.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

// Logs from years of play: the newest ones are read, and only when a picture is waiting for them.
constexpr qsizetype kLogsAtMost = 400;

// Every page there is: each holds the book of the instance it shows.
QList<InstanceScreenshots*> s_pages;

// The book of each instance that is shown. Home and the instance's own page can show the same one, and they write in the
// same book: with a copy each, the last to save would undo what the other had written.
QHash<QString, std::weak_ptr<Shots::Book>> s_books;

std::shared_ptr<Shots::Book> bookOf(const QString& root)
{
    if (auto open = s_books.value(root).lock())
        return open;
    for (auto it = s_books.begin(); it != s_books.end();)
        it = it.value().expired() ? s_books.erase(it) : std::next(it);
    auto book = std::make_shared<Shots::Book>(root);
    book->load();
    s_books.insert(root, book);
    return book;
}

QString idOf(const QVariant& shot)
{
    return shot.toMap().value(QStringLiteral("shotId")).toString();
}

QString pathOf(const QVariant& shot)
{
    return QUrl(shot.toMap().value(QStringLiteral("file")).toString()).toLocalFile();
}

QString freeName(const QDir& dir, const QString& name)
{
    const QFileInfo info(name);
    QString out = name;
    for (int n = 2; dir.exists(out); n++)
        out = QStringLiteral("%1 (%2).%3").arg(info.completeBaseName()).arg(n).arg(info.suffix());
    return out;
}

QString kindWord(Shots::Place::Kind kind)
{
    switch (kind) {
        case Shots::Place::Kind::World:
            return QStringLiteral("world");
        case Shots::Place::Kind::Server:
            return QStringLiteral("server");
        case Shots::Place::Kind::Friend:
            return QStringLiteral("friend");
        case Shots::Place::Kind::Realms:
            return QStringLiteral("realms");
        case Shots::Place::Kind::None:
            break;
    }
    return {};
}

// Whether nobody can say which servers are kept private. Nothing new is written down about one until that is known.
bool privacyUnknown()
{
    return !PrivateServers::Store::get().trouble().isEmpty();
}

// Every world there is, by folder, with the name it goes by now. Runs on a worker.
QList<Shots::Book::World> worldsIn(const QString& game)
{
    QList<Shots::Book::World> out;
    for (const QFileInfo& entry : QDir(game + QStringLiteral("/saves")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        World world(entry);
        if (!world.isValid())
            continue;
        world.loadMetadata();
        const QDateTime made = entry.birthTime();
        out.append({ entry.fileName(), world.name().isEmpty() ? entry.fileName() : world.name(), made.isValid() ? made.toMSecsSinceEpoch() : 0,
                     world.seed() == 0 ? QString() : QString::number(world.seed()), world.lastPlayed().toMSecsSinceEpoch() });
    }
    return out;
}

}  // namespace

InstanceScreenshots::InstanceScreenshots(QObject* parent) : QObject(parent), m_watcher(this)
{
    s_pages.append(this);
    m_timer.setSingleShot(true);
    m_timer.setInterval(600);
    connect(&m_timer, &QTimer::timeout, this, &InstanceScreenshots::reload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_timer.start(); });
    m_saving.setSingleShot(true);
    connect(&m_saving, &QTimer::timeout, this, [this] {
        // Something else has the file: what is here is kept and tried again.
        if (m_book && !m_book->save().isEmpty())
            m_saving.start(5000);
    });
}

InstanceScreenshots::~InstanceScreenshots()
{
    s_pages.removeOne(this);
    if (m_book && m_saving.isActive())
        m_book->save();
}

QObject* InstanceScreenshots::instance() const
{
    return m_item;
}

QString InstanceScreenshots::folder() const
{
    return m_game.isEmpty() ? QString() : FS::PathCombine(m_game, "screenshots");
}

QString InstanceScreenshots::pathFor(const QString& id) const
{
    const auto found = std::find_if(m_shots.cbegin(), m_shots.cend(), [&id](const Shot& shot) { return shot.id == id; });
    return found == m_shots.cend() ? QString() : found->path;
}

QString InstanceScreenshots::worldKey(const QString& folder)
{
    return QStringLiteral("world:") + folder;
}

QString InstanceScreenshots::serverKey(const QString& address)
{
    // Another port is another server; the usual one is as good as none.
    QString host = address.trimmed().toLower();
    QString port;
    if (host.count(QLatin1Char(':')) == 1) {
        port = host.section(QLatin1Char(':'), 1);
        host = host.section(QLatin1Char(':'), 0, 0);
    }
    if (host.endsWith(QLatin1Char('.')))
        host.chop(1);
    return QStringLiteral("server:") + host + (port.isEmpty() || port == QLatin1String("25565") ? QString() : QLatin1Char(':') + port);
}

bool InstanceScreenshots::samePicture(const QUrl& one, const QUrl& other)
{
    if (!one.isLocalFile() || !other.isLocalFile())
        return false;
    const QFileInfo a(one.toLocalFile());
    const QFileInfo b(other.toLocalFile());
    return a == b || (a.isFile() && b.isFile() && a.size() == b.size());
}

double InstanceScreenshots::takenFromName(const QString& fileName, double fallback)
{
    static const QRegularExpression stamp(QStringLiteral("^(\\d{4})-(\\d{2})-(\\d{2})_(\\d{2})\\.(\\d{2})\\.(\\d{2})"));
    const auto match = stamp.match(fileName);
    if (!match.hasMatch())
        return fallback;
    const QDateTime when(QDate(match.captured(1).toInt(), match.captured(2).toInt(), match.captured(3).toInt()),
                         QTime(match.captured(4).toInt(), match.captured(5).toInt(), match.captured(6).toInt()));
    return when.isValid() ? static_cast<double>(when.toMSecsSinceEpoch()) : fallback;
}

void InstanceScreenshots::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    m_item = item;
    if (m_item && m_item->instance()) {
        // A session usually leaves new pictures behind.
        connect(m_item, &InstanceItem::activityChanged, this, [this] {
            if (m_item && !m_item->running() && !m_item->launching())
                m_timer.start();
        });
        look(m_item->instance()->instanceRoot(), m_item->instance()->gameRoot());
    } else {
        look({}, {});
    }
    emit instanceChanged();
}

void InstanceScreenshots::look(const QString& instanceRoot, const QString& gameRoot)
{
    if (m_book && m_saving.isActive()) {
        m_saving.stop();
        m_book->save();
    }
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    m_generation++;
    m_root = instanceRoot;
    m_game = gameRoot;
    m_shots.clear();
    m_worlds.clear();
    m_book.reset();
    m_loading = !m_game.isEmpty();
    if (!m_root.isEmpty()) {
        m_book = bookOf(m_root);
        if (m_book->hideServers())
            keep();
    }
    show();
    showFavorites();
    if (!m_game.isEmpty())
        reload();
}

// Runs on a worker. Only the names and times are read: a folder can hold thousands.
QList<InstanceScreenshots::Shot> InstanceScreenshots::scan(const QString& root, QStringList* folders)
{
    QList<Shot> out;
    const QDir top(root);
    QDirIterator it(root, { QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg") }, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo info = it.fileInfo();
        Shot shot;
        shot.path = info.absoluteFilePath();
        shot.id = top.relativeFilePath(shot.path);
        shot.name = info.fileName();
        shot.taken = takenFromName(shot.name, static_cast<double>(info.lastModified().toMSecsSinceEpoch()));
        // Some mods keep the pictures of each world in a folder of its own.
        const QStringList parts = shot.id.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (parts.size() >= 3 && parts.first() == QLatin1String("worlds"))
            shot.world = parts.at(1);
        else if (parts.size() == 2)
            shot.world = parts.first();
        out.append(shot);
    }
    std::stable_sort(out.begin(), out.end(), [](const Shot& a, const Shot& b) { return a.taken > b.taken; });
    QDirIterator dirs(root, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (dirs.hasNext())
        folders->append(dirs.next());
    return out;
}

QList<InstanceScreenshots::Found> InstanceScreenshots::found(const QString& gameRoot)
{
    QStringList folders;
    QList<Found> out;
    for (const Shot& shot : scan(FS::PathCombine(gameRoot, "screenshots"), &folders))
        out.append({ shot.id, shot.path, static_cast<qint64>(shot.taken) });
    return out;
}

void InstanceScreenshots::reload()
{
    if (m_game.isEmpty())
        return;
    const int generation = ++m_generation;
    const QString root = folder();
    const QString game = m_game;
    QPointer<InstanceScreenshots> self(this);
    (void)QtConcurrent::run([self, root, game, generation] {
        QStringList folders;
        const QList<Shot> shots = scan(root, &folders);
        const QList<Shots::Book::World> worlds = shots.isEmpty() ? QList<Shots::Book::World>() : worldsIn(game);
        QMetaObject::invokeMethod(
            qApp,
            [self, shots, folders, worlds, root, generation] {
                if (!self || generation != self->m_generation)
                    return;
                self->m_shots = shots;
                self->m_shots.removeIf([&self](const Shot& shot) { return self->m_leaving.contains(shot.path); });
                self->m_worlds = worlds;
                if (self->m_book && self->m_book->met(worlds))
                    self->keep();
                self->m_loading = false;
                // New pictures show up in the folder or in one below it.
                if (QFileInfo::exists(root)) {
                    const QStringList watched = self->m_watcher.directories();
                    for (const QString& dir : QStringList{ root } + folders) {
                        if (!watched.contains(dir))
                            self->m_watcher.addPath(dir);
                    }
                }
                self->show();
                self->readLogs(generation);
            },
            Qt::QueuedConnection);
    });
}

namespace {

struct Heard {
    QHash<QString, Shots::Place> said;
    QHash<QString, Shots::Book::Stamp> read;
};

// What the logs say that were written to since `oldest` and are not known yet, the newest first. Runs on a worker.
Heard hear(const QString& logs, const QHash<QString, Shots::Book::Stamp>& known, double oldest)
{
    static const QRegularExpression packed(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}-\\d+\\.log\\.gz$"));
    Heard heard;
    qsizetype left = kLogsAtMost;
    for (const QFileInfo& info : QDir(logs).entryInfoList({ QStringLiteral("latest.log"), QStringLiteral("*.log.gz") }, QDir::Files, QDir::Time)) {
        const QString name = info.fileName();
        if (name != QLatin1String("latest.log") && !packed.match(name).hasMatch())
            continue;
        const Shots::Book::Stamp stamp{ info.size(), info.lastModified().toMSecsSinceEpoch() };
        // Written to for the last time before the first picture without a place was taken.
        if (stamp.modified + 60'000 < oldest || --left < 0)
            break;
        if (known.value(name) == stamp)
            continue;
        bool ok = false;
        const auto places = Shots::readLog(info.absoluteFilePath(), &ok);
        if (!ok)
            continue;
        heard.read.insert(name, stamp);
        for (auto it = places.begin(); it != places.end(); ++it) {
            if (!heard.said.contains(it.key()))
                heard.said.insert(it.key(), it.value());
        }
    }
    return heard;
}

// Also one whose world was not certain, as the game may have said more since, and one from a server that was private.
bool placeOpen(const Shots::Book::Kept& kept)
{
    return kept.place.kind == Shots::Place::Kind::None || (kept.place.kind == Shots::Place::Kind::World && kept.folder.isEmpty()) ||
           (kept.place.kind == Shots::Place::Kind::Server && kept.place.name.isEmpty());
}

}  // namespace

void InstanceScreenshots::afterGame(const QString& instanceRoot, const QString& gameRoot)
{
    const auto shown = [instanceRoot] {
        return std::any_of(s_pages.cbegin(), s_pages.cend(), [&instanceRoot](const InstanceScreenshots* page) { return page->m_root == instanceRoot; });
    };
    // The page that shows it reads it by itself, and holds the book.
    if (instanceRoot.isEmpty() || gameRoot.isEmpty() || privacyUnknown() || shown())
        return;
    // Only looked at here; what is learnt goes into a fresh one, which nobody else has changed meanwhile.
    auto before = std::make_shared<Shots::Book>(instanceRoot);
    before->load();
    (void)QtConcurrent::run([before, instanceRoot, gameRoot, shown] {
        QStringList folders;
        QHash<QString, qint64> pictures;
        double oldest = 0;
        for (const Shot& shot : scan(FS::PathCombine(gameRoot, "screenshots"), &folders)) {
            pictures.insert(shot.id, static_cast<qint64>(shot.taken));
            if (placeOpen(before->kept(shot.id)) && (oldest <= 0 || shot.taken < oldest))
                oldest = shot.taken;
        }
        if (oldest <= 0)
            return;
        const Heard heard = hear(FS::PathCombine(gameRoot, "logs"), before->logs(), oldest);
        if (heard.read.isEmpty())
            return;
        const QList<Shots::Book::World> worlds = worldsIn(gameRoot);
        QMetaObject::invokeMethod(
            qApp,
            [instanceRoot, shown, heard, pictures, worlds] {
                if (privacyUnknown() || shown())
                    return;
                Shots::Book book(instanceRoot);
                book.load();
                book.learn(heard.said, heard.read, pictures, worlds);
                // When something has the file, the page reads the logs again the next time it is opened.
                book.save();
            },
            Qt::QueuedConnection);
    });
}

void InstanceScreenshots::privacyChanged(const QStringList& instanceRoots, bool shown, int tries)
{
    QStringList closed = instanceRoots;
    // A page holds the book of what it shows.
    for (InstanceScreenshots* page : std::as_const(s_pages)) {
        closed.removeAll(page->m_root);
        if (!page->m_book)
            continue;
        const bool hid = page->m_book->hideServers();
        if (shown)
            page->m_book->readAgain();
        if (hid || shown) {
            page->keep();
            page->show();
        }
        if (shown)
            page->readLogs(page->m_generation);
    }
    if (closed.isEmpty() || privacyUnknown())
        return;
    (void)QtConcurrent::run([closed, shown, tries] {
        QStringList some;
        for (const QString& root : closed) {
            QFile file(QDir(root).filePath(QString::fromLatin1(Shots::Book::kFile)));
            // One that cannot be read now is looked at again.
            if (file.exists() && (!file.open(QIODevice::ReadOnly) || file.readAll().contains("\"server\"")))
                some.append(root);
        }
        if (some.isEmpty())
            return;
        QMetaObject::invokeMethod(
            qApp,
            [some, shown, tries] {
                QStringList left;
                for (const QString& root : some) {
                    if (std::any_of(s_pages.cbegin(), s_pages.cend(), [&root](const InstanceScreenshots* page) { return page->m_root == root; }))
                        continue;
                    Shots::Book book(root);
                    book.load();
                    if (shown)
                        book.readAgain();
                    // The save takes the addresses out, also when the file can only be read by then.
                    if (!book.save().isEmpty())
                        left.append(root);
                }
                if (!left.isEmpty() && tries > 1)
                    QTimer::singleShot(5000, qApp, [left, shown, tries] { privacyChanged(left, shown, tries - 1); });
            },
            Qt::QueuedConnection);
    });
}

// The pictures are on screen by now; where they were taken comes after.
void InstanceScreenshots::readLogs(int generation)
{
    if (!m_book || privacyUnknown())
        return;
    double oldest = 0;
    QHash<QString, qint64> pictures;
    for (const Shot& shot : std::as_const(m_shots)) {
        pictures.insert(shot.id, static_cast<qint64>(shot.taken));
        if (placeOpen(m_book->kept(shot.id)) && (oldest <= 0 || shot.taken < oldest))
            oldest = shot.taken;
    }
    if (oldest <= 0)
        return;
    const QString logs = FS::PathCombine(m_game, "logs");
    const QHash<QString, Shots::Book::Stamp> known = m_book->logs();
    QPointer<InstanceScreenshots> self(this);
    (void)QtConcurrent::run([self, logs, known, oldest, pictures, generation] {
        const Heard heard = hear(logs, known, oldest);
        if (heard.read.isEmpty())
            return;
        QMetaObject::invokeMethod(
            qApp,
            [self, heard, pictures, generation] {
                if (!self || generation != self->m_generation || !self->m_book || privacyUnknown())
                    return;
                self->m_book->learn(heard.said, heard.read, pictures, self->m_worlds);
                self->m_book->hideServers();
                self->keep();
                if (!heard.said.isEmpty())
                    self->show();
            },
            Qt::QueuedConnection);
    });
}

void InstanceScreenshots::show()
{
    QHash<QString, Shots::Book::World> worlds;
    for (const Shots::Book::World& world : std::as_const(m_worlds))
        worlds.insert(world.folder, world);
    QVariantList all;
    all.reserve(m_shots.size());
    QStringList order;
    QHash<QString, QVariantMap> places;
    for (const Shot& shot : std::as_const(m_shots)) {
        const Shots::Book::Kept kept = m_book ? m_book->kept(shot.id) : Shots::Book::Kept();
        QString key;
        QString folder;
        QString name = shot.world;
        switch (kept.place.kind) {
            case Shots::Place::Kind::World:
                name = kept.place.name;
                if (kept.folder.isEmpty()) {
                    key = QStringLiteral("named:") + name;
                } else if (const auto world = worlds.constFind(kept.folder); world != worlds.cend() && world->seed == kept.seed) {
                    folder = kept.folder;
                    key = worldKey(folder);
                    // The name it goes by now.
                    name = world->name;
                } else {
                    // Deleted, and its folder may belong to another world by now.
                    key = QStringLiteral("gone:%1:%2").arg(kept.folder, kept.seed);
                }
                break;
            case Shots::Place::Kind::Server:
                // One that is kept private: its address was not written down.
                if (kept.place.name.isEmpty()) {
                    key = QStringLiteral("private:");
                    name = tr("A private server");
                    break;
                }
                key = serverKey(kept.place.name);
                name = m_serverNames.value(key, kept.place.name);
                break;
            case Shots::Place::Kind::Friend:
                key = QStringLiteral("friend:");
                name = tr("A friend's world");
                break;
            case Shots::Place::Kind::Realms:
                key = QStringLiteral("realms:");
                name = tr("Realms");
                break;
            case Shots::Place::Kind::None:
                break;
        }
        all.append(QVariantMap{ { "shotId", shot.id },
                                { "file", QUrl::fromLocalFile(shot.path) },
                                { "thumbnail", ContentImageProvider::shotUrl(shot.path) },
                                { "name", shot.name },
                                { "taken", shot.taken },
                                { "world", name },
                                { "placeKey", key } });
        if (key.isEmpty())
            continue;
        QVariantMap& place = places[key];
        if (place.isEmpty()) {
            order.append(key);
            place = { { "key", key }, { "kind", kindWord(kept.place.kind) }, { "name", name }, { "folder", folder }, { "count", 0 }, { "last", all.last() } };
        }
        place["count"] = place.value("count").toInt() + 1;
    }
    QVariantMap chosenPictures;
    for (const Shots::Book::World& world : std::as_const(m_worlds)) {
        const QString chosen = m_book ? m_book->pictureOf(world.folder, world.seed) : QString();
        if (chosen.isEmpty())
            continue;
        const QString file = pathFor(chosen);
        chosenPictures.insert(world.folder, file.isEmpty() ? QUrl() : ContentImageProvider::shotUrl(file));
    }
    QVariantList inOrder;
    for (const QString& key : std::as_const(order))
        inOrder.append(places.value(key));
    // The folder is looked at again after every change in it, also the page's own. A page with thousands of pictures
    // is not made anew for what it shows already.
    if (m_loading == m_toldLoading && all == m_all && inOrder == m_places && chosenPictures == m_worldPictures)
        return;
    m_toldLoading = m_loading;
    m_all = all;
    m_places = inOrder;
    m_worldPictures = chosenPictures;
    emit allChanged();
}

void InstanceScreenshots::showFavorites()
{
    m_favorites.clear();
    if (m_book) {
        for (const QString& id : m_book->starred())
            m_favorites.insert(id, true);
    }
    emit favoritesChanged();
}

void InstanceScreenshots::tellOthers(const std::shared_ptr<Shots::Book>& book)
{
    const QList<InstanceScreenshots*> pages = s_pages;
    for (InstanceScreenshots* page : pages) {
        if (page == this || page->m_book != book)
            continue;
        page->show();
        page->showFavorites();
    }
}

void InstanceScreenshots::keep()
{
    m_saving.start(800);
    tellOthers(m_book);
}

void InstanceScreenshots::favorite(const QStringList& ids, bool on)
{
    if (!m_book)
        return;
    if (m_book->later()) {
        say(QStringLiteral("error"), tr("Favorites cannot be changed here"), tr("They were saved by a newer version of Portal. Update Portal to change them."));
        return;
    }
    m_book->star(ids, on);
    keep();
    showFavorites();
}

void InstanceScreenshots::setServerNames(const QHash<QString, QString>& names)
{
    if (names == m_serverNames)
        return;
    m_serverNames = names;
    if (!m_shots.isEmpty())
        show();
}

void InstanceScreenshots::worldRenamed(const QString& root, const QString& folder, const QString& formerName)
{
    inBook(root, [&](Shots::Book& book) { book.renamed(folder, formerName, QDateTime::currentMSecsSinceEpoch()); });
    if (root == m_root)
        reload();
}

void InstanceScreenshots::inBook(const QString& root, const std::function<void(Shots::Book&)>& change)
{
    if (root == m_root && m_book) {
        change(*m_book);
        keep();
        showFavorites();
        return;
    }
    // This page has moved on; the instance still has its book, and another page may be showing it.
    const std::shared_ptr<Shots::Book> book = bookOf(root);
    change(*book);
    book->save();
    tellOthers(book);
}

void InstanceScreenshots::useAsCover(const QVariant& shot)
{
    const QString file = pathOf(shot);
    if (file.isEmpty() || !m_item || !m_item->library())
        return;
    m_item->library()->setCover(m_item, QUrl::fromLocalFile(file));
    say(QStringLiteral("success"), tr("Cover changed"), tr("%1 now shows this screenshot in your library.").arg(m_item->name()));
}

int InstanceScreenshots::useForWorld(const QVariant& shot, const QString& folder)
{
    const QString file = pathFor(idOf(shot));
    // A folder of the saves, and nothing above it.
    if (file.isEmpty() || folder.isEmpty() || folder.contains(QLatin1Char('/')) || folder.contains(QLatin1Char('\\')) || folder.startsWith(QLatin1Char('.')))
        return 0;
    const QString world = QDir(m_game).filePath(QStringLiteral("saves/") + folder);
    QImageReader reader(file);
    // Read near the size it ends up at: the whole of a 4K picture is not needed for 64 by 64.
    if (const QSize full = reader.size(); full.isValid())
        reader.setScaledSize(full.scaled(QSize(512, 512), Qt::KeepAspectRatio));
    QByteArray before;
    if (const QString why = WorldEdit::setPicture(world, reader.read(), &before); !why.isEmpty()) {
        say(QStringLiteral("error"), tr("The world's picture was not changed"), why);
        return 0;
    }
    const auto known = std::find_if(m_worlds.cbegin(), m_worlds.cend(), [&folder](const Shots::Book::World& one) { return one.folder == folder; });
    const QString seed = known != m_worlds.cend() ? known->seed : QString();
    m_pictures.insert(++m_lastToken, { world, before, m_root, folder, seed, m_book ? m_book->pictureOf(folder, seed) : QString() });
    inBook(m_root, [&](Shots::Book& book) { book.pictured(folder, seed, idOf(shot)); });
    show();
    return m_lastToken;
}

bool InstanceScreenshots::takePictureBack(int token)
{
    if (!m_pictures.contains(token))
        return false;
    const Picture was = m_pictures.take(token);
    const QString why = WorldEdit::putPictureBack(was.worldDir, was.before);
    if (!why.isEmpty())
        say(QStringLiteral("error"), tr("The world's picture was not changed back"), why);
    if (why.isEmpty()) {
        inBook(was.root, [&was](Shots::Book& book) { book.pictured(was.folder, was.seed, was.chosen); });
        if (was.root == m_root)
            show();
    }
    return why.isEmpty();
}

void InstanceScreenshots::copy(const QStringList& ids)
{
    if (ids.size() == 1) {
        const QImage image(pathFor(ids.first()));
        if (image.isNull()) {
            say(QStringLiteral("error"), tr("The screenshot could not be read"));
            return;
        }
        QGuiApplication::clipboard()->setImage(image);
        say(QStringLiteral("success"), tr("Screenshot copied"));
        return;
    }
    QList<QUrl> urls;
    for (const QString& id : ids) {
        if (const QString path = pathFor(id); !path.isEmpty())
            urls.append(QUrl::fromLocalFile(path));
    }
    if (urls.isEmpty())
        return;
    auto* data = new QMimeData;
    data->setUrls(urls);
    QGuiApplication::clipboard()->setMimeData(data);
    say(QStringLiteral("success"), tr("%Ln screenshots copied", nullptr, static_cast<int>(urls.size())));
}

void InstanceScreenshots::saveTo(const QStringList& ids)
{
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run has no one to pick a folder.
    if (UiDriver::requested())
        return;
#endif
    QStringList files;
    for (const QString& id : ids) {
        if (const QString path = pathFor(id); !path.isEmpty())
            files.append(path);
    }
    if (files.isEmpty())
        return;
    const QString to = QFileDialog::getExistingDirectory(nullptr, tr("Choose where to save"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
    if (to.isEmpty())
        return;
    (void)QtConcurrent::run([files, to] {
        int saved = 0;
        const QDir dir(to);
        for (const QString& file : files) {
            if (QFile::copy(file, dir.filePath(freeName(dir, QFileInfo(file).fileName()))))
                saved++;
        }
        const qsizetype asked = files.size();
        QMetaObject::invokeMethod(
            qApp,
            [saved, asked, to] {
                const QString where = QFileInfo(to).fileName().isEmpty() ? QDir::toNativeSeparators(to) : QFileInfo(to).fileName();
                if (saved == asked)
                    say(QStringLiteral("success"), saved == 1 ? tr("Screenshot saved") : tr("%Ln screenshots saved", nullptr, saved), tr("In %1").arg(where));
                else
                    say(QStringLiteral("error"), asked == 1 ? tr("The screenshot was not saved") : tr("%1 of %Ln screenshots saved", nullptr, static_cast<int>(asked)).arg(saved),
                        asked == 1 ? tr("It could not be written to %1.").arg(where) : tr("The rest could not be written to %1.").arg(where));
            },
            Qt::QueuedConnection);
    });
}

void InstanceScreenshots::open(const QVariant& shot)
{
    const QString file = pathOf(shot);
    if (!file.isEmpty())
        DesktopServices::openPath(file);
}

void InstanceScreenshots::openFolder()
{
    if (!m_game.isEmpty())
        DesktopServices::openPath(folder(), true);
}

void InstanceScreenshots::showInFolder(const QVariant& shot)
{
    const QString file = pathOf(shot);
    if (file.isEmpty())
        return;
#ifdef LAUNCHER_UI_DRIVER
    if (UiDriver::requested())
        return;
#endif
#if defined(Q_OS_WIN)
    // Explorer reads its own command line and wants the quotes where they are here.
    QProcess explorer;
    explorer.setProgram(QStringLiteral("explorer.exe"));
    explorer.setNativeArguments(QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(file)));
    if (explorer.startDetached())
        return;
#elif defined(Q_OS_MACOS)
    if (QProcess::startDetached(QStringLiteral("/usr/bin/open"), { QStringLiteral("-R"), file }))
        return;
#endif
    DesktopServices::openPath(QFileInfo(file).absolutePath());
}

QSize InstanceScreenshots::sizeOf(const QVariant& shot)
{
    return QImageReader(pathOf(shot)).size();
}

QString InstanceScreenshots::uriList(const QStringList& ids) const
{
    QStringList out;
    for (const QString& id : ids) {
        if (const QString path = pathFor(id); !path.isEmpty())
            out.append(QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded));
    }
    return out.join(QStringLiteral("\r\n"));
}

void InstanceScreenshots::dropFromList(const QStringList& ids)
{
    const QSet<QString> gone(ids.begin(), ids.end());
    m_shots.removeIf([&gone](const Shot& shot) { return gone.contains(shot.id); });
    // A look at the folder that began before this still has them.
    m_timer.start();
    m_generation++;
    show();
}

void InstanceScreenshots::remove(const QStringList& ids)
{
    QList<Binned> leaving;
    QStringList known;
    for (const QString& id : ids) {
        const auto shot = std::find_if(m_shots.cbegin(), m_shots.cend(), [&id](const Shot& one) { return one.id == id; });
        if (shot == m_shots.cend() || m_leaving.contains(shot->path))
            continue;
        m_leaving.insert(shot->path, *shot);
        leaving.append({ shot->path, {}, id, m_root, m_book && m_book->starred(id) });
        known.append(id);
    }
    if (leaving.isEmpty())
        return;
    dropFromList(known);
    // The bin takes its time with each of them.
    QPointer<InstanceScreenshots> self(this);
    (void)QtConcurrent::run([self, leaving, root = m_root] {
        QList<Binned> gone;
        QList<Binned> stayed;
        bool undoable = true;
        for (Binned one : leaving) {
            if (QFileInfo::exists(one.path)) {
                if (!Bin::toBin(one.path, &one.inBin)) {
                    stayed.append(one);
                    continue;
                }
                if (one.inBin.isEmpty())
                    undoable = false;
            }
            gone.append(one);
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, root, gone, stayed, undoable] {
                if (self)
                    self->binned(root, gone, stayed, undoable);
            },
            Qt::QueuedConnection);
    });
}

void InstanceScreenshots::binned(const QString& root, const QList<Binned>& gone, const QList<Binned>& stayed, bool undoable)
{
    for (const Binned& one : gone)
        m_leaving.remove(one.path);
    QList<Shot> back;
    for (const Binned& one : stayed)
        back.append(m_leaving.take(one.path));
    if (!gone.isEmpty()) {
        QStringList ids;
        QList<Binned> known;
        for (const Binned& one : gone) {
            ids.append(one.id);
            if (!one.inBin.isEmpty())
                known.append(one);
        }
        int token = 0;
        if (undoable && !known.isEmpty()) {
            token = ++m_lastToken;
            m_binned.insert(token, known);
        }
        inBook(root, [&ids](Shots::Book& book) { book.star(ids, false); });
        emit removed(ids.size() == 1 ? ids.first().section(QLatin1Char('/'), -1) : QString(), static_cast<int>(ids.size()), token);
    }
    if (stayed.isEmpty())
        return;
    if (root != m_root) {
        say(QStringLiteral("error"), stayed.size() == 1 ? tr("A screenshot could not be deleted") : tr("%Ln screenshots could not be deleted", nullptr, static_cast<int>(stayed.size())),
            stayed.size() == 1 ? (OnWindows ? tr("It could not be moved to the recycle bin.") : tr("It could not be moved to the trash."))
                               : (OnWindows ? tr("They could not be moved to the recycle bin.") : tr("They could not be moved to the trash.")));
        return;
    }
    QStringList ids;
    for (const Shot& shot : std::as_const(back)) {
        ids.append(shot.id);
        if (pathFor(shot.id).isEmpty())
            m_shots.append(shot);
    }
    std::stable_sort(m_shots.begin(), m_shots.end(), [](const Shot& a, const Shot& b) { return a.taken > b.taken; });
    show();
    emit refused(ids);
}

void InstanceScreenshots::removeForGood(const QStringList& ids)
{
    QStringList gone;
    int stayed = 0;
    for (const QString& id : ids) {
        const QString file = pathFor(id);
        if (file.isEmpty())
            continue;
        if (!QFileInfo::exists(file) || QFile::remove(file))
            gone.append(id);
        else
            stayed++;
    }
    if (!gone.isEmpty()) {
        const QString name = gone.size() == 1 ? gone.first().section(QLatin1Char('/'), -1) : QString();
        if (m_book) {
            m_book->forget(gone);
            keep();
        }
        dropFromList(gone);
        showFavorites();
        emit removed(name, static_cast<int>(gone.size()), 0);
    }
    if (stayed > 0)
        say(QStringLiteral("error"), stayed == 1 ? tr("A screenshot could not be deleted") : tr("%Ln screenshots could not be deleted", nullptr, static_cast<int>(stayed)),
            stayed == 1 ? tr("Another program may have it open.") : tr("Another program may have them open."));
}

bool InstanceScreenshots::undoRemove(int token)
{
    const QList<Binned> list = m_binned.take(token);
    if (list.isEmpty())
        return false;
    QList<Binned> left;
    QStringList stars;
    const QString root = list.first().root;
    // Not into an instance that has been deleted since.
    const bool there = QFileInfo(root).isDir();
    for (const Binned& one : list) {
        if (!there) {
            left.append(one);
            continue;
        }
        QDir().mkpath(QFileInfo(one.path).absolutePath());
        // The bin may be on another drive, where a rename is not enough. A new picture of the same name is not written over.
        if (QFileInfo::exists(one.path) || (!QFile::rename(one.inBin, one.path) && !(QFile::copy(one.inBin, one.path) && QFile::remove(one.inBin))))
            left.append(one);
        else if (one.favorite)
            stars.append(one.id);
    }
    if (!stars.isEmpty())
        inBook(root, [&stars](Shots::Book& book) { book.star(stars, true); });
    reload();
    if (!left.isEmpty()) {
        m_binned.insert(token, left);
        say(QStringLiteral("error"), left.size() == 1 ? tr("Could not restore a screenshot") : tr("Could not restore %Ln screenshots", nullptr, static_cast<int>(left.size())),
            left.size() == 1 ? (OnWindows ? tr("It may still be in the recycle bin.") : tr("It may still be in the trash."))
                             : (OnWindows ? tr("They may still be in the recycle bin.") : tr("They may still be in the trash.")));
    }
    return left.size() < list.size();
}

}  // namespace Portal
