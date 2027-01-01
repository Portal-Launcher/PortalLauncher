// SPDX-License-Identifier: GPL-3.0-only
#include "RecipeLookup.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMutex>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickTextureFactory>
#include <QtConcurrentRun>

#include <algorithm>

#include "Application.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "Version.h"
#include "linkcheck/ZipWalk.h"
#include "minecraft/MinecraftInstance.h"
#include "net/ApiHeaderProxy.h"
#include "net/HttpMetaCache.h"
#include "net/NetJob.h"
#include "net/Request.h"
#include "packsource/PackPiecesTask.h"
#include "recipes/JarPick.h"

namespace Portal {

namespace {

constexpr int UNUSED_DAYS = 60;
// What was fetched of the mods somebody looked into.
constexpr int KEPT_MODS = 40;
// When a site doesn't hand out parts of a file, one up to this size is fetched whole.
constexpr qint64 WHOLE = 40 * 1024 * 1024;

QMutex s_lock;
QHash<QString, std::weak_ptr<Recipes::ItemPictures>> s_books;

QString lend(const std::shared_ptr<Recipes::ItemPictures>& pictures)
{
    static int s_count = 0;
    const QMutexLocker locked(&s_lock);
    s_books.removeIf([](const QHash<QString, std::weak_ptr<Recipes::ItemPictures>>::iterator it) { return it->expired(); });
    const QString name = QString::number(++s_count);
    s_books.insert(name, pictures);
    return name;
}

QString pictureOf(const QString& book, const QByteArray& thing)
{
    return QStringLiteral("image://recipe/%1/%2").arg(book, QString::fromUtf8(thing));
}

// What an item without a picture gets: a plain tile with the first letter of its id. Grey, which is seen in either look.
QImage tileFor(const QByteArray& thing, int side)
{
    QImage out(side, side, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(128, 128, 140, 60));
    const qreal edge = side * 0.1;
    painter.drawRoundedRect(QRectF(edge, edge, side - 2 * edge, side - 2 * edge), side * 0.12, side * 0.12);
    QFont font = painter.font();
    font.setPixelSize(std::max(8, side * 4 / 10));
    font.setWeight(QFont::DemiBold);
    painter.setFont(font);
    painter.setPen(QColor(140, 140, 152));
    painter.drawText(out.rect(), Qt::AlignCenter, QString::fromUtf8(thing.sliced(thing.indexOf(':') + 1).first(1)).toUpper());
    return out;
}

class Response : public QQuickImageResponse {
   public:
    // On a worker. The engine keeps the response until it has said `finished`.
    void run(const QString& id, int side)
    {
        const qsizetype slash = id.indexOf(QLatin1Char('/'));
        const QByteArray thing = id.sliced(slash + 1).toUtf8();
        if (!m_cancelled && slash > 0 && !thing.isEmpty()) {
            std::shared_ptr<Recipes::ItemPictures> pictures;
            {
                const QMutexLocker locked(&s_lock);
                pictures = s_books.value(id.first(slash)).lock();
            }
            if (pictures)
                m_image = pictures->picture(thing, side);
            if (m_image.isNull())
                m_image = tileFor(thing, side);
        }
        emit finished();
    }

    QQuickTextureFactory* textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    void cancel() override { m_cancelled = true; }

   private:
    QImage m_image;
    std::atomic_bool m_cancelled{ false };
};

// Zips and folders in a folder of data packs.
QStringList packsIn(const QString& folder)
{
    QStringList out;
    const QFileInfoList all = QDir(folder).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo& one : all) {
        if (one.isDir() ? QFileInfo(one.filePath() + QStringLiteral("/data")).isDir() : one.suffix().compare(QLatin1String("zip"), Qt::CaseInsensitive) == 0 || one.suffix().compare(QLatin1String("jar"), Qt::CaseInsensitive) == 0)
            out.append(one.absoluteFilePath());
    }
    return out;
}

// Which of the two layouts the game itself has, which is the one it reads from mods as well.
bool readsNewLayout(const QString& jar, bool otherwise)
{
    QFile file(jar);
    if (!file.open(QIODevice::ReadOnly) || file.size() == 0)
        return otherwise;
    uchar* bytes = file.map(0, file.size());
    if (!bytes)
        return otherwise;
    bool out = otherwise;
    LinkCheck::walkZip(QByteArrayView(bytes, file.size()), [&out](const LinkCheck::ZipFile& entry) {
        const bool now = entry.name.startsWith("data/minecraft/recipe/");
        if (!now && !entry.name.startsWith("data/minecraft/recipes/"))
            return true;
        out = now;
        return false;
    });
    file.unmap(bytes);
    return out;
}

QString languageOf(const QString& gameFolder)
{
    QFile options(QDir(gameFolder).filePath(QStringLiteral("options.txt")));
    if (options.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!options.atEnd()) {
            const QByteArray line = options.readLine().trimmed();
            if (line.startsWith("lang:"))
                return QString::fromUtf8(line.sliced(5)).toLower();
        }
    }
    return QStringLiteral("en_us");
}

