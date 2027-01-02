// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceItem.h"
#include "InstanceCfgRules.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTimer>
#include <QUrlQuery>
#include <QtConcurrentRun>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "InstanceScreenshots.h"
#include "ShellLibrary.h"
#include "UpdatesBackend.h"
#include "ContentImageProvider.h"
#include "crashfix/ModHold.h"
#include "minecraft/InstanceReady.h"
#include "updates/PackChange.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverParse.h"
#include "launch/LaunchTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"

namespace Portal {

namespace {

QString loaderName(const QString& uid)
{
    if (uid == QLatin1String("net.fabricmc.fabric-loader"))
        return QStringLiteral("Fabric");
    if (uid == QLatin1String("org.quiltmc.quilt-loader"))
        return QStringLiteral("Quilt");
    if (uid == QLatin1String("net.neoforged"))
        return QStringLiteral("NeoForge");
    if (uid == QLatin1String("net.minecraftforge"))
        return QStringLiteral("Forge");
    if (uid == QLatin1String("com.mumfrey.liteloader"))
        return QStringLiteral("LiteLoader");
    return {};
}

qint64 stampOf(const QString& path)
{
    const QFileInfo info(path);
    return info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0;
}

// Mean colour of a picture, read small. Safe to call from a worker thread.
QColor averageColor(const QString& path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize full = reader.size();
    if (full.isValid())
        reader.setScaledSize(full.scaled(64, 36, Qt::KeepAspectRatio));
    QImage image = reader.read();
    if (image.isNull())
        return QColor(Qt::transparent);
    image = image.scaled(32, 18, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    quint64 r = 0, g = 0, b = 0;
    for (int y = 0; y < image.height(); y++) {
        const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); x++) {
            r += qRed(line[x]);
            g += qGreen(line[x]);
            b += qBlue(line[x]);
        }
    }
    const quint64 n = static_cast<quint64>(image.width()) * static_cast<quint64>(image.height());
    return QColor(static_cast<int>(r / n), static_cast<int>(g / n), static_cast<int>(b / n));
}

// What a picture the person chose is like: how large, and the colours it is made of.
struct PictureFacts {
    QSize size;
    QList<QColor> swatches;
};

PictureFacts factsOf(const QString& path)
{
    PictureFacts out;
    QImageReader reader(path);
    reader.setAutoTransform(true);
    out.size = reader.size();
    if (!out.size.isValid())
        return out;
    reader.setScaledSize(out.size.scaled(64, 64, Qt::KeepAspectRatio));
    out.swatches = Poster::swatches(reader.read());
    return out;
}

// Runs on a worker thread: only plain files, no launcher objects.
Store::Details scan(const QString& root, const QString& gameRoot, const Store::Details& cached, bool force)
{
    const QString packPath = root + QStringLiteral("/mmc-pack.json");
    const QString modsPath = gameRoot + QStringLiteral("/mods");
    const QString shotsPath = gameRoot + QStringLiteral("/screenshots");
    const QString sessionShot = gameRoot + QStringLiteral("/.portal/last-session.png");

    const qint64 stamp = std::max({ stampOf(packPath), stampOf(modsPath), stampOf(shotsPath), stampOf(sessionShot) });
    Q_UNUSED(force);

    Store::Details out;
    out.stamp = stamp;

    // A version file that is missing, cut off, or has no game in it leaves the
    // facts empty; that must not read as a vanilla instance.
    QFile pack(packPath);
    if (pack.open(QIODevice::ReadOnly)) {
        QJsonParseError error;
        const QJsonDocument doc = QJsonDocument::fromJson(pack.readAll(), &error);
        if (error.error == QJsonParseError::NoError && doc.isObject()) {
            const QJsonArray components = doc.object()["components"].toArray();
            for (const auto& value : components) {
                const QJsonObject component = value.toObject();
                if (component["disabled"].toBool())
                    continue;
                const QString uid = component["uid"].toString();
                QString version = component["version"].toString();
                if (version.isEmpty())
                    version = component["cachedVersion"].toString();
                if (uid == QLatin1String("net.minecraft")) {
                    out.mcVersion = version;
                } else if (const QString loader = loaderName(uid); !loader.isEmpty()) {
                    out.loader = loader;
                    out.loaderVersion = version;
                }
            }
        }
    }
    out.unreadable = out.mcVersion.isEmpty();

    const QDir mods(modsPath);
    if (mods.exists())
        // Mods that are switched off are still this instance's mods, and the Content tab counts them.
        out.modCount = static_cast<int>(mods.entryList({ QStringLiteral("*.jar"), QStringLiteral("*.jar.disabled"), QStringLiteral("*.zip"), QStringLiteral("*.zip.disabled"), QStringLiteral("*.litemod"), QStringLiteral("*.litemod.disabled") }, QDir::Files).size());

    // The newest picture of the game itself. Pictures of a menu are passed over; only
    // the few newest are opened, and only when something in the folders changed.
    out.shotJudged = true;
    if (cached.shotJudged && out.stamp == cached.stamp && (cached.screenshot.isEmpty() || QFileInfo::exists(cached.screenshot))) {
        out.screenshot = cached.screenshot;
    } else {
        QFileInfoList newest;
        const QDir shots(shotsPath);
        if (shots.exists())
            newest = shots.entryInfoList({ QStringLiteral("*.png") }, QDir::Files, QDir::Time).mid(0, 6);
        if (QFileInfo::exists(sessionShot))
            newest.append(QFileInfo(sessionShot));
        std::stable_sort(newest.begin(), newest.end(),
                         [](const QFileInfo& a, const QFileInfo& b) { return a.lastModified() > b.lastModified(); });
        for (const QFileInfo& shot : newest) {
            const QImage picture(shot.absoluteFilePath());
            if (Poster::looksLikeMenu(picture))
                continue;
            out.screenshot = shot.absoluteFilePath();
            // It is in hand at full size here, so its small ones are made now and the cover is quick the first time too.
            ContentImageProvider::keepSmall(out.screenshot, picture);
            break;
        }
    }
    if (!out.screenshot.isEmpty()) {
        if (out.screenshot == cached.screenshot && out.stamp == cached.stamp && !cached.shotColor.isEmpty()) {
            out.shotColor = cached.shotColor;
        } else {
            const QColor color = averageColor(out.screenshot);
            out.shotColor = color.alpha() > 0 ? color.name() : QString();
        }
    }
    return out;
}

// One watcher for every instance of a library. On Windows each QFileSystemWatcher
// starts threads of its own, so one per instance came to a thousand threads in a big
// library; a shared one needs a thread per 63 folders.
class SharedWatch : public QObject {
   public:
    explicit SharedWatch(QObject* parent) : QObject(parent), m_watcher(this)
    {
        connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &SharedWatch::changed);
        connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &SharedWatch::changed);
    }

    static SharedWatch* of(QObject* library)
    {
        static QHash<QObject*, QPointer<SharedWatch>> all;
        QPointer<SharedWatch>& slot = all[library];
        if (!slot)
            slot = new SharedWatch(library);
        return slot;
    }

    // `onChange` runs when any of the owner's paths changes; the owner going away ends it.
    void add(QObject* owner, const QStringList& paths, std::function<void()> onChange)
    {
        if (!m_entries.contains(owner))
            connect(owner, &QObject::destroyed, this, [this, owner] { forget(owner); });
        Entry& entry = m_entries[owner];
        entry.onChange = std::move(onChange);
        for (const QString& path : paths) {
            if (entry.paths.contains(path))
                continue;
            entry.paths.append(path);
            QList<QObject*>& owners = m_owners[path];
            owners.append(owner);
            if (owners.size() == 1)
                m_pending.append(path);
        }
        // Handing the watcher one path at a time costs a few milliseconds each, so
        // the instances that arrive together are added together.
        if (!m_pending.isEmpty() && !m_flushQueued) {
            m_flushQueued = true;
            QMetaObject::invokeMethod(this, &SharedWatch::flush, Qt::QueuedConnection);
        }
    }

    // A file that was replaced drops out of the watcher; it is put back once it exists again.
    void rewatch(const QString& path)
    {
        if (!m_watcher.files().contains(path) && !m_watcher.directories().contains(path) && QFileInfo::exists(path))
            m_watcher.addPath(path);
    }

   private:
    struct Entry {
        QStringList paths;
        std::function<void()> onChange;
    };

    void flush()
    {
        m_flushQueued = false;
        QStringList there;
        for (const QString& path : std::as_const(m_pending)) {
            if (m_owners.contains(path) && QFileInfo::exists(path))
                there.append(path);
        }
        m_pending.clear();
        if (!there.isEmpty())
            m_watcher.addPaths(there);
    }

    void changed(const QString& path)
    {
        const QList<QObject*> owners = m_owners.value(path);
        for (QObject* owner : owners) {
            const auto entry = m_entries.constFind(owner);
            if (entry != m_entries.constEnd() && entry->onChange)
                entry->onChange();
        }
    }

    void forget(QObject* owner)
    {
        const Entry entry = m_entries.take(owner);
        for (const QString& path : entry.paths) {
            QList<QObject*>& owners = m_owners[path];
            owners.removeAll(owner);
            if (owners.isEmpty()) {
                m_owners.remove(path);
                if (m_watcher.files().contains(path) || m_watcher.directories().contains(path))
                    m_watcher.removePath(path);
            }
        }
    }

    QFileSystemWatcher m_watcher;
    QHash<QObject*, Entry> m_entries;
    QHash<QString, QList<QObject*>> m_owners;
    QStringList m_pending;
    bool m_flushQueued = false;
};

}  // namespace