// Everything the game would read, in its order. On the worker: a pack has a thousand files to look at.
void fill(Recipes::Places* places, const QString& gameFolder, const QString& modsFolder, const QString& packsFolder)
{
    places->language = languageOf(gameFolder);
    places->newLayout = readsNewLayout(places->gameJar, places->newLayout);
    const QFileInfoList mods = QDir(modsFolder).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files, QDir::Name);
    for (const QFileInfo& mod : mods)
        places->mods.append(mod.absoluteFilePath());
    const QDir game(gameFolder);
    // Where packs keep data packs for every world, and what KubeJS adds itself.
    for (const char* folder : { "config/openloader/data", "config/openloader/packs", "config/paxi/datapacks", "global_packs/required_data" })
        places->packs += packsIn(game.filePath(QLatin1String(folder)));
    places->packs += packsIn(packsFolder);
    if (QFileInfo(game.filePath(QStringLiteral("kubejs/data"))).isDir())
        places->packs.append(game.filePath(QStringLiteral("kubejs")));
    const QFileInfoList worlds = QDir(game.filePath(QStringLiteral("saves"))).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo& world : worlds) {
        if (const QStringList packs = packsIn(world.filePath() + QStringLiteral("/datapacks")); !packs.isEmpty())
            places->worlds.append({ world.fileName(), packs });
    }
}

// Says whether anything of it is another file than last time.
QByteArray stampOf(const Recipes::Places& places)
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    const auto add = [&hash](const QString& path) {
        const QFileInfo info(path);
        hash.addData(path.toUtf8());
        hash.addData(QByteArray::number(info.size()) + '/' + QByteArray::number(info.lastModified().toMSecsSinceEpoch()) + '\n');
    };
    add(places.gameJar);
    add(places.loaderJar);
    for (const QString& path : places.mods + places.packs)
        add(path);
    for (const auto& [world, packs] : places.worlds) {
        for (const QString& path : packs)
            add(path);
    }
    hash.addData(places.language.toUtf8());
    return hash.result();
}

// What was kept for instances that are long gone.
void sweep(const QString& folder)
{
    const QFileInfoList all = QDir(folder).entryInfoList({ QStringLiteral("*.book") }, QDir::Files);
    for (const QFileInfo& file : all) {
        if (file.lastModified().daysTo(QDateTime::currentDateTime()) > UNUSED_DAYS)
            QFile::remove(file.filePath());
    }
}

void sweepMods(const QString& folder)
{
    const QFileInfoList all = QDir(folder).entryInfoList({ QStringLiteral("*.jar"), QStringLiteral("*.new*") }, QDir::Files, QDir::Time);
    for (qsizetype i = 0; i < all.size(); i++) {
        // What was cut off in the middle. Not the one another page is fetching right now.
        const bool left = all.at(i).suffix() != QLatin1String("jar");
        if (left ? all.at(i).lastModified().secsTo(QDateTime::currentDateTime()) > 3600 : i >= KEPT_MODS)
            QFile::remove(all.at(i).filePath());
    }
}

// The names in the language of the launcher, as the game writes it: "de_de".
QString spoken()
{
    const QString name = QLocale().name().toLower();
    return name.contains(QLatin1Char('_')) ? name : QStringLiteral("en_us");
}

bool numbered(const QString& version)
{
    // Names such as 25w14a belong to what came after.
    return version.contains(QLatin1Char('.'));
}

bool hasNewLayout(const QString& version)
{
    return !numbered(version) || !(Version(version) < Version(QStringLiteral("1.21")));
}

// The jar of this version of Minecraft, or of the one nearest to it that is on this PC: most items are the same, and it
// is only for their names and pictures. `name` has %1 for the version.
QString nearestJar(const QString& folder, const QString& name, const QString& version, const QString& prefix = {})
{
    QString best;
    QString bestVersion;
    const QStringList all = QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& one : all) {
        const QString jar = QDir(folder).absoluteFilePath(one + QLatin1Char('/') + name.arg(one));
        if (!one.startsWith(prefix) || !QFileInfo(jar).isFile())
            continue;
        if (prefix.isEmpty()) {
            if (one == version)
                return jar;
            if (!numbered(one) || hasNewLayout(one) != hasNewLayout(version) || Version(one) < Version(QStringLiteral("1.13")))
                continue;
        }
        // The first one after it, or else the last one before it.
        const bool after = prefix.isEmpty() && !(Version(one) < Version(version));
        const bool bestAfter = prefix.isEmpty() && !best.isEmpty() && !(Version(bestVersion) < Version(version));
        const bool better = best.isEmpty() || (after != bestAfter ? after : after ? Version(one) < Version(bestVersion) : Version(bestVersion) < Version(one));
        if (better) {
            best = jar;
            bestVersion = one;
        }
    }
    return best;
}

// "create:sequenced_assembly": "Sequenced assembly"
QString typeName(const QByteArray& type)
{
    QString out = QString::fromUtf8(type.sliced(type.indexOf(':') + 1)).section(QLatin1Char('/'), -1);
    out.replace(QLatin1Char('_'), QLatin1Char(' '));
    if (!out.isEmpty())
        out[0] = out.at(0).toUpper();
    return out;
}

}  // namespace

RecipeImages::RecipeImages()
{
    m_pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 1, 4));
}

RecipeImages::~RecipeImages()
{
    m_pool.waitForDone();
}

QQuickImageResponse* RecipeImages::requestImageResponse(const QString& id, const QSize& requestedSize)
{
    auto* response = new Response;
    const int side = std::clamp(std::max(requestedSize.width(), requestedSize.height()), 16, 256);
    // A turn later, so the engine listens for `finished` before anything can say it.
    QMetaObject::invokeMethod(
        response, [this, response, id, side] { m_pool.start([response, id, side] { response->run(id, side); }); }, Qt::QueuedConnection);
    return response;
}

QVariant RecipeItems::data(const QModelIndex& index, int role) const
{
    if (!m_book || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const int number = m_items.at(index.row());
    switch (role) {
        case Qt::DisplayRole:
        case NameRole:
            return m_book->name(number);
        case OwnerRole:
            return m_book->ownerOf(m_book->thing(number));
        case NumberRole:
            return number;
        case PictureRole:
            return pictureOf(m_pictures, m_book->thing(number));
        default:
            return {};
    }
}

QHash<int, QByteArray> RecipeItems::roleNames() const
{
    return { { NameRole, "itemName" }, { OwnerRole, "owner" }, { NumberRole, "number" }, { PictureRole, "picture" } };
}

void RecipeItems::show(const std::shared_ptr<Recipes::Book>& book, const QString& pictures, const QList<int>& items)
{
    beginResetModel();
    m_book = book;
    m_pictures = pictures;
    m_items = items;
    endResetModel();
    emit countChanged();
}

// Shared with the worker, which may still be at it when the page is gone.
struct RecipeLookup::Job {
    bool ofFile = false;
    Recipes::Places places;
    QString gameFolder;
    QString modsFolder;
    QString packsFolder;
    QString aboutGame;
    QString cacheFile;
    QByteArray was;
    std::atomic_bool stop{ false };
    std::atomic_int read{ 0 };
    std::atomic_int files{ 0 };
    QByteArray stamp;
    bool same = false;
    qint64 took = 0;
    std::shared_ptr<Recipes::Book> book;
    std::shared_ptr<Recipes::ItemPictures> pictures;
};

RecipeLookup::RecipeLookup(QObject* parent) : QObject(parent)
{
    m_tell.setInterval(80);
    connect(&m_tell, &QTimer::timeout, this, [this] {
        if (!m_job)
            return;
        m_read = m_job->read;
        m_files = m_job->files;
        emit progressed();
    });
}

RecipeLookup::~RecipeLookup()
{
    if (m_fetch) {
        m_fetch->disconnect(this);
        m_fetch->abort();
    }
    if (m_job)
        m_job->stop = true;
}

void RecipeLookup::registerTypes(const char* uri)
{
    qmlRegisterType<RecipeLookup>(uri, 1, 0, "RecipeLookup");
    qmlRegisterUncreatableType<RecipeItems>(uri, 1, 0, "RecipeItems", QStringLiteral("The items come from a RecipeLookup"));
}

QObject* RecipeLookup::instance() const
{
    return m_instance;
}

void RecipeLookup::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_instance)
        return;
    m_instance = item;
    drop();
    emit targetChanged();
    if (m_active)
        begin();
}