InstanceItem::InstanceItem(MinecraftInstance* instance, Library* library)
    : QObject(library), m_instance(instance), m_library(library), m_id(instance->id())
{
    m_details = library->store()->details(m_id);
    m_ready = library->store()->hasDetails(m_id);
    // Some file systems keep no birth time; 0 then says it is not known, not that it is from 1970.
    const QDateTime born = QFileInfo(instance->instanceRoot()).birthTime();
    m_created = born.isValid() ? static_cast<double>(born.toMSecsSinceEpoch()) : 0;
    m_busy = instance->isRunning();
    m_shownName = instance->name();
    m_shownIcon = instance->iconKey();
    refreshCoverColor();
    // Only what was written down the last time; the site is asked later, by the library, for all packs at once.
    refreshPackCover();
    SharedWatch* watch = SharedWatch::of(library);
    const QString packPath = instance->instanceRoot() + QStringLiteral("/mmc-pack.json");
    watch->add(this, { instance->instanceRoot(), packPath }, [this, watch, packPath] {
        watch->rewatch(packPath);
        refreshDetails(true);
    });

    connect(instance, &BaseInstance::propertiesChanged, this, [this] {
        emit changed();
        // The composed cover is made from the name and the icon.
        if (m_instance && (m_instance->name() != m_shownName || m_instance->iconKey() != m_shownIcon)) {
            m_shownName = m_instance->name();
            m_shownIcon = m_instance->iconKey();
            coverMoved();
        }
    });
    if (instance->isAside())
        m_asideState = QStringLiteral("aside");
    connect(instance, &BaseInstance::runningStatusChanged, this, [this](bool running) {
        if (running) {
            setActivity(true, m_gameUp);
        } else {
            m_progress = 0;
            m_stage.clear();
            emit progressChanged();
            setActivity(false, false);
            // A session usually leaves new screenshots and a new mod set behind.
            refreshDetails();
            if (m_instance)
                InstanceScreenshots::afterGame(m_instance->instanceRoot(), m_instance->gameRoot());
            emit changed();
        }
    });
    connect(instance, &BaseInstance::minecraftRunningChanged, this, [this](bool up) { setActivity(m_busy || up, up); });
    connect(instance, &BaseInstance::launchTaskChanged, this, &InstanceItem::attachLaunchTask);
}

QString InstanceItem::name() const
{
    // Shown as one line, whatever an old name on disk has in it (a line break pasted in years ago, say).
    return m_instance ? m_instance->name().simplified() : QString();
}

void InstanceItem::setName(const QString& name)
{
    const QString clean = name.trimmed();
    if (!m_instance || clean.isEmpty() || clean == m_instance->name())
        return;
    m_instance->setName(clean);
    // The default cover depends on the name.
    notifyCover();
}

QString InstanceItem::iconKey() const
{
    return m_instance ? m_instance->iconKey() : QString();
}

QUrl InstanceItem::icon() const
{
    QUrl url;
    url.setScheme(QStringLiteral("image"));
    url.setHost(QStringLiteral("icon"));
    url.setPath(QLatin1Char('/') + iconKey());
    url.setQuery(QStringLiteral("v=%1").arg(m_iconRevision));
    return url;
}

QString InstanceItem::group() const
{
    return APPLICATION->instances()->getInstanceGroup(m_id);
}

// What the store remembers about the pack this instance was made from.
void InstanceItem::refreshPackCover()
{
    m_pack = {};
    const QString project = packProject();
    if (!project.isEmpty())
        m_pack = m_library->packArt()->answer(packType(), project);
}

void InstanceItem::packAnswered()
{
    const PackArt::Answer before = m_pack;
    refreshPackCover();
    if (!(before == m_pack))
        coverMoved();
}