void RecipeLookup::setFile(const QVariantMap& file)
{
    if (file == m_file)
        return;
    const bool same = file.value(QStringLiteral("url")) == m_file.value(QStringLiteral("url")) && file.value(QStringLiteral("gameVersion")) == m_file.value(QStringLiteral("gameVersion"));
    m_file = file;
    if (!same)
        drop();
    emit targetChanged();
    if (m_active && !same)
        begin();
}

void RecipeLookup::retry()
{
    if (m_state == QLatin1String("failed"))
        begin();
}

void RecipeLookup::setState(const QString& state)
{
    m_state = state;
    emit changed();
}

void RecipeLookup::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    emit targetChanged();
    if (active)
        begin();
}

void RecipeLookup::drop()
{
    if (m_job)
        m_job->stop = true;
    m_job.reset();
    if (m_fetch) {
        m_fetch->disconnect(this);
        m_fetch->abort();
        m_fetch.reset();
    }
    m_tell.stop();
    m_book.reset();
    m_drawn.reset();
    m_stamp.clear();
    m_search.clear();
    m_group.clear();
    m_grouped.clear();
    m_back.clear();
    m_items.show({}, {}, {});
    show(-1);
    m_state = QStringLiteral("none");
    emit searchChanged();
    emit changed();
}

// Also when it was read already: a mod may have been added since.
void RecipeLookup::begin()
{
    if (m_job || m_fetch)
        return;
    if (!m_file.isEmpty())
        return beginFile();
    if (!m_instance || !m_instance->instance())
        return;
    MinecraftInstance* instance = m_instance->instance();
    auto job = std::make_shared<Job>();
    job->gameFolder = instance->gameRoot();
    job->modsFolder = instance->modsRoot();
    job->packsFolder = instance->dataPacksDir();
    job->was = m_stamp;
    const QString version = m_instance->mcVersion();
    if (numbered(version) && Version(version) < Version(QStringLiteral("1.13")))
        return setState(QStringLiteral("old"));
    Recipes::Places& places = job->places;
    places.newLayout = hasNewLayout(version);
    const QDir libraries(APPLICATION->metacache()->getBasePath(QStringLiteral("libraries")));
    places.gameJar = libraries.absoluteFilePath(QStringLiteral("com/mojang/minecraft/%1/minecraft-%1-client.jar").arg(version));
    job->aboutGame = QDir(APPLICATION->metacache()->getBasePath(QStringLiteral("meta"))).absoluteFilePath(QStringLiteral("net.minecraft/%1.json").arg(version));
    const QString loader = m_instance->loader();
    const QString loaderVersion = m_instance->loaderVersion();
    if (loader == QLatin1String("NeoForge")) {
        places.loader = QStringLiteral("neoforge");
        places.loaderJar = libraries.absoluteFilePath(QStringLiteral("net/neoforged/neoforge/%1/neoforge-%1-universal.jar").arg(loaderVersion));
    } else if (loader == QLatin1String("Forge")) {
        places.loader = QStringLiteral("forge");
        places.loaderJar = libraries.absoluteFilePath(QStringLiteral("net/minecraftforge/forge/%1-%2/forge-%1-%2-universal.jar").arg(version, loaderVersion));
    } else if (loader == QLatin1String("Fabric")) {
        places.loader = QStringLiteral("fabricloader");
    } else if (loader == QLatin1String("Quilt")) {
        places.loader = QStringLiteral("quilt_loader");
    }
    const QString folder = FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache/recipes"));
    job->cacheFile = QDir(folder).absoluteFilePath(QString::fromLatin1(QCryptographicHash::hash(job->gameFolder.toUtf8(), QCryptographicHash::Sha1).toHex().first(20)) + QStringLiteral(".book"));
    run(job);
}