// Only the composed cover hears of it: nothing about the instance itself changed, so the library is
// not told to look at everything again.
void InstanceItem::iconFactsArrived()
{
    coverMoved();
}

QString InstanceItem::packType() const
{
    return m_instance && m_instance->isManagedPack() ? m_instance->getManagedPackType() : QString();
}

QString InstanceItem::packProject() const
{
    return m_instance && m_instance->isManagedPack() ? m_instance->getManagedPackID() : QString();
}

QVariantMap InstanceItem::pack() const
{
    if (packProject().isEmpty())
        return {};
    const QString type = packType();
    QVariantMap out{ { "type", type }, { "project", packProject() }, { "version", m_instance->getManagedPackVersionName() } };
    // The site's own name for it when it has answered, else the one the instance was made with.
    out.insert("title", m_pack.title.isEmpty() ? m_instance->getManagedPackName() : m_pack.title);
    out.insert("author", m_pack.author);
    out.insert("summary", m_pack.summary);
    out.insert("page", m_pack.page);
    out.insert("site", type == QLatin1String("modrinth") ? QStringLiteral("Modrinth") : type == QLatin1String("flame") ? QStringLiteral("CurseForge") : type == QLatin1String("github") ? QStringLiteral("GitHub") : type);
    return out;
}

QString InstanceItem::chosenArt() const
{
    return {};
}

QString InstanceItem::chosenFile() const
{
    const QString chosen = m_library->store()->cover(m_id);
    if (chosen.isEmpty() || chosen.startsWith(QLatin1String("art:")))
        return {};
    return QFileInfo::exists(chosen) ? chosen : QString();
}

InstanceItem::Art InstanceItem::art() const
{
    Art out;
    if (const QString file = chosenFile(); !file.isEmpty()) {
        out.kind = Art::File;
        out.url = QUrl::fromLocalFile(file);
        out.size = m_customSize;
        // Its size is read a moment after it is chosen; until then it counts as a picture that fills.
        out.fills = !m_customSize.isValid() || Poster::fit(m_customSize) == Poster::Fit::Fill;
        return out;
    }
    if (shotIsUsable()) {
        out.kind = Art::Shot;
        out.url = ContentImageProvider::fileUrl(m_details.screenshot);
        QUrlQuery query(out.url);
        query.addQueryItem(QStringLiteral("stamp"), QString::number(stampOf(m_details.screenshot)));
        out.url.setQuery(query);
        out.fills = true;
        return out;
    }
    // A pack picture counts once it has been fetched and measured: only then is it known whether it can fill a card.
    if (!m_pack.picture.isEmpty() && m_pack.size.isValid()) {
        out.kind = Art::Pack;
        out.url = QUrl(Discovery::imageUrl(m_pack.picture));
        out.size = m_pack.size;
        out.fills = !m_pack.logo && Poster::fit(m_pack.size) == Poster::Fit::Fill;
    }
    return out;
}

QUrl InstanceItem::cover() const
{
    const Art have = art();
    return have.fills ? have.url : QUrl();
}

QUrl InstanceItem::posterMark() const
{
    const Art have = art();
    return have.kind != Art::None && !have.fills ? have.url : QUrl();
}

QSize InstanceItem::posterMarkSize() const
{
    const Art have = art();
    return have.kind != Art::None && !have.fills ? have.size : QSize();
}

int InstanceItem::iconNative() const
{
    return m_library->iconFacts(iconKey()).native;
}

const Poster::Colors& InstanceItem::poster() const
{
    if (m_posterKnown)
        return m_poster;
    const Art have = art();
    QList<QColor> swatches;
    if (have.kind == Art::File)
        swatches = m_customSwatches;
    else if (have.kind == Art::Pack)
        swatches = m_pack.swatches;
    if (swatches.isEmpty())
        swatches = m_library->iconFacts(iconKey()).swatches;
    m_poster = Poster::colors(swatches, name());
    m_posterKnown = true;
    return m_poster;
}