// What the file says about its items comes first, then it is read like a mod that is there.
void RecipeLookup::beginFile()
{
    if (m_book)
        return;
    const QString version = m_file.value(QStringLiteral("gameVersion")).toString();
    if (numbered(version) && Version(version) < Version(QStringLiteral("1.13")))
        return setState(QStringLiteral("old"));
    const QString url = m_file.value(QStringLiteral("url")).toString();
    const QString folder = QDir(FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache/recipes/mods"))).absolutePath();
    // Another language has its names in another file of it.
    const QString jar = folder + QLatin1Char('/') + QString::fromLatin1(QCryptographicHash::hash((url + QLatin1Char('|') + spoken()).toUtf8(), QCryptographicHash::Sha1).toHex().first(20)) + QStringLiteral(".jar");
    if (QFileInfo(jar).isFile())
        return readFile(jar);
    if (!QDir().mkpath(folder))
        return setState(QStringLiteral("failed"));
    sweepMods(folder);
    fetch(jar, !PackPiecesTask::canAsk(QUrl(url)));
}

void RecipeLookup::fetch(const QString& to, bool whole)
{
    const QUrl url(m_file.value(QStringLiteral("url")).toString());
    // Two pages can be after the same one.
    static int s_count = 0;
    const QString part = QStringLiteral("%1.new%2").arg(to).arg(++s_count);
    if (whole) {
        NetJob::Ptr job(new NetJob(tr("Looking into a mod"), APPLICATION->network()));
        job->setAskRetry(false);
        auto request = Net::Request::makeFile(url, part);
        request->addHeaderProxy(std::make_unique<Net::ApiHeaderProxy>());
        job->addNetAction(request);
        m_fetch = job;
    } else {
        auto* pieces = new PackPiecesTask(url, {}, part);
        pieces->only([language = spoken()](const QList<PackPieces::Entry>& all) { return Recipes::aboutItems(all, language); });
        m_fetch.reset(pieces);
    }
    connect(m_fetch.get(), &Task::progress, this, [this](qint64 current, qint64 total) {
        m_read = static_cast<int>(current / 1024);
        m_files = static_cast<int>(total / 1024);
        emit progressed();
    });
    connect(m_fetch.get(), &Task::succeeded, this, [this, to, part] {
        m_fetch.reset();
        // Somebody else was faster, or this is the one.
        if (!QFile::rename(part, to))
            QFile::remove(part);
        if (!QFileInfo(to).isFile())
            return setState(QStringLiteral("failed"));
        readFile(to);
    });
    connect(m_fetch.get(), &Task::failed, this, [this, to, part, whole](const QString& reason) {
        qDebug() << "Could not look into the mod:" << reason;
        m_fetch.reset();
        QFile::remove(part);
        const qint64 size = m_file.value(QStringLiteral("size")).toLongLong();
        if (!whole && size > 0 && size <= WHOLE)
            return fetch(to, true);
        setState(QStringLiteral("failed"));
    });
    m_read = m_files = 0;
    emit progressed();
    setState(QStringLiteral("fetching"));
    m_fetch->start();
}

void RecipeLookup::readFile(const QString& jar)
{
    const QString version = m_file.value(QStringLiteral("gameVersion")).toString();
    auto job = std::make_shared<Job>();
    job->ofFile = true;
    Recipes::Places& places = job->places;
    places.modsOnly = true;
    places.mods = { jar };
    places.newLayout = hasNewLayout(version);
    places.language = spoken();
    places.loader = m_file.value(QStringLiteral("loader")).toString();
    if (places.loader == QLatin1String("fabric"))
        places.loader = QStringLiteral("fabricloader");
    else if (places.loader == QLatin1String("quilt"))
        places.loader = QStringLiteral("quilt_loader");
    else if (places.loader == QLatin1String("datapack"))
        places.loader.clear();
    const QDir libraries(APPLICATION->metacache()->getBasePath(QStringLiteral("libraries")));
    places.gameJar = nearestJar(libraries.absoluteFilePath(QStringLiteral("com/mojang/minecraft")), QStringLiteral("minecraft-%1-client.jar"), version);
    // What mods call iron or tin is written down in NeoForge, and Fabric's mods use the same names since 1.21.
    if (numbered(version)) {
        const QString line = version.startsWith(QLatin1String("1.")) ? version.sliced(2) + (version.count(QLatin1Char('.')) == 1 ? QStringLiteral(".0.") : QStringLiteral(".")) : version + QLatin1Char('.');
        places.loaderJar = nearestJar(libraries.absoluteFilePath(QStringLiteral("net/neoforged/neoforge")), QStringLiteral("neoforge-%1-universal.jar"), version, line);
        if (places.loaderJar.isEmpty())
            places.loaderJar = nearestJar(libraries.absoluteFilePath(QStringLiteral("net/minecraftforge/forge")), QStringLiteral("forge-%1-universal.jar"), version, version + QLatin1Char('-'));
    }
    // That of the jar which is there, which may be another version's.
    job->aboutGame = QDir(APPLICATION->metacache()->getBasePath(QStringLiteral("meta"))).absoluteFilePath(QStringLiteral("net.minecraft/%1.json").arg(QFileInfo(places.gameJar).dir().dirName()));
    // One for all of them: the game is the large part, and it is the same each time.
    job->cacheFile = FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache/recipes"), QStringLiteral("mods.book"));
    run(job);
}

void RecipeLookup::run(const std::shared_ptr<Job>& job)
{
    const QString folder = QFileInfo(job->cacheFile).absolutePath();
    m_job = job;
    m_read = m_files = 0;
    if (!m_book)
        m_state = QStringLiteral("reading");
    m_tell.start();
    auto* watcher = new QFutureWatcher<void>(this);
    connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher, job] {
        watcher->deleteLater();
        if (job == m_job)
            take(job);
    });
    watcher->setFuture(QtConcurrent::run([job, folder] {
        QElapsedTimer clock;
        clock.start();
        if (!job->ofFile)
            fill(&job->places, job->gameFolder, job->modsFolder, job->packsFolder);
        // English is in the game's jar. The other languages are among its assets, by a list each version names.
        if (QFile about(job->aboutGame); job->places.language != QLatin1String("en_us") && about.open(QIODevice::ReadOnly)) {
            const QString assets = QJsonDocument::fromJson(about.readAll()).object().value(QLatin1String("assetIndex")).toObject().value(QLatin1String("id")).toString();
            job->places.assetsIndex = QFileInfo(QStringLiteral("assets/indexes/%1.json").arg(assets)).absoluteFilePath();
            job->places.assetsObjects = QFileInfo(QStringLiteral("assets/objects")).absoluteFilePath();
        }
        job->stamp = stampOf(job->places);
        job->same = !job->was.isEmpty() && job->stamp == job->was;
        if (job->same)
            return;
        job->book = Recipes::Book::open(job->places, job->cacheFile, &job->stop, [&job](int read, int files) {
            job->read = read;
            job->files = files;
        });
        if (job->book)
            job->pictures = std::make_shared<Recipes::ItemPictures>(job->book->parts());
        job->took = clock.elapsed();
        sweep(folder);
    }));
    emit changed();
    emit progressed();
}