bool InstanceItem::shotIsUsable() const
{
    if (m_details.screenshot.isEmpty() || !m_library->screenshotCovers())
        return false;
    // Its colour is read a moment after the picture is found; until then it counts.
    const QColor mean(m_details.shotColor);
    return !mean.isValid() || mean.valueF() > 0.05;
}

bool InstanceItem::usesDefaultCover() const
{
    return !art().fills;
}

QColor InstanceItem::coverColor() const
{
    const Art have = art();
    if (!have.fills)
        return poster().ground;
    if (have.kind == Art::File)
        return m_customColor.isValid() ? m_customColor : QColor(Qt::transparent);
    if (have.kind == Art::Shot) {
        const QColor shot(m_details.shotColor);
        return shot.isValid() ? shot : QColor(Qt::transparent);
    }
    // Shown while the picture loads, with white text already on it: the picture's colour, deepened.
    return m_pack.swatches.isEmpty() ? QColor(Qt::transparent) : poster().ground;
}

void InstanceItem::coverMoved()
{
    m_posterKnown = false;
    emit coverChanged();
}

void InstanceItem::notifyCover()
{
    refreshCoverColor();
    coverMoved();
}

// A cover from a file of the person's own: read it once, off the GUI thread.
void InstanceItem::refreshCoverColor()
{
    const QString path = chosenFile();
    if (path == m_customColorPath)
        return;
    m_customColorPath = path;
    m_customColor = QColor(Qt::transparent);
    m_customSize = QSize();
    m_customSwatches.clear();
    if (path.isEmpty())
        return;
    QPointer<InstanceItem> self(this);
    (void)QtConcurrent::run([self, path] {
        const QColor color = averageColor(path);
        const PictureFacts facts = factsOf(path);
        QMetaObject::invokeMethod(
            qApp,
            [self, path, color, facts] {
                if (self && self->m_customColorPath == path) {
                    self->m_customColor = color;
                    self->m_customSize = facts.size;
                    self->m_customSwatches = facts.swatches;
                    self->coverMoved();
                }
            },
            Qt::QueuedConnection);
    });
}

bool InstanceItem::coverPixelated() const
{
    return false;
}
double InstanceItem::lastPlayed() const
{
    return m_instance ? static_cast<double>(m_instance->lastLaunch()) : 0;
}

int InstanceItem::playtime() const
{
    return m_instance ? static_cast<int>(m_instance->totalTimePlayed()) : 0;
}

bool InstanceItem::pinned() const
{
    return m_library->store()->isPinned(m_id);
}

// The pack's own update counts as one, and every mod update that is not held, skipped or set by
// the pack as one more: the same number the instance's pages and the bell give.
int InstanceItem::updateCount() const
{
    const int pack = m_instance && m_instance->hasUpdateAvailable() ? 1 : 0;
    const UpdatesBackend* updates = UpdatesBackend::active();
    return pack + (updates ? updates->countFor(m_id) : 0);
}

QString InstanceItem::shareRole() const
{
    if (!m_instance)
        return {};
    return ModrinthShared::cachedShareInfo(m_instance->instanceRoot()).role;
}

bool InstanceItem::broken() const
{
    return m_instance && m_instance->hasVersionBroken();
}

bool InstanceItem::needsAttention() const
{
    return broken() || (m_ready && m_details.unreadable);
}

void InstanceItem::correctModCount(int count)
{
    if (count < 0 || (count == modCount() && m_contentMods >= 0))
        return;
    const int before = modCount();
    m_contentMods = count;
    m_contentStamp = m_details.stamp;
    if (before != count)
        emit detailsChanged();
}

double InstanceItem::sizeBytes() const
{
    return m_library ? m_library->sizeOf(m_id) : -1;
}

QString InstanceItem::attention() const
{
    if (m_ready && m_details.unreadable)
        return tr("Its version file is missing or damaged, so the game version is not known.");
    if (broken())
        return tr("The version of the game or a loader it needs is broken.");
    return {};
}

// "Vanilla" only when the facts were read and there is no loader. While they are
// not known the answer is empty, which the filters treat as neither.
QString InstanceItem::loader() const
{
    if (!m_ready || m_details.unreadable)
        return {};
    return m_details.loader.isEmpty() ? QStringLiteral("Vanilla") : m_details.loader;
}