void RecipeLookup::take(const std::shared_ptr<Job>& job)
{
    m_job.reset();
    m_tell.stop();
    if (job->same || !job->book)
        return;
    // What was on screen is looked for again in the new book, where it has another number.
    const QByteArray item = m_book && m_item >= 0 ? m_book->thing(m_item) : QByteArray();
    m_book = job->book;
    m_drawn = job->pictures;
    m_pictures = lend(m_drawn);
    m_stamp = job->stamp;
    m_took = job->took;
    m_gameMissing = !QFileInfo(job->places.gameJar).isFile();
    m_state = (job->ofFile ? !m_book->listed().isEmpty() : m_book->recipes() > 0) ? QStringLiteral("ready") : QStringLiteral("empty");
    m_back.clear();
    m_group.clear();
    m_grouped.clear();
    list();
    show(item.isEmpty() ? -1 : m_book->find(item));
    emit searchChanged();
    emit changed();
}

QString RecipeLookup::scripts() const
{
    if (!m_book)
        return {};
    for (const auto& [id, name] : { std::pair("kubejs", "KubeJS"), std::pair("crafttweaker", "CraftTweaker"), std::pair("groovyscript", "GroovyScript") }) {
        if (m_book->has(id))
            return QLatin1String(name);
    }
    return {};
}

void RecipeLookup::setSearch(const QString& search)
{
    if (m_search == search && m_group.isEmpty())
        return;
    m_search = search;
    m_group.clear();
    m_grouped.clear();
    list();
    emit searchChanged();
}

void RecipeLookup::list()
{
    m_items.show(m_book, m_pictures, !m_book ? QList<int>() : m_group.isEmpty() ? m_book->search(m_search) : m_grouped);
}

QString RecipeLookup::itemId() const
{
    const QByteArray thing = m_book && m_item >= 0 ? m_book->thing(m_item) : QByteArray();
    return QString::fromUtf8(thing.startsWith('~') ? thing.sliced(1) : thing);
}

QString RecipeLookup::itemPicture() const
{
    return m_book && m_item >= 0 ? pictureOf(m_pictures, m_book->thing(m_item)) : QString();
}

void RecipeLookup::show(int item)
{
    m_item = item;
    m_made = m_book && item >= 0 ? m_book->madeBy(item) : QList<int>();
    m_used = m_book && item >= 0 ? m_book->usedIn(item) : QList<int>();
    emit itemChanged();
}

void RecipeLookup::open(int item)
{
    if (item < 0 || item == m_item)
        return;
    if (m_item >= 0)
        m_back.append(m_item);
    show(item);
}

void RecipeLookup::back()
{
    show(m_back.isEmpty() ? -1 : m_back.takeLast());
}

QVariantMap RecipeLookup::placeOf(const Recipes::Slot& slot) const
{
    if (slot.isEmpty())
        return {};
    const QList<QByteArray> choices = m_book->choices(slot);
    const QLocale locale;
    const Recipes::Stack& first = slot.constFirst();
    const bool measured = first.thing.startsWith('~');
    QStringList lines;
    if (choices.size() > 1) {
        constexpr int SHOWN = 6;
        QStringList names;
        for (qsizetype i = 0; i < choices.size() && i < SHOWN; i++)
            names.append(m_book->nameOf(choices.at(i)));
        lines.append(tr("Any of these: %1").arg(names.join(QStringLiteral(", "))));
        if (choices.size() > SHOWN)
            lines.append(tr("and %Ln more", nullptr, static_cast<int>(choices.size()) - SHOWN));
    } else if (!choices.isEmpty()) {
        lines.append(m_book->nameOf(choices.constFirst()));
        lines.append(m_book->ownerOf(choices.constFirst()));
    } else {
        // A tag with nothing in it that is known. Its name is all there is.
        lines.append(QString::fromUtf8(first.thing));
    }
    if (measured && first.count > 1)
        lines.append(tr("Amount: %1").arg(locale.toString(first.count)));
    if (first.percent > 0)
        lines.append(tr("Chance: %1%").arg(first.percent));
    return { { QStringLiteral("item"), choices.isEmpty() ? -1 : m_book->find(choices.constFirst()) },
             { QStringLiteral("picture"), pictureOf(m_pictures, choices.isEmpty() ? first.thing : choices.constFirst()) },
             { QStringLiteral("count"), !measured && first.count > 1 ? locale.toString(first.count) : QString() },
             { QStringLiteral("many"), choices.size() > 1 },
             { QStringLiteral("name"), choices.isEmpty() ? QString::fromUtf8(first.thing) : m_book->nameOf(choices.constFirst()) },
             { QStringLiteral("tip"), lines.join(QLatin1Char('\n')) } };
}