QString InstanceItem::mcVersion() const
{
    if (m_ready && m_details.unreadable)
        return tr("Unknown version");
    return m_details.mcVersion;
}

Listed::Kind InstanceItem::kind() const
{
    if (!m_ready || m_details.unreadable)
        return Kind::Unknown;
    return m_details.loader.isEmpty() ? Kind::Vanilla : Kind::Modded;
}

QString InstanceItem::notes() const
{
    return m_instance ? m_instance->notes() : QString();
}

void InstanceItem::setNotes(const QString& notes)
{
    if (m_instance && m_instance->notes() != notes)
        m_instance->setNotes(notes);
}

QString InstanceItem::folder() const
{
    return m_instance ? m_instance->instanceRoot() : QString();
}

void InstanceItem::markLaunchRequested()
{
    m_reachedGame = false;
    if (!m_launchEnd.isEmpty())
        endLaunch(QString(), QString());
    m_progress = 0;
    m_stage = tr("Getting ready");
    emit progressChanged();
    setActivity(true, false);
}

void InstanceItem::markLaunchOver()
{
    if (m_instance && m_instance->isRunning())
        return;
    setActivity(false, false);
}

void InstanceItem::setFetching(bool on, double progress, const QString& stage)
{
    const bool moved = m_fetching != on;
    m_fetching = on;
    m_progress = on ? progress : 0;
    m_stage = on ? stage : QString();
    emit progressChanged();
    if (moved)
        emit activityChanged();
}

void InstanceItem::bumpIcon()
{
    m_iconRevision++;
    emit changed();
    // The composed cover takes its colours from the icon.
    coverMoved();
}

void InstanceItem::setActivity(bool busy, bool gameUp)
{
    if (m_busy == busy && m_gameUp == gameUp)
        return;
    m_busy = busy;
    m_gameUp = gameUp;
    if (gameUp)
        m_reachedGame = true;
    emit activityChanged();
    m_library->activityChangedFor(this);
}

void InstanceItem::endLaunch(const QString& how, const QString& detail, const QString& fix, const QString& fixLabel)
{
    if (m_launchEnd == how && m_launchEndDetail == detail && m_launchEndFix == fix)
        return;
    m_launchEnd = how;
    m_launchEndDetail = detail;
    m_launchEndFix = fix;
    m_launchEndFixLabel = fixLabel;
    emit launchEndChanged();
    if (how.isEmpty())
        return;
    // Said for a moment, long enough to be read, and then the buttons are plain Play again.
    const int turn = ++m_endTurn;
    QTimer::singleShot(how == QLatin1String("failed") ? 8000 : 3000, this, [this, turn] {
        if (turn == m_endTurn)
            endLaunch(QString(), QString());
    });
}

void InstanceItem::setPlayStage(const QString& stage, double progress)
{
    if (!stage.isEmpty())
        m_stage = stage;
    if (progress >= 0)
        m_progress = progress;
    else if (progress > -1.5)
        m_progress = 0;
    emit progressChanged();
}

void InstanceItem::playEnded(const QString& how, const QString& detail, const QString& fix, const QString& fixLabel)
{
    m_progress = 0;
    m_stage.clear();
    emit progressChanged();
    endLaunch(how, detail, fix, fixLabel);
    markLaunchOver();
}

void InstanceItem::stageLaunch(const QString& state, double progress, const QString& stage)
{
    if (state == QLatin1String("preparing")) {
        markLaunchRequested();
    } else if (state == QLatin1String("stage")) {
        if (!m_busy)
            markLaunchRequested();
        m_progress = progress;
        m_stage = stage;
        emit progressChanged();
    } else if (state == QLatin1String("running")) {
        m_progress = 0;
        m_stage.clear();
        emit progressChanged();
        setActivity(true, true);
    } else if (state == QLatin1String("fetching")) {
        // The game files coming down without a launch, as "Download all game files now" does it.
        setFetching(true, progress, stage);
    } else if (state == QLatin1String("fetched")) {
        setFetching(false);
    } else {
        // failed, cancelled, or the game closed
        m_progress = 0;
        m_stage.clear();
        emit progressChanged();
        if (state == QLatin1String("failed") || state == QLatin1String("cancelled"))
            endLaunch(state, stage);
        setActivity(false, false);
    }
}

void InstanceItem::attachLaunchTask(LaunchTask* task)
{
    if (!task)
        return;
    m_reachedGame = m_gameUp;
    // A start that ends before the game is up is said on every Play for a moment. Once the
    // game was up, an end is the game closing or crashing, which is told elsewhere.
    // A start from the new window is told by its run instead, which also knows a cancel from a failure.
    connect(task, &Task::failed, this, [this](QString reason) {
        if (!m_reachedGame && !m_driven)
            endLaunch(QStringLiteral("failed"), reason.trimmed());
    });
    connect(task, &Task::aborted, this, [this] {
        if (!m_reachedGame && !m_driven)
            endLaunch(QStringLiteral("cancelled"), QString());
    });
    connect(task, &Task::progress, this, [this](qint64 current, qint64 total) {
        m_progress = total > 0 ? static_cast<double>(current) / static_cast<double>(total) : 0;
        emit progressChanged();
    });
    connect(task, &Task::status, this, [this](const QString& status) {
        m_stage = status;
        emit progressChanged();
    });
    // Steps that download things hand their own task over for progress.
    connect(task, &LaunchTask::requestProgress, this, [this](Task* step) {
        if (!step)
            return;
        connect(step, &Task::progress, this, [this](qint64 current, qint64 total) {
            m_progress = total > 0 ? static_cast<double>(current) / static_cast<double>(total) : 0;
            emit progressChanged();
        });
        connect(step, &Task::status, this, [this](const QString& status) {
            m_stage = status;
            emit progressChanged();
        });
    });
}

void InstanceItem::refreshDetails(bool force)
{
    if (!m_instance)
        return;
    if (m_scanning) {
        m_rescan = true;
        return;
    }
    m_scanning = true;
    const QString root = m_instance->instanceRoot();
    const QString gameRoot = m_instance->gameRoot();
    const Store::Details cached = m_details;
    QPointer<InstanceItem> self(this);
    (void)QtConcurrent::run([self, root, gameRoot, cached, force] {
        const Store::Details fresh = scan(root, gameRoot, cached, force);
        const bool searched = QFileInfo::exists(ModHold::journalOf(root));
        // Changes of the whole pack that were never finished, and the oldest that could still be undone.
        ::Updates::PackChange::clean(root);
        QMetaObject::invokeMethod(
            qApp,
            [self, fresh, searched] {
                if (!self)
                    return;
                // A search for a broken mod that was cut off (Portal closed, or a copy or a drive that brought one
                // along): what it had switched off goes back on as soon as the instance is seen.
                if (searched && self->m_instance)
                    InstanceReady::unsettled(self->m_instance);
                self->applyDetails(fresh);
            },
            Qt::QueuedConnection);
    });
}

void InstanceItem::applyDetails(const Store::Details& details)
{
    m_scanning = false;
    const bool wasReady = m_ready;
    const bool sameFacts = details.mcVersion == m_details.mcVersion && details.loader == m_details.loader &&
                           details.loaderVersion == m_details.loaderVersion && details.modCount == m_details.modCount &&
                           details.unreadable == m_details.unreadable;
    const bool sameShot = details.screenshot == m_details.screenshot && details.shotColor == m_details.shotColor &&
                          details.shotJudged == m_details.shotJudged;
    const bool sameStamp = details.stamp == m_details.stamp;
    m_details = details;
    m_ready = true;
    if (!sameStamp || !sameFacts || !sameShot)
        m_library->store()->setDetails(m_id, details);
    if (!sameFacts || !wasReady) {
        emit detailsChanged();
        // The Modded filter, the version sort and the search read these, so the
        // library view has to hear about it.
        m_library->detailsArrived();
    }
    if (!sameShot)
        coverMoved();
    if (m_rescan) {
        m_rescan = false;
        refreshDetails(true);
    }
}

}  // namespace Portal

QString Portal::InstanceItem::leftOut() const
{
    if (!m_instance)
        return {};
    const auto settings = m_instance->settings();
    if (!settings->contains(InstanceCfgRules::ImportRemoved))
        return {};
    return InstanceCfgRules::inWords(InstanceCfgRules::removedNames(settings->get(InstanceCfgRules::ImportRemoved).toString()));
}