QVariantMap RecipeLookup::card(bool used, int index) const
{
    const QList<int>& all = used ? m_used : m_made;
    if (!m_book || index < 0 || index >= all.size())
        return {};
    const Recipes::Card card = m_book->card(all.at(index));
    static const QHash<Recipes::Kind, QString> KINDS{
        { Recipes::Kind::Shaped, QStringLiteral("shaped") },     { Recipes::Kind::Shapeless, QStringLiteral("shapeless") },
        { Recipes::Kind::Smelting, QStringLiteral("cooking") },  { Recipes::Kind::Blasting, QStringLiteral("cooking") },
        { Recipes::Kind::Smoking, QStringLiteral("cooking") },   { Recipes::Kind::Campfire, QStringLiteral("cooking") },
        { Recipes::Kind::Stonecutting, QStringLiteral("cutting") }, { Recipes::Kind::Smithing, QStringLiteral("smithing") },
        { Recipes::Kind::Other, QStringLiteral("other") }
    };
    const QLocale locale;
    QString title;
    QStringList details;
    switch (card.kind) {
        case Recipes::Kind::Shaped:
            title = tr("Crafting");
            break;
        case Recipes::Kind::Shapeless:
            title = tr("Crafting");
            if (card.in.size() > 1)
                details.append(tr("in any order"));
            break;
        case Recipes::Kind::Smelting:
            title = tr("Furnace");
            break;
        case Recipes::Kind::Blasting:
            title = tr("Blast furnace");
            break;
        case Recipes::Kind::Smoking:
            title = tr("Smoker");
            break;
        case Recipes::Kind::Campfire:
            title = tr("Campfire");
            break;
        case Recipes::Kind::Stonecutting:
            title = tr("Stonecutter");
            break;
        case Recipes::Kind::Smithing:
            title = tr("Smithing table");
            break;
        case Recipes::Kind::Other:
            title = typeName(card.type);
            details.append(m_book->ownerOf(card.type));
            break;
    }
    if (card.ticks > 0)
        details.append(tr("%1 s", "seconds").arg(locale.toString(card.ticks / 20.0, 'f', card.ticks % 20 == 0 ? 0 : 1)));
    if (card.experience > 0)
        details.append(tr("%1 XP").arg(locale.toString(static_cast<double>(card.experience), 'g', 3)));
    const auto places = [this](const QList<Recipes::Slot>& from) {
        QVariantList out;
        for (const Recipes::Slot& slot : from)
            out.append(placeOf(slot));
        return out;
    };
    return { { QStringLiteral("kind"), KINDS.value(card.kind) },
             { QStringLiteral("title"), title },
             { QStringLiteral("detail"), details.join(QStringLiteral(", ")) },
             { QStringLiteral("world"), card.world.isEmpty() ? QString() : tr("Only in the world %1").arg(card.world) },
             { QStringLiteral("width"), card.width },
             { QStringLiteral("height"), card.height },
             { QStringLiteral("in"), places(card.in) },
             { QStringLiteral("out"), places(card.out) } };
}

void RecipeLookup::openPlace(bool used, int index, bool out, int place)
{
    const QList<int>& all = used ? m_used : m_made;
    if (!m_book || index < 0 || index >= all.size())
        return;
    const Recipes::Card card = m_book->card(all.at(index));
    const QList<QByteArray> choices = m_book->choices((out ? card.out : card.in).value(place));
    if (choices.size() == 1)
        open(m_book->find(choices.constFirst()));
    if (choices.size() < 2)
        return;
    m_grouped.clear();
    for (const QByteArray& one : choices)
        m_grouped.append(m_book->find(one));
    m_search.clear();
    m_group = tr("Any of these fits");
    list();
    emit searchChanged();
}

QVariantMap RecipeLookup::probe() const
{
    return { { QStringLiteral("state"), m_state }, { QStringLiteral("ms"), m_took }, { QStringLiteral("fresh"), m_book ? m_book->fresh() : 0 }, { QStringLiteral("recipes"), recipes() },
             { QStringLiteral("leftOut"), leftOut() }, { QStringLiteral("listed"), m_items.count() }, { QStringLiteral("item"), itemName() }, { QStringLiteral("made"), made() }, { QStringLiteral("used"), used() } };
}

}  // namespace Portal
