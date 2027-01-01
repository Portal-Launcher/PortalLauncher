// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceContent.h"
#include "SystemWords.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextDocumentFragment>
#include <QUrlQuery>
#include <QtConcurrentRun>

#include <algorithm>
#include <memory>
#include <optional>

#include "ActivityLedger.h"
#include "Application.h"
#include "DateText.h"
#include "BaseInstance.h"
#include "ContentImageProvider.h"
#include "DesktopServices.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverParse.h"
#include "FileSystem.h"
#include "KeptFile.h"
#include "InstanceComponents.h"
#include "InstanceItem.h"
#include "InstanceSettings.h"
#include "ShellBin.h"
#include "ShellNotice.h"
#include "UpdatesBackend.h"
#include "discover/DiscoverMatch.h"
#include "Version.h"
#include "archive/ArchiveReader.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/mod/DataPackFolderModel.h"
#include "minecraft/mod/ModFolderModel.h"
#include "minecraft/mod/ModGroups.h"
#include "minecraft/mod/ModLoadouts.h"
#include "minecraft/mod/ModUpdateBackup.h"
#include "minecraft/mod/ResourcePackFolderModel.h"
#include "minecraft/mod/ShaderPackFolderModel.h"
#include "modplatform/CheckUpdateTask.h"
#include "modplatform/EnsureMetadataTask.h"
#include "modplatform/ModIndex.h"
#include "modplatform/PackRecord.h"
#include "modplatform/ResourceAPI.h"
#include "modplatform/flame/FlameAPI.h"
#include "modplatform/flame/FlameCheckUpdate.h"
#include "modplatform/modrinth/ModrinthAPI.h"
#include "modplatform/modrinth/ModrinthCheckUpdate.h"
#include "tasks/ConcurrentTask.h"
#include "tasks/SequentialTask.h"

namespace Portal {

// The versions a site has of one file, whole, so a picked one is fetched the way an update is.
struct VersionChoice {
    QString fileId;
    QString currentFile;
    // The site's id of the build that is there. Empty when it is not in the list, which then goes by the file's name.
    QString currentId;
    QString game;
    QString key;
    QString slug;
    QList<::Updates::Build> builds;

    bool isCurrent(const ::Updates::Build& build) const { return currentId.isEmpty() ? build.fileName == currentFile : build.id == currentId; }
};

namespace {

const QStringList kKinds = { QStringLiteral("mod"), QStringLiteral("resourcepack"), QStringLiteral("shaderpack"), QStringLiteral("datapack") };

QString stableId(const Resource& resource)
{
    QString id = resource.internalId();
    if (id.endsWith(QLatin1String(".disabled")))
        id.chop(9);
    return id;
}

// A mod that is switched off is the same file under another name; its logo is the same too.
QString iconKey(const QString& path, const QString& entry)
{
    QString stable = path;
    if (stable.endsWith(QLatin1String(".disabled")))
        stable.chop(9);
    return stable + QLatin1Char('|') + entry;
}

QString nameOfLoader(const QSet<ModLoaderType>& loaders)
{
    // The most common first. A data pack is not a loader to name.
    static const ModLoaderType kOrder[] = { ModLoaderType::NeoForge, ModLoaderType::Forge,     ModLoaderType::Fabric,
                                                ModLoaderType::Quilt,    ModLoaderType::LiteLoader, ModLoaderType::Babric,
                                                ModLoaderType::BTABabric, ModLoaderType::LegacyFabric, ModLoaderType::Ornithe,
                                                ModLoaderType::Rift };
    QStringList names;
    for (const ModLoaderType loader : kOrder) {
        if (loaders.contains(loader))
            names.append(loader.displayName());
    }
    return names.join(QLatin1String(" or "));
}

// The packwiz file that holds what the launcher knows about one resource.
QString indexFileOf(const Resource& resource, const QDir& indexDir)
{
    const QString slug = resource.metadata() ? resource.metadata()->slug : resource.name();
    if (slug.isEmpty())
        return {};
    const QString expected = GoodSets::indexName(slug);
    if (indexDir.exists(expected))
        return indexDir.absoluteFilePath(expected);
    for (const QString& name : indexDir.entryList(QDir::Files)) {
        if (QString::compare(name, expected, Qt::CaseInsensitive) == 0)
            return indexDir.absoluteFilePath(name);
    }
    return {};
}

// What a file says about itself, fit for one line: no colour codes, no line breaks.
QString oneLine(QString text)
{
    static const QRegularExpression codes(QStringLiteral("\u00a7."));
    text.remove(codes);
    return text.simplified();
}

}  // namespace

// Release notes come as Markdown from one site and as HTML from the other. The page shows plain words.
QString plainNotes(QString notes)
{
    if (notes.contains(QLatin1Char('<')) && notes.contains(QLatin1Char('>')))
        notes = QTextDocumentFragment::fromHtml(notes).toPlainText();
    static const QRegularExpression marks(QStringLiteral("(?m)^\\s{0,3}#{1,6}\\s*|\\*\\*|__|`"));
    // A picture or a link leaves its words, and a list its lines, set in a little.
    static const QRegularExpression pictures(QStringLiteral("!\\[[^\\]\\n]*\\]\\([^)\\n]*\\)"));
    notes.remove(pictures);
    static const QRegularExpression links(QStringLiteral("\\[([^\\]\\n]+)\\]\\([^)\\n]*\\)"));
    notes.replace(links, QStringLiteral("\\1"));
    static const QRegularExpression items(QStringLiteral("(?m)^[ \\t]*[*+-][ \\t]+"));
    notes.replace(items, QStringLiteral("    "));
    notes.remove(marks);
    static const QRegularExpression gaps(QStringLiteral("\\n{3,}"));
    notes.replace(gaps, QStringLiteral("\n\n"));
    notes = notes.trimmed();
    if (notes.size() > 2400)
        notes = notes.left(2400).trimmed() + QStringLiteral(" ...");
    return notes;
}

namespace {

bool moveBack(const QString& from, const QString& to)
{
    if (QFile::rename(from, to))
        return true;
    // Another drive: copy it back and let the bin keep nothing.
    if (QFileInfo(from).isDir())
        return false;
    if (!QFile::copy(from, to))
        return false;
    QFile::remove(from);
    return true;
}

}  // namespace

bool ContentItem::assign(const Data& next)
{
    if (next == m_d)
        return false;
    m_d = next;
    emit changed();
    return true;
}

bool ContentItem::setTies(const Ties& next)
{
    if (next == m_t)
        return false;
    m_t = next;
    emit changed();
    return true;
}

QString ContentItem::state() const
{
    if (!m_d.enabled)
        return QStringLiteral("off");
    if (m_d.cannotRun)
        return QStringLiteral("broken");
    if (m_t.trouble == QLatin1String("duplicate"))
        return QStringLiteral("duplicate");
    if (!m_t.trouble.isEmpty() || !m_d.issue.isEmpty())
        return QStringLiteral("warning");
    return QStringLiteral("on");
}

void ContentItem::setEnabledNow(bool on)
{
    if (m_d.enabled == on)
        return;
    m_d.enabled = on;
    emit changed();
}

void ContentItem::setUpdating(bool on)
{
    if (m_d.updating == on)
        return;
    m_d.updating = on;
    emit changed();
}

void ContentItem::setUpdateVersion(const QString& version)
{
    if (m_d.updateVersion == version)
        return;
    m_d.updateVersion = version;
    emit changed();
}

QString InstanceContent::plainNotes(const QString& notes)
{
    return Portal::plainNotes(notes);
}

InstanceContent::InstanceContent(QObject* parent) : QObject(parent)
{
    m_counts = QVariantMap{ { "mod", 0 }, { "resourcepack", 0 }, { "shaderpack", 0 }, { "datapack", 0 } };
    // The folder models announce a change once per file while they parse; one pass covers a burst.
    m_syncTimer.setSingleShot(true);
    m_syncTimer.setInterval(70);
    connect(&m_syncTimer, &QTimer::timeout, this, &InstanceContent::sync);
    // A folder that never says it is done must not keep the list on its skeleton.
    m_loadTimer.setSingleShot(true);
    m_loadTimer.setInterval(6000);
    connect(&m_loadTimer, &QTimer::timeout, this, &InstanceContent::finishLoading);
}

InstanceContent::~InstanceContent()
{
    detach(true);
}

QObject* InstanceContent::instance() const
{
    return m_item;
}

MinecraftInstance* InstanceContent::minecraft() const
{
    return m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr;
}

ResourceFolderModel* InstanceContent::modelFor(const QString& kind) const
{
    MinecraftInstance* inst = minecraft();
    if (!inst)
        return nullptr;
    if (kind == QLatin1String("mod"))
        return inst->loaderModList();
    if (kind == QLatin1String("resourcepack"))
        return inst->resourcePackList();
    if (kind == QLatin1String("shaderpack"))
        return inst->shaderPackList();
    if (kind == QLatin1String("datapack"))
        return inst->dataPackList();
    return nullptr;
}

QList<ResourceFolderModel*> InstanceContent::models() const
{
    QList<ResourceFolderModel*> out;
    for (const QString& kind : kKinds) {
        if (ResourceFolderModel* model = modelFor(kind))
            out.append(model);
    }
    return out;
}

void InstanceContent::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    detach();
    m_item = item;
    // Start from nothing: the rows of another instance are never shown for this one.
    const QList<ContentItem*> old = m_all;
    m_all.clear();
    m_byKey.clear();
    m_gone.clear();
    m_itemsVariant.clear();
    m_history.clear();
    m_snapshotHistory.clear();
    m_offerVersions.clear();
    m_running.clear();
    m_checking = false;
    m_checkedAt = 0;
    m_versions.reset();
    m_versionsState.clear();
    m_versionsSerial++;
    m_goodSets.clear();
    m_goodKept.clear();
    m_goodConfig.clear();
    m_setupNow = {};
    m_goodGeneration++;
    m_pins = Pins();
    m_pack = {};
    m_packSource.clear();
    m_order.clear();
    m_orderKnown = false;
    m_shader.clear();
    m_surroundings++;
    m_updated = false;
    m_loading = true;
    // The views drop their rows first; only then are the old ones deleted.
    emit changed();
    // Nothing may still point at a row that is about to go.
    m_updatable.clear();
    m_heldCount = 0;
    m_updateCount = 0;
    emit updateCountChanged();
    qDeleteAll(old);
    m_everything = true;
    m_dirty.clear();
    m_namesMoved = false;
    emit instanceChanged();
    emit itemsChanged();
    emit loadingChanged();
    emit snapshotsChanged();
    emit versionsChanged();
    emit factsChanged();
    attach();
    recount();
}

void InstanceContent::detach(bool now)
{
    for (const auto& link : std::as_const(m_links))
        disconnect(link);
    m_links.clear();
    m_syncTimer.stop();
    m_loadTimer.stop();
    if (!m_item)
        return;
    if (now) {
        for (ResourceFolderModel* model : models())
            model->stopWatching();
        return;
    }
    // Letting go of a folder watch is slow on Windows, so it waits a turn: the frame that brings the
    // next instance in does not pay for the one that leaves. A folder that is wanted again by then is kept.
    QList<QPointer<ResourceFolderModel>> old;
    for (ResourceFolderModel* model : models())
        old.append(model);
    QTimer::singleShot(40, this, [this, old] {
        const QList<ResourceFolderModel*> wanted = models();
        for (const QPointer<ResourceFolderModel>& model : old) {
            if (model && !wanted.contains(model.data()))
                model->stopWatching();
        }
    });
}

void InstanceContent::attach()
{
    if (!m_item || !minecraft())
        return;
    m_links << connect(m_item, &InstanceItem::detailsChanged, this, [this] {
        m_everything = true;
        scheduleSync();
    });
    // The game rewrites its options when it closes: which resource packs are selected may have changed.
    m_links << connect(m_item, &InstanceItem::activityChanged, this, [this] {
        if (m_item && !m_item->running() && !m_item->launching())
            loadSurroundings();
    });
    loadSurroundings();
    for (const QString& kind : kKinds) {
        ResourceFolderModel* model = modelFor(kind);
        if (!model)
            continue;
        auto everything = [this, model](auto signal) {
            m_links << connect(model, signal, this, [this] {
                m_everything = true;
                scheduleSync();
            });
        };
        everything(&QAbstractItemModel::rowsInserted);
        everything(&QAbstractItemModel::rowsRemoved);
        everything(&QAbstractItemModel::modelReset);
        everything(&QAbstractItemModel::layoutChanged);
        // A file parsed or switched: only its row is read again.
        m_links << connect(model, &QAbstractItemModel::dataChanged, this, [this, kind](const QModelIndex& first, const QModelIndex& last) {
            touchRows(kind, first.row(), last.row());
        });
        m_links << connect(model, &ResourceFolderModel::updateFinished, this, [this] {
            m_updated = true;
            m_everything = true;
            scheduleSync();
        });
        // Names come out of the files while they are parsed; the views put the rows in order again when that is done.
        m_links << connect(model, &ResourceFolderModel::parseFinished, this, [this] {
            m_namesMoved = true;
            scheduleSync();
        });
        // startWatching loads the folder the first time; a model that was already watched is asked again.
        if (!model->startWatching())
            model->update();
    }
    m_pins = Pins(minecraft()->instanceRoot());
    m_pins.load();
    // Which files have a newer version is the updates backend's to know; the rows follow it.
    if (UpdatesBackend* updates = UpdatesBackend::active()) {
        m_links << connect(updates, &UpdatesBackend::revisionChanged, this, &InstanceContent::applyOffers);
        m_links << connect(updates, &UpdatesBackend::runEnded, this, [this](const QString& instanceId) {
            if (!m_item || m_item->instanceId() != instanceId)
                return;
            for (ResourceFolderModel* model : models())
                model->update();
            refreshHistory();
        });
        m_links << connect(updates, &UpdatesBackend::choicesChanged, this, [this](const QString& instanceId) {
            if (!m_item || m_item->instanceId() != instanceId)
                return;
            m_pins.load();
            m_everything = true;
            scheduleSync();
        });
        updates->look(m_item->instanceId());
        applyOffers();
    }
    m_loadTimer.start();
    scheduleSync();
    refreshHistory();
    refreshLoadouts();
    loadGoodSets();
    // A game that just closed cleanly leaves a new set behind.
    if (GoodSetRecorder* recorder = GoodSetRecorder::current()) {
        m_links << connect(recorder, &GoodSetRecorder::captured, this, [this](const QString& instanceId) {
            if (m_item && m_item->instanceId() == instanceId)
                loadGoodSets();
        });
    }
}

void InstanceContent::scheduleSync()
{
    if (!m_syncTimer.isActive())
        m_syncTimer.start();
}

void InstanceContent::touchRows(const QString& kind, int first, int last)
{
    if (m_everything) {
        scheduleSync();
        return;
    }
    QSet<int>& rows = m_dirty[kind];
    for (int row = std::max(0, first); row <= last; row++)
        rows.insert(row);
    scheduleSync();
}

void InstanceContent::finishLoading()
{
    if (!m_loading)
        return;
    m_loading = false;
    m_loadTimer.stop();
    if (m_item)
        m_item->correctModCount(m_counts.value(QStringLiteral("mod")).toInt());
    emit loadingChanged();
}

// Compares the folder models with the rows already made and brings the rows up to date.
void InstanceContent::sync()
{
    MinecraftInstance* inst = minecraft();
    if (!inst)
        return;

    // What the library already knows about the instance; the launcher's component list may not be loaded yet.
    const QSet<ModLoaderType> active = supportedLoaders(m_item->loader(), m_item->mcVersion());

    const bool everything = m_everything;
    m_everything = false;
    QHash<QString, QSet<int>> dirty;
    dirty.swap(m_dirty);

    // A file that is still being read for its name and author is not a finished list.
    int waiting = 0;
    for (const QString& kind : kKinds) {
        if (ResourceFolderModel* model = modelFor(kind))
            waiting += model->hasPendingParseTasks() ? 1 : 0;
    }

    if (!everything) {
        // Files were read, switched or marked: only their rows are looked at again, which keeps a thousand-mod folder cheap while it is parsed.
        bool unknown = false;
        for (auto it = dirty.cbegin(); it != dirty.cend(); ++it) {
            ResourceFolderModel* model = modelFor(it.key());
            if (!model)
                continue;
            for (int row : it.value()) {
                if (row >= model->rowCount()) {
                    unknown = true;
                    continue;
                }
                ContentItem* item = m_byKey.value(it.key() + QLatin1Char(':') + stableId(model->at(row)));
                if (!item) {
                    unknown = true;
                    continue;
                }
                ContentItem::Data data = read(it.key(), row, model, QString(), active);
                data.updating = item->updating();
                if (item->author() != data.author)
                    m_namesMoved = true;
                item->assign(data);
            }
        }
        if (unknown) {
            m_everything = true;
            scheduleSync();
            return;
        }
        relink();
        recount();
        if (m_loading && m_updated && waiting == 0)
            finishLoading();
        if (waiting == 0 && m_namesMoved) {
            m_namesMoved = false;
            emit settled();
        }
        // A file that was just read may have named a logo.
        probeIcons();
        return;
    }

    bool structural = false;
    QSet<QString> seen;
    QSet<QString> stillThere;
    for (const QString& kind : kKinds) {
        ResourceFolderModel* model = modelFor(kind);
        if (!model)
            continue;
        const int rows = model->rowCount();
        for (int row = 0; row < rows; row++) {
            const Resource& resource = model->at(row);
            const QString id = stableId(resource);
            const QString key = kind + QLatin1Char(':') + id;
            if (m_gone.contains(key)) {
                stillThere.insert(key);
                continue;
            }
            ContentItem* item = m_byKey.value(key);
            if (!item) {
                item = new ContentItem(kind, id, this);
                m_byKey.insert(key, item);
                m_all.append(item);
                structural = true;
            }
            seen.insert(key);
            ContentItem::Data data = read(kind, row, model, QString(), active);
            data.updating = item->updating();
            if (item->author() != data.author)
                m_namesMoved = true;
            item->assign(data);
        }
    }
    // The rows of a removal that finished are no longer waited for.
    m_gone = stillThere;

    if (seen.size() != m_all.size()) {
        QList<ContentItem*> kept;
        QList<ContentItem*> went;
        for (ContentItem* item : std::as_const(m_all)) {
            if (seen.contains(item->fileId())) {
                kept.append(item);
            } else {
                went.append(item);
                m_byKey.remove(item->fileId());
                item->deleteLater();
                structural = true;
            }
        }
        m_all = kept;
        // An update puts the new file in beside the old one and takes the old one away, so the file a row was
        // about has a new name. Whoever had it picked or open is told which file it is now, before the list moves.
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (const ContentItem* gone : std::as_const(went)) {
            if (gone->project().isEmpty())
                continue;
            for (const ContentItem* other : std::as_const(kept)) {
                if (other->kind() == gone->kind() && other->source() == gone->source() && other->project() == gone->project() &&
                    (gone->updating() || now - other->born() < 60 * 1000)) {
                    emit replaced(gone->fileId(), other->fileId());
                    break;
                }
            }
        }
    }

    if (structural) {
        QVariantList list;
        list.reserve(m_all.size());
        for (ContentItem* item : std::as_const(m_all))
            list.append(QVariant::fromValue(static_cast<QObject*>(item)));
        m_itemsVariant = list;
        emit itemsChanged();
    }
    relink();
    recount();
    refreshLoadouts();

    if (m_loading && m_updated && waiting == 0)
        finishLoading();
    if (structural)
        emit changed();
    if (waiting == 0 && (m_namesMoved || structural)) {
        m_namesMoved = false;
        emit settled();
    }
    probeIcons();
    probeRemoteIcons();
    probeAuthors();
    probeProjects();
}

ContentItem::Data InstanceContent::read(const QString& kind, int row, ResourceFolderModel* model, const QString&, const QSet<ModLoaderType>& supported) const
{
    const Resource& resource = model->at(row);
    ContentItem::Data d;
    const QFileInfo info = resource.fileinfo();
    d.filePath = info.absoluteFilePath();
    d.fileName = stableId(resource);
    d.enabled = resource.enabled();
    d.size = static_cast<double>(resource.sizeInfo());
    d.added = static_cast<double>(resource.dateTimeChanged().toMSecsSinceEpoch());
    d.name = resource.name();
    // A pack that no site keeps track of has no version to speak of, and the row says nothing rather than "Unknown".
    if (kind == QLatin1String("mod") || resource.metadata())
        d.version = resource.version();
    // The game versions the file is for, and the one the instance runs, are no part of the mod's own version.
    QStringList games{ m_item ? m_item->mcVersion() : QString() };
    if (const auto meta = resource.metadata())
        games += meta->mcVersions;
    d.shownVersion = ::Updates::shownVersion(d.version, d.name, games);
    d.homepage = resource.homepage();
    d.author = m_packAuthors.value(d.filePath);
    if (!resource.metadata())
        d.lookedUp = m_lookedUp.value(d.filePath);
    if (const auto meta = resource.metadata()) {
        d.source = meta->provider == ModPlatform::ResourceProvider::MODRINTH ? QStringLiteral("modrinth") : QStringLiteral("curseforge");
        d.project = meta->projectId.toString();
        d.userUpdated = meta->userUpdated;
        // Modrinth says which side a mod is for. CurseForge only has tags its authors tick as they
        // please (plenty of client mods carry "Server" alone), which is not something to repeat as fact.
        if (meta->provider == ModPlatform::ResourceProvider::MODRINTH) {
            if (meta->side == ModPlatform::SideType::ClientSide)
                d.side = QStringLiteral("client");
            else if (meta->side == ModPlatform::SideType::ServerSide)
                d.side = QStringLiteral("server");
        }
        const QString channel = meta->releaseType.toString().toLower();
        if (channel == QLatin1String("beta") || channel == QLatin1String("alpha"))
            d.channel = channel;
        QStringList made;
        if (const QString loaders = nameOfLoader(meta->loaders); !loaders.isEmpty())
            made.append(loaders);
        if (!meta->mcVersions.isEmpty()) {
            const QStringList sorted = Discovery::sortedNewestFirst(meta->mcVersions);
            made.append(sorted.size() == 1 ? sorted.first() : sorted.size() <= 3 ? sorted.join(QLatin1String(", ")) : tr("%1 to %2").arg(sorted.last(), sorted.first()));
        }
        d.madeFor = made.join(QLatin1String("  /  "));
    }
    if (m_pack.known && m_item) {
        const QString relative = QDir(minecraft()->gameRoot()).relativeFilePath(d.filePath);
        d.origin = ContentFacts::fromPack(m_pack, relative, d.source == m_packSource ? d.project : QString()) ? QStringLiteral("pack") : QStringLiteral("added");
        if (const auto meta = resource.metadata(); meta && (meta->packOrigin == QLatin1String("pack") || meta->packOrigin == QLatin1String("added")))
            d.origin = meta->packOrigin;
    }
    // A file with nothing in it is never going to load, whatever it is called.
    d.empty = info.isFile() && info.size() == 0;
    d.cannotRun = d.empty;

    QStringList issues;
    // The game version the files say they were made for, against the instance's own.
    const QString game = m_item ? m_item->mcVersion() : QString();
    if (resource.metadata() && !game.isEmpty() && !resource.metadata()->mcVersions.isEmpty() && !resource.metadata()->mcVersions.contains(game) &&
        kind != QLatin1String("datapack"))
        issues.append(tr("Not listed as compatible with Minecraft %1.").arg(game));
    if (kind == QLatin1String("mod")) {
        const auto& mod = static_cast<const Mod&>(resource);
        d.author = mod.authors().join(QLatin1String(", "));
        d.modId = mod.modId();
        d.description = oneLine(mod.description());
        d.website = mod.details().homeurl;
        d.issuesPage = mod.issueTracker();
        d.wants = mod.dependencies();
        QStringList licenses;
        for (const ModLicense& license : mod.licenses()) {
            const QString name = license.name.isEmpty() ? license.id : license.name;
            if (!name.isEmpty())
                licenses.append(name);
        }
        d.license = licenses.join(QLatin1String(", "));
        if (d.homepage.isEmpty())
            d.homepage = mod.homepage();
        d.iconEntry = mod.iconPath();
        d.group = static_cast<ModFolderModel*>(model)->groupOf(row);
        if (resource.metadata()) {
            const QString wrong = loaderMismatch(resource.metadata()->loaders, supported);
            if (!wrong.isEmpty()) {
                issues.append(wrong);
                d.cannotRun = true;
            }
        }
    } else if (kind == QLatin1String("resourcepack") || kind == QLatin1String("datapack")) {
        d.iconEntry = QStringLiteral("pack.png");
        if (const auto* pack = dynamic_cast<const DataPack*>(&resource))
            d.description = oneLine(pack->description());
    }
    if (!d.iconEntry.isEmpty() && m_icons.value(iconKey(d.filePath, d.iconEntry), false))
        d.icon = ContentImageProvider::entryUrl(d.filePath, d.iconEntry);
    if (d.icon.isEmpty())
        d.icon = m_remoteIcons.value(d.filePath);
    d.issue = issues.join(QLatin1Char(' '));

    if (!d.project.isEmpty())
        d.updateVersion = m_offerVersions.value(Discovery::projectKey(d.source, d.project));
    const auto before = m_before.value(d.fileName);
    d.previousVersion = before.first;
    d.lastUpdated = before.second;
    if (resource.metadata()) {
        d.pinKey = Pins::keyFor(QString::fromLatin1(ModPlatform::ProviderCapabilities::name(resource.metadata()->provider)),
                                resource.metadata()->projectId.toString());
        d.pinned = m_pins.isPinned(d.pinKey);
    }
    return d;
}

QSet<ModLoaderType> InstanceContent::supportedLoaders(const QString& loader, const QString& game)
{
    if (loader == QLatin1String("NeoForge")) {
        if (game == QLatin1String("1.20.1"))
            return { ModLoaderType::NeoForge, ModLoaderType::Forge };
        return { ModLoaderType::NeoForge };
    }
    if (loader == QLatin1String("Forge"))
        return { ModLoaderType::Forge };
    if (loader == QLatin1String("Fabric"))
        return { ModLoaderType::Fabric };
    // Quilt loads Fabric mods.
    if (loader == QLatin1String("Quilt"))
        return { ModLoaderType::Quilt, ModLoaderType::Fabric };
    return {};
}

QString InstanceContent::loaderMismatch(const QSet<ModLoaderType>& fileLoaders, const QSet<ModLoaderType>& instanceLoaders)
{
    // A file that does not say which loader it is for, or an instance without one, is never wrong.
    if (fileLoaders.isEmpty() || instanceLoaders.isEmpty() || fileLoaders.intersects(instanceLoaders))
        return {};
    const QString built = nameOfLoader(fileLoaders);
    // Only a data pack, say: not a loader of its own to set against the instance's.
    if (built.isEmpty())
        return {};
    return tr("Built for %1, this instance runs %2.").arg(built, nameOfLoader(instanceLoaders));
}

void InstanceContent::probeIcons()
{
    struct Want {
        QString path;
        QString entry;
    };
    QList<Want> wanted;
    for (ContentItem* item : std::as_const(m_all)) {
        if (item->iconEntry().isEmpty())
            continue;
        const QString key = iconKey(item->filePath(), item->iconEntry());
        if (!m_icons.contains(key) && !m_probing.contains(key))
            wanted.append({ item->filePath(), item->iconEntry() });
    }
    if (wanted.isEmpty())
        return;
    for (const Want& want : std::as_const(wanted))
        m_probing.insert(iconKey(want.path, want.entry));
    QPointer<InstanceContent> self(this);
    (void)QtConcurrent::run([self, wanted] {
        QHash<QString, bool> result;
        for (const Want& want : wanted) {
            bool there = false;
            if (QFileInfo(want.path).isDir()) {
                there = QFile::exists(QDir(want.path).filePath(want.entry));
            } else {
                MMCZip::ArchiveReader zip(want.path);
                zip.takeWhatIsThere();
                there = zip.goToFile(want.entry).has_value();
            }
            result.insert(iconKey(want.path, want.entry), there);
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, result] {
                if (!self)
                    return;
                for (auto it = result.begin(); it != result.end(); ++it) {
                    self->m_icons.insert(it.key(), it.value());
                    self->m_probing.remove(it.key());
                }
                // One pass over the rows once all of them are known.
                self->m_everything = true;
                self->scheduleSync();
            },
            Qt::QueuedConnection);
    });
}

void InstanceContent::probeRemoteIcons()
{
    if (m_loading)
        return;
    for (ResourceFolderModel* model : models()) {
        if (model->hasPendingParseTasks())
            return;
    }
    QHash<QString, QStringList> known;
    QStringList unknown;
    for (ResourceFolderModel* model : models()) {
        for (int row = 0; row < model->rowCount(); ++row) {
            const Resource& resource = model->at(row);
            const QString path = resource.fileinfo().absoluteFilePath();
            ContentItem* item = nullptr;
            for (ContentItem* candidate : std::as_const(m_all)) {
                if (candidate->filePath() == path) { item = candidate; break; }
            }
            if (!item || !item->icon().isEmpty() || m_iconRequests.contains(path))
                continue;
            if (!item->iconEntry().isEmpty() && !m_icons.contains(iconKey(path, item->iconEntry())))
                continue;
            m_iconRequests.insert(path);
            if (resource.metadata() && resource.metadata()->isValid()) {
                const auto meta = resource.metadata();
                const QString endpoint = meta->provider == ModPlatform::ResourceProvider::MODRINTH
                    ? Discovery::modrinthBase() + QStringLiteral("/project/") + meta->projectId.toString()
                    : Discovery::curseforgeBase() + QStringLiteral("/mods/") + meta->projectId.toString();
                known[endpoint].append(path);
            } else if (item->kind() == QLatin1String("mod") && resource.fileinfo().isFile()) {
                unknown.append(path);
            }
        }
    }
    QPointer<InstanceContent> self(this);
    const auto lookup = [self](const QString& endpoint, const QStringList& paths) {
        Discovery::fetchKept(self, QUrl(endpoint), [self, paths](const Discovery::Reply& reply) {
            if (!self || !reply.ok)
                return;
            QJsonObject project = QJsonDocument::fromJson(reply.body).object();
            if (project.contains(QStringLiteral("data")))
                project = project.value(QStringLiteral("data")).toObject();
            QString picture = project.value(QStringLiteral("icon_url")).toString();
            if (picture.isEmpty())
                picture = project.value(QStringLiteral("logo")).toObject().value(QStringLiteral("url")).toString();
            if (picture.isEmpty())
                return;
            const QUrl icon(Discovery::imageUrl(picture));
            for (const QString& path : paths)
                self->m_remoteIcons.insert(path, icon);
            self->m_everything = true;
            self->scheduleSync();
        });
    };
    for (auto it = known.begin(); it != known.end(); ++it)
        lookup(it.key(), it.value());
    if (unknown.isEmpty())
        return;
    (void)QtConcurrent::run([self, unknown, lookup] {
        QHash<QString, QStringList> hashes;
        for (const QString& path : unknown) {
            QFile file(path);
            QCryptographicHash hash(QCryptographicHash::Sha1);
            if (file.open(QIODevice::ReadOnly) && hash.addData(&file))
                hashes[QString::fromLatin1(hash.result().toHex())].append(path);
        }
        QMetaObject::invokeMethod(qApp, [self, hashes, lookup] {
            if (!self || hashes.isEmpty())
                return;
            QJsonArray values;
            for (auto it = hashes.begin(); it != hashes.end(); ++it)
                values.append(it.key());
            const QByteArray body = QJsonDocument(QJsonObject{ { "hashes", values }, { "algorithm", "sha1" } }).toJson();
            Discovery::fetchPost(self, QUrl(Discovery::modrinthBase() + QStringLiteral("/version_files")), body,
                [self, hashes, lookup](const Discovery::Reply& reply) {
                    if (!self || !reply.ok)
                        return;
                    const QJsonObject versions = QJsonDocument::fromJson(reply.body).object();
                    QHash<QString, QStringList> projects;
                    for (auto it = versions.begin(); it != versions.end(); ++it) {
                        const QString project = it.value().toObject().value(QStringLiteral("project_id")).toString();
                        if (!project.isEmpty())
                            projects[project].append(hashes.value(it.key()));
                    }
                    for (auto it = projects.begin(); it != projects.end(); ++it)
                        lookup(Discovery::modrinthBase() + QStringLiteral("/project/") + it.key(), it.value());
                });
        }, Qt::QueuedConnection);
    });
}

void InstanceContent::probeAuthors()
{
    if (m_loading)
        return;
    if (ResourceFolderModel* mods = modelFor(QStringLiteral("mod")); mods && mods->hasPendingParseTasks())
        return;
    QStringList paths;
    QHash<QString, QString> bundledBy;
    QHash<QString, QString> indexedProjects;
    for (ContentItem* item : std::as_const(m_all)) {
        if (item->kind() == QLatin1String("mod") && !item->author().isEmpty())
            bundledBy.insert(item->filePath(), item->author());
        if (item->kind() == QLatin1String("mod") || m_packAuthors.contains(item->filePath()) || m_authorProbing.contains(item->filePath()))
            continue;
        paths.append(item->filePath());
        m_authorProbing.insert(item->filePath());
        ResourceFolderModel* model = modelFor(item->kind());
        if (model) {
            for (int row = 0; row < model->rowCount(); ++row) {
                const Resource& resource = model->at(row);
                if (resource.fileinfo().absoluteFilePath() != item->filePath() || !resource.metadata())
                    continue;
                const auto meta = resource.metadata();
                if (meta->provider == ModPlatform::ResourceProvider::FLAME && meta->projectId.toInt() > 0)
                    indexedProjects.insert(item->filePath(), meta->projectId.toString());
                break;
            }
        }
    }
    if (paths.isEmpty())
        return;
    QPointer<InstanceContent> self(this);
    (void)QtConcurrent::run([self, paths, bundledBy, indexedProjects] {
        QHash<QString, QString> authors;
        QHash<QString, QString> hashes;
        for (const QString& path : paths) {
            auto readEntry = [&path](const QString& entry) {
                if (QFileInfo(path).isDir()) {
                    QFile file(QDir(path).filePath(entry));
                    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
                }
                MMCZip::ArchiveReader zip(path);
                zip.takeWhatIsThere();
                return zip.readFile(entry).value_or(QByteArray());
            };
            const QJsonObject meta = QJsonDocument::fromJson(readEntry(QStringLiteral("pack.mcmeta"))).object();
            const QJsonObject pack = meta.value(QStringLiteral("pack")).toObject();
            QStringList names;
            for (const QJsonObject& obj : { pack, meta }) {
                for (const char* key : { "author", "authors" }) {
                    const QJsonValue value = obj.value(QLatin1String(key));
                    if (value.isString())
                        names.append(value.toString());
                    for (const QJsonValue& author : value.toArray()) {
                        const QString name = author.isString() ? author.toString() : author.toObject().value(QStringLiteral("name")).toString();
                        if (!name.isEmpty())
                            names.append(name);
                    }
                }
            }
            names.removeDuplicates();
            if (names.isEmpty()) {
                QString description = pack.value(QStringLiteral("description")).toString();
                description.remove(QRegularExpression(QStringLiteral("\u00a7.")));
                static const QRegularExpression credit(QStringLiteral("(?:^|\\n)\\s*(?:made |created |authored )?by\\s+([^\\n]+)"), QRegularExpression::CaseInsensitiveOption);
                const auto match = credit.match(description);
                if (match.hasMatch())
                    names.append(match.captured(1).trimmed());
                else if (description.contains(QStringLiteral("vanillatweaks.net"), Qt::CaseInsensitive))
                    names.append(QStringLiteral("Vanilla Tweaks"));
            }
            if (names.isEmpty()) {
                const QString header = QString::fromUtf8(readEntry(QStringLiteral("shaders/lib/common.glsl"))).left(65536);
                static const QRegularExpression shaderCredit(QStringLiteral("(?:^|\\n)\\s*//\\s*(?:developed |created )?by\\s+([^\\r\\n]+)"), QRegularExpression::CaseInsensitiveOption);
                const auto match = shaderCredit.match(header);
                if (match.hasMatch())
                    names.append(match.captured(1).trimmed());
                const QString license = QString::fromUtf8(readEntry(QStringLiteral("ComplementaryLicense.txt")));
                static const QRegularExpression baseCredit(QStringLiteral("pack created by ([^\\r\\n]+?) that must"));
                const auto base = baseCredit.match(license);
                if (base.hasMatch())
                    names.prepend(base.captured(1).trimmed());
            }
            authors.insert(path, names.join(QStringLiteral(", ")));
            if (names.isEmpty() && QFileInfo(path).isFile()) {
                QFile file(path);
                QCryptographicHash hash(QCryptographicHash::Sha1);
                if (file.open(QIODevice::ReadOnly) && hash.addData(&file))
                    hashes.insert(QString::fromLatin1(hash.result().toHex()), path);
            }
        }
        // An extracted pack can be credited to its mod only when its bytes match
        // a bundled zip. Similar names alone do not prove who made a texture.
        if (!hashes.isEmpty()) {
            for (auto it = bundledBy.begin(); it != bundledBy.end(); ++it) {
                MMCZip::ArchiveReader mod(it.key());
                mod.takeWhatIsThere();
                const auto walked = mod.parse([&](MMCZip::ArchiveReader::File* file) -> Result<bool> {
                    if (!file->filename().endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)) {
                        TRY(file->skip())
                        return true;
                    }
                    TRY_INTO(const auto& bytes, file->readAll())
                    const QString hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex());
                    if (hashes.contains(hash)) {
                        authors.insert(hashes.value(hash), it.value());
                        hashes.remove(hash);
                    }
                    return true;
                });
                // A jar that cannot be read only means its packs stay uncredited.
                if (!walked) {
                    qDebug() << "Could not look through" << it.key() << walked.error();
                }
                if (hashes.isEmpty())
                    break;
            }
        }
        QMetaObject::invokeMethod(qApp, [self, authors, hashes, indexedProjects] {
            if (!self)
                return;
            for (auto it = authors.begin(); it != authors.end(); ++it) {
                self->m_packAuthors.insert(it.key(), it.value());
                self->m_authorProbing.remove(it.key());
            }
            self->m_everything = true;
            self->scheduleSync();
            for (auto it = indexedProjects.begin(); it != indexedProjects.end(); ++it) {
                if (!authors.value(it.key()).isEmpty())
                    continue;
                const QString path = it.key();
                Discovery::fetchKept(self, QUrl(Discovery::curseforgeBase() + QStringLiteral("/mods/") + it.value()),
                    [self, path](const Discovery::Reply& reply) {
                        if (!self || !reply.ok)
                            return;
                        QStringList names;
                        const QJsonObject project = QJsonDocument::fromJson(reply.body).object().value(QStringLiteral("data")).toObject();
                        for (const QJsonValue& author : project.value(QStringLiteral("authors")).toArray()) {
                            const QString name = author.toObject().value(QStringLiteral("name")).toString();
                            if (!name.isEmpty())
                                names.append(name);
                        }
                        if (!names.isEmpty()) {
                            self->m_packAuthors.insert(path, names.join(QStringLiteral(", ")));
                            self->m_everything = true;
                            self->scheduleSync();
                        }
                    });
            }
            if (hashes.isEmpty())
                return;
            QJsonArray values;
            for (auto it = hashes.begin(); it != hashes.end(); ++it)
                values.append(it.key());
            const QByteArray body = QJsonDocument(QJsonObject{ { "hashes", values }, { "algorithm", "sha1" } }).toJson();
            Discovery::fetchPost(self, QUrl(Discovery::modrinthBase() + QStringLiteral("/version_files")), body,
                [self, hashes](const Discovery::Reply& reply) {
                    if (!self || !reply.ok)
                        return;
                    const QJsonObject versions = QJsonDocument::fromJson(reply.body).object();
                    QHash<QString, QStringList> projects;
                    for (auto it = versions.begin(); it != versions.end(); ++it) {
                        const QString path = hashes.value(it.key());
                        const QString project = it.value().toObject().value(QStringLiteral("project_id")).toString();
                        if (!path.isEmpty() && !project.isEmpty())
                            projects[project].append(path);
                    }
                    for (auto it = projects.begin(); it != projects.end(); ++it) {
                        const QStringList files = it.value();
                        Discovery::fetchKept(self, QUrl(Discovery::modrinthBase() + QStringLiteral("/project/") + it.key() + QStringLiteral("/members")),
                            [self, files](const Discovery::Reply& members) {
                                if (!self || !members.ok)
                                    return;
                                QStringList names;
                                for (const QJsonValue& member : QJsonDocument::fromJson(members.body).array()) {
                                    const QJsonObject obj = member.toObject();
                                    if (!obj.value(QStringLiteral("accepted")).toBool())
                                        continue;
                                    const QString name = obj.value(QStringLiteral("user")).toObject().value(QStringLiteral("username")).toString();
                                    if (!name.isEmpty())
                                        names.append(name);
                                }
                                names.removeDuplicates();
                                for (const QString& file : files)
                                    self->m_packAuthors.insert(file, names.join(QStringLiteral(", ")));
                                self->m_everything = true;
                                self->scheduleSync();
                            });
                    }
                });
        }, Qt::QueuedConnection);
    });
}

// Works out what only the whole folder can say: which mods need which, which file is the same mod
// twice, and which packs the game has selected.
void InstanceContent::relink()
{
    QList<ContentFacts::Mod> mods;
    for (ContentItem* item : std::as_const(m_all)) {
        if (item->kind() == QLatin1String("mod"))
            mods.append({ item->fileId(), item->modId(), item->wants(), item->enabled() });
    }
    const ContentFacts::Links links = ContentFacts::link(mods);
    auto nameOf = [this](const QString& key) {
        const ContentItem* other = m_byKey.value(key);
        return other ? other->name() : key;
    };
    for (ContentItem* item : std::as_const(m_all)) {
        ContentItem::Ties ties;
        const QString key = item->fileId();
        if (item->data().empty) {
            ties.trouble = QStringLiteral("empty");
            ties.troubleText = tr("The file is empty: its download did not finish. Remove it and add it again.");
        } else if (item->kind() == QLatin1String("mod")) {
            ties.needs = links.needs.value(key);
            ties.neededBy = links.neededBy.value(key);
            ties.elsewhere = links.elsewhere.value(key);
            if (const QString twin = links.sameAs.value(key); !twin.isEmpty()) {
                const ContentItem* other = m_byKey.value(twin);
                ties.trouble = QStringLiteral("duplicate");
                ties.troubleText = tr("The same mod as %1, and both are on.").arg(other ? other->fileName() : twin);
            } else if (const QStringList off = links.needsOff.value(key); !off.isEmpty()) {
                QStringList names;
                for (const QString& other : off)
                    names.append(nameOf(other));
                ties.trouble = QStringLiteral("needsOff");
                ties.troubleText = names.size() == 1 ? tr("Needs %1, which is switched off.").arg(names.first())
                                                     : tr("Needs %1, which are switched off.").arg(names.join(QLatin1String(", ")));
            }
        } else if (item->kind() == QLatin1String("resourcepack")) {
            ties.order = item->enabled() ? static_cast<int>(m_order.indexOf(item->fileName())) : -1;
            ties.inUse = ties.order >= 0;
        } else if (item->kind() == QLatin1String("shaderpack")) {
            ties.inUse = item->enabled() && !m_shader.isEmpty() && item->fileName() == m_shader;
        }
        item->setTies(ties);
    }
}

// What surrounds the files: the list of what the pack brought, and what the game has selected.
// Small files, read on another thread all the same so binding the page stays one cheap step.
void InstanceContent::loadSurroundings()
{
    MinecraftInstance* inst = minecraft();
    if (!inst)
        return;
    const int generation = ++m_surroundings;
    const QString root = inst->instanceRoot();
    const QString game = inst->gameRoot();
    const QString type = m_item->packType();
    struct Found {
        ContentFacts::PackFiles pack;
        QStringList order;
        bool orderKnown = false;
        QString shader;
    };
    QPointer<InstanceContent> self(this);
    (void)QtConcurrent::run([self, generation, root, game, type] {
        auto bytes = [](const QString& path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        Found found;
        const QString format = PackRecord::keeps(type) ? QFileInfo(PackRecord::folder(root, type)).fileName() : QString();
        if (format == QLatin1String("mrpack"))
            found.pack = ContentFacts::modrinthPack(bytes(root + QStringLiteral("/mrpack/modrinth.index.json")), bytes(root + QStringLiteral("/mrpack/overrides.txt")) + '\n' + bytes(root + QStringLiteral("/mrpack/client-overrides.txt")));
        else if (format == QLatin1String("flame"))
            found.pack = ContentFacts::flamePack(bytes(root + QStringLiteral("/flame/manifest.json")), bytes(root + QStringLiteral("/flame/overrides.txt")));
        const QString options = game + QStringLiteral("/options.txt");
        if (QFileInfo::exists(options)) {
            const QString text = ContentFacts::GameText(bytes(options)).text;
            found.orderKnown = text.contains(QLatin1String("resourcePacks:"));
            found.order = ContentFacts::resourcePackOrder(text);
        }
        found.shader = ContentFacts::irisShader(QString::fromUtf8(bytes(game + QStringLiteral("/config/iris.properties"))));
        if (found.shader.isEmpty())
            found.shader = ContentFacts::optifineShader(QString::fromUtf8(bytes(game + QStringLiteral("/optionsshaders.txt"))));
        QMetaObject::invokeMethod(
            qApp,
            [self, generation, found, type] {
                if (!self || self->m_surroundings != generation)
                    return;
                const bool facts = found.pack.known != self->m_pack.known || found.orderKnown != self->m_orderKnown;
                self->m_pack = found.pack;
                self->m_packSource = type == QLatin1String("flame") ? QStringLiteral("curseforge") : type;
                self->m_order = found.order;
                self->m_orderKnown = found.orderKnown;
                self->m_shader = found.shader;
                if (facts)
                    emit self->factsChanged();
                self->m_everything = true;
                self->scheduleSync();
            },
            Qt::QueuedConnection);
    });
}

QObject* InstanceContent::byId(const QString& fileId) const
{
    return m_byKey.value(fileId);
}

QVariantList InstanceContent::related(QObject* object, const QString& which) const
{
    QVariantList out;
    const auto* item = qobject_cast<ContentItem*>(object);
    if (!item)
        return out;
    const QStringList keys = which == QLatin1String("neededBy") ? item->ties().neededBy : item->ties().needs;
    for (const QString& key : keys) {
        if (const ContentItem* other = m_byKey.value(key))
            out.append(QVariantMap{ { "fileId", key }, { "name", other->name() }, { "enabled", other->enabled() } });
    }
    return out;
}

bool InstanceContent::accepts(const QString& fileName, const QString& kind)
{
    QString name = fileName.toLower();
    if (name.endsWith(QLatin1String(".disabled")))
        name.chop(9);
    if (kind == QLatin1String("mod"))
        return name.endsWith(QLatin1String(".jar")) || name.endsWith(QLatin1String(".litemod"));
    return name.endsWith(QLatin1String(".zip"));
}

int InstanceContent::addFiles(const QVariantList& urls, const QString& kind)
{
    ResourceFolderModel* model = modelFor(kind);
    if (!model || refuseWhileRunning())
        return 0;
    QStringList added;
    for (const QVariant& value : urls) {
        const QUrl url = value.toUrl();
        const QString path = url.isLocalFile() ? url.toLocalFile() : value.toString();
        const QFileInfo info(path);
        if (!info.isFile() || !accepts(info.fileName(), kind))
            continue;
        // A file that is already in the folder under that name stays as it is.
        if (QFileInfo::exists(model->dir().filePath(info.fileName())))
            continue;
        if (model->installResource(path))
            added.append(model->dir().filePath(info.fileName()));
    }
    if (added.isEmpty())
        return 0;
    model->update();
    QStringList names;
    for (const QString& path : std::as_const(added))
        names.append(QFileInfo(path).fileName());
    record(added.size() == 1 ? tr("Added %1").arg(names.first()) : tr("Added %1 files").arg(added.size()), names.mid(0, 3).join(QLatin1String(", ")), [this, added] {
        QStringList left;
        for (const QString& path : added) {
            // Switched off since, it has another name; gone since, there is nothing to do.
            for (const QString& now : { path, path + QStringLiteral(".disabled") }) {
                if (QFileInfo::exists(now) && !Bin::toBin(now, nullptr))
                    left.append(QFileInfo(path).fileName());
            }
        }
        for (ResourceFolderModel* each : models())
            each->update();
        return left;
    });
    return static_cast<int>(added.size());
}

void InstanceContent::setInUse(QObject* object, bool on)
{
    auto* item = qobject_cast<ContentItem*>(object);
    if (!item || item->kind() != QLatin1String("resourcepack") || !m_orderKnown)
        return;
    QStringList files = m_order;
    if (on == files.contains(item->fileName()))
        return;
    // A pack that is selected goes on top of the others, which is last in the game's list.
    if (on)
        files.append(item->fileName());
    else
        files.removeAll(item->fileName());
    writeOrder(files, on ? tr("Selected %1 in the game").arg(item->name()) : tr("Deselected %1 in the game").arg(item->name()));
}

void InstanceContent::moveInOrder(QObject* object, int to)
{
    auto* item = qobject_cast<ContentItem*>(object);
    if (!item || !m_orderKnown)
        return;
    QStringList files = m_order;
    const qsizetype from = files.indexOf(item->fileName());
    if (from < 0 || files.isEmpty())
        return;
    to = std::clamp(to, 0, static_cast<int>(files.size()) - 1);
    if (to == from)
        return;
    files.move(from, to);
    writeOrder(files, tr("Moved %1 in the resource pack order").arg(item->name()));
}

// One line of the game's options changes; everything else in the file is written back as it was.
void InstanceContent::writeOrder(const QStringList& files, const QString& title)
{
    MinecraftInstance* inst = minecraft();
    if (!inst || refuseWhileRunning())
        return;
    const QString path = inst->gameRoot() + QStringLiteral("/options.txt");
    auto write = [path](const QStringList& order) {
        QFile source(path);
        if (!source.open(QIODevice::ReadOnly))
            return false;
        const ContentFacts::GameText before(source.readAll());
        source.close();
        const QString after = ContentFacts::withResourcePackOrder(before.text, order);
        if (after == before.text)
            return true;
        const auto bytes = before.bytesOf(after);
        if (!bytes)
            return false;
        QSaveFile target(path);
        if (!target.open(QIODevice::WriteOnly))
            return false;
        return target.write(*bytes) == bytes->size() && target.commit();
    };
    const QStringList before = m_order;
    if (!write(files)) {
        say(QStringLiteral("error"), tr("Could not change the resource packs"), tr("The game's options file could not be written."));
        return;
    }
    m_order = files;
    relink();
    emit settled();
    record(title, QString(), [this, write, before] {
        if (!write(before))
            return QStringList{ QStringLiteral("options.txt") };
        m_order = before;
        relink();
        emit settled();
        return QStringList();
    });
}

void InstanceContent::recount(){
    QVariantMap counts{ { "mod", 0 }, { "resourcepack", 0 }, { "shaderpack", 0 }, { "datapack", 0 } };
    int enabled = 0;
    int updates = 0;
    int held = 0;
    int trouble = 0;
    QVariantList updatable;
    QSet<QString> tags;
    size_t files = 0;
    for (ContentItem* item : std::as_const(m_all)) {
        files ^= qHash(item->fileId(), item->enabled() ? size_t(1) : size_t(2));
        const QString state = item->state();
        if (state != QLatin1String("on") && state != QLatin1String("off"))
            trouble++;
        counts[item->kind()] = counts.value(item->kind()).toInt() + 1;
        if (item->kind() == QLatin1String("mod") && item->enabled())
            enabled++;
        if (item->hasUpdate()) {
            updates++;
            updatable.append(QVariant::fromValue(static_cast<QObject*>(item)));
        } else if (item->pinned() && !item->updateVersion().isEmpty()) {
            held++;
        }
        if (!item->group().isEmpty())
            tags.insert(item->group());
    }
    if (counts != m_counts) {
        m_counts = counts;
        emit countsChanged();
    }
    // Once the list is read, the banner, the card and the Library's list say the same number.
    if (!m_loading && m_item)
        m_item->correctModCount(counts.value(QStringLiteral("mod")).toInt());
    // One switched, removed or put back, here or in the folder: which updates there are changes with it.
    if (!m_loading && m_item && files != m_filesTold) {
        m_filesTold = files;
        if (UpdatesBackend* backend = UpdatesBackend::active())
            backend->filesChanged(m_item->instanceId());
    }
    if (enabled != m_enabledCount) {
        m_enabledCount = enabled;
        emit enabledCountChanged();
    }
    if (trouble != m_troubleCount) {
        m_troubleCount = trouble;
        emit troubleCountChanged();
    }
    if (updates != m_updateCount || held != m_heldCount || updatable != m_updatable) {
        const bool moved = updates != m_updateCount;
        m_updateCount = updates;
        m_heldCount = held;
        m_updatable = updatable;
        emit updateCountChanged();
        if (moved && m_item)
            m_item->notifyChanged();
    }
    QStringList groups(tags.begin(), tags.end());
    groups.sort(Qt::CaseInsensitive);
    if (groups != m_groups) {
        m_groups = groups;
        emit groupsChanged();
    }
}

QList<ContentItem*> InstanceContent::itemsFrom(const QVariantList& list) const
{
    QList<ContentItem*> out;
    out.reserve(list.size());
    for (const QVariant& value : list) {
        if (auto* item = qobject_cast<ContentItem*>(value.value<QObject*>()))
            out.append(item);
    }
    return out;
}

QHash<QString, int> InstanceContent::rowsOf(ResourceFolderModel* model) const
{
    QHash<QString, int> rows;
    const int count = model->rowCount();
    rows.reserve(count);
    for (int row = 0; row < count; row++)
        rows.insert(stableId(model->at(row)), row);
    return rows;
}

bool InstanceContent::refuseWhileRunning()
{
    if (m_item && (m_item->running() || m_item->launching())) {
        say(QStringLiteral("warning"), tr("Close the game first"), tr("Changing files while Minecraft is open can crash it."));
        return true;
    }
    return false;
}

QString describe(const QList<ContentItem*>& items)
{
    return items.size() == 1 ? items.first()->name() : QObject::tr("%1 files").arg(items.size());
}

void InstanceContent::setEnabled(const QVariantList& list, bool on)
{
    if (refuseWhileRunning())
        return;
    QList<ContentItem*> todo;
    for (ContentItem* item : itemsFrom(list)) {
        if (item->enabled() != on)
            todo.append(item);
    }
    if (todo.isEmpty())
        return;

    QStringList keys;
    for (ContentItem* item : std::as_const(todo))
        keys.append(item->fileId());

    const QStringList stuck = switchFiles(keys, on);
    if (!stuck.isEmpty()) {
        const QString what = stuck.size() == 1 ? namesOf(stuck).constFirst() : tr("%1 files").arg(stuck.size());
        say(QStringLiteral("error"), on ? tr("%1 is still off").arg(what) : tr("%1 is still on").arg(what),
            tr("Another program may have it open. Packs that are folders can't be turned on or off."));
        keys.removeIf([&stuck](const QString& key) { return stuck.contains(key); });
        todo.removeIf([&stuck](ContentItem* item) { return stuck.contains(item->fileId()); });
        if (keys.isEmpty())
            return;
    }
    record(on ? tr("Enabled %1").arg(describe(todo)) : tr("Disabled %1").arg(describe(todo)), QString(), [this, keys, on] { return namesOf(switchFiles(keys, !on)); });
    m_activeLoadout.clear();
    recount();
    refreshLoadouts();
}

// Switches files on or off through the folder models. Shared by the actions and their undo. A row says what the file is
// after it was tried, not what was asked.
QStringList InstanceContent::switchFiles(const QStringList& which, bool enable)
{
    QHash<QString, QModelIndexList> byKind;
    QHash<QString, QHash<QString, int>> rows;
    QList<std::pair<ContentItem*, int>> asked;
    QStringList stuck;
    for (const QString& key : which) {
        ContentItem* item = m_byKey.value(key);
        ResourceFolderModel* model = item ? modelFor(item->kind()) : nullptr;
        if (model && !rows.contains(item->kind()))
            rows.insert(item->kind(), rowsOf(model));
        const int row = model ? rows[item->kind()].value(item->resourceId(), -1) : -1;
        if (row < 0) {
            stuck.append(key);
            continue;
        }
        byKind[item->kind()].append(model->index(row, 0));
        asked.append({ item, row });
    }
    for (auto it = byKind.begin(); it != byKind.end(); ++it) {
        // The base class on purpose: the mod model's own version asks questions in a dialog.
        modelFor(it.key())->ResourceFolderModel::setResourceEnabled(it.value(), enable ? EnableAction::ENABLE : EnableAction::DISABLE);
    }
    for (const auto& [item, row] : std::as_const(asked)) {
        // Switching keeps the rows where they are.
        const bool on = modelFor(item->kind())->ResourceFolderModel::at(row).enabled();
        item->setEnabledNow(on);
        if (on != enable)
            stuck.append(item->fileId());
    }
    scheduleSync();
    return stuck;
}

QStringList InstanceContent::namesOf(const QStringList& keys) const
{
    QStringList names;
    for (const QString& key : keys) {
        const ContentItem* item = m_byKey.value(key);
        names.append(item ? item->name() : key.section(QLatin1Char(':'), 1));
    }
    return names;
}

void InstanceContent::remove(const QVariantList& list)
{
    if (refuseWhileRunning())
        return;
    const QList<ContentItem*> items = itemsFrom(list);
    if (items.isEmpty())
        return;

    struct Trashed {
        QString kind;
        QString original;
        QString inBin;
        QString indexFile;
        QByteArray indexBytes;
    };
    QList<Trashed> done;
    QStringList names;
    for (ContentItem* item : items) {
        ResourceFolderModel* model = modelFor(item->kind());
        if (!model)
            continue;
        Trashed entry{ item->kind(), item->filePath(), QString(), QString(), QByteArray() };
        // What the launcher knows about the file goes with it, so bringing it back is complete.
        if (Resource::Ptr resource = model->find(item->enabled() ? item->resourceId() : item->resourceId() + QStringLiteral(".disabled"))) {
            entry.indexFile = indexFileOf(*resource, model->indexDir());
            QFile index(entry.indexFile);
            if (!entry.indexFile.isEmpty() && index.open(QIODevice::ReadOnly))
                entry.indexBytes = index.readAll();
        }
        if (!Bin::toBin(entry.original, &entry.inBin) || entry.inBin.isEmpty()) {
            say(QStringLiteral("error"), tr("Could not remove %1").arg(item->name()), (OnWindows ? tr("The file is in use or the recycle bin is not available.") : tr("The file is in use or the trash is not available.")));
            continue;
        }
        if (!entry.indexFile.isEmpty())
            QFile::remove(entry.indexFile);
        done.append(entry);
        names.append(item->name());
        m_gone.insert(item->fileId());
    }
    if (done.isEmpty())
        return;

    // The rows go now; the folder model catches up a moment later.
    QSet<QString> goneKeys = m_gone;
    QList<ContentItem*> kept;
    QList<ContentItem*> dropped;
    for (ContentItem* item : std::as_const(m_all)) {
        if (goneKeys.contains(item->fileId()))
            dropped.append(item);
        else
            kept.append(item);
    }
    m_all = kept;
    QVariantList variants;
    for (ContentItem* item : std::as_const(m_all))
        variants.append(QVariant::fromValue(static_cast<QObject*>(item)));
    m_itemsVariant = variants;
    for (ContentItem* item : std::as_const(dropped)) {
        m_byKey.remove(item->fileId());
        item->deleteLater();
    }
    emit itemsChanged();
    emit changed();
    recount();
    for (ResourceFolderModel* model : models())
        model->update();

    const QString detail = names.size() > 1 ? names.mid(0, 3).join(QLatin1String(", ")) : QFileInfo(done.first().original).fileName();
    record(tr("Removed %1").arg(names.size() == 1 ? names.first() : tr("%1 files").arg(names.size())), detail, [this, left = std::make_shared<QList<Trashed>>(done)] {
        QStringList failed;
        for (qsizetype i = left->size() - 1; i >= 0; i--) {
            const Trashed& entry = left->at(i);
            // One that was put in again meanwhile stays, with what is known about it.
            if (!moveBack(entry.inBin, entry.original)) {
                failed.prepend(QFileInfo(entry.original).fileName());
                continue;
            }
            if (!entry.indexFile.isEmpty() && !entry.indexBytes.isEmpty()) {
                if (const QString why = KeptFile::save(entry.indexFile, entry.indexBytes); !why.isEmpty())
                    qWarning() << entry.indexFile << "could not be put back:" << why;
            }
            left->removeAt(i);
        }
        m_gone.clear();
        for (ResourceFolderModel* model : models())
            model->update();
        return failed;
    });
}

void InstanceContent::setGroup(const QVariantList& list, const QString& name)
{
    auto* model = qobject_cast<ModFolderModel*>(modelFor(QStringLiteral("mod")));
    if (!model)
        return;
    QHash<QString, int> rows;
    bool any = false;
    for (ContentItem* item : itemsFrom(list)) {
        if (item->kind() != QLatin1String("mod"))
            continue;
        if (rows.isEmpty())
            rows = rowsOf(model);
        const int row = rows.value(item->resourceId(), -1);
        if (row < 0)
            continue;
        model->groups().assign(static_cast<const Mod&>(model->ResourceFolderModel::at(row)), name);
        any = true;
    }
    if (any) {
        model->groupsEdited();
        scheduleSync();
    }
}

void InstanceContent::refreshLoadouts()
{
    MinecraftInstance* inst = minecraft();
    auto* model = qobject_cast<ModFolderModel*>(modelFor(QStringLiteral("mod")));
    if (!inst || !model) {
        return;
    }
    ModLoadouts loadouts(inst->instanceRoot());
    loadouts.load();
    const QStringList names = loadouts.loadoutNames();

    QList<QStringList> keys;
    QList<bool> on;
    const int rows = model->rowCount();
    keys.reserve(rows);
    for (int row = 0; row < rows; row++) {
        const auto& mod = static_cast<const Mod&>(model->ResourceFolderModel::at(row));
        keys.append(ModGroups::keysFor(mod));
        on.append(mod.enabled());
    }

    QVariantList list;
    QString active;
    for (const QString& name : names) {
        int enabled = 0;
        int known = 0;
        bool same = true;
        for (int i = 0; i < keys.size(); i++) {
            if (!loadouts.knowsMod(name, keys.at(i)))
                continue;
            known++;
            const bool want = loadouts.isEnabledIn(name, keys.at(i));
            enabled += want ? 1 : 0;
            if (want != on.at(i))
                same = false;
        }
        list.append(QVariantMap{ { "loadoutId", name }, { "name", name }, { "detail", tr("%1 of %2 mods on").arg(enabled).arg(known) } });
        if (same && known > 0 && active.isEmpty())
            active = name;
    }
    if (list != m_loadouts || active != m_activeLoadout) {
        m_loadouts = list;
        m_activeLoadout = active;
        emit loadoutsChanged();
    }
}

void InstanceContent::applyLoadout(const QString& loadoutId)
{
    if (refuseWhileRunning())
        return;
    MinecraftInstance* inst = minecraft();
    auto* model = qobject_cast<ModFolderModel*>(modelFor(QStringLiteral("mod")));
    if (!inst || !model)
        return;
    ModLoadouts loadouts(inst->instanceRoot());
    loadouts.load();
    if (!loadouts.has(loadoutId))
        return;

    QStringList turnOn;
    QStringList turnOff;
    for (ContentItem* item : std::as_const(m_all)) {
        if (item->kind() != QLatin1String("mod"))
            continue;
        const Resource::Ptr resource = model->find(item->enabled() ? item->resourceId() : item->resourceId() + QStringLiteral(".disabled"));
        if (!resource)
            continue;
        const QStringList keys = ModGroups::keysFor(static_cast<const Mod&>(*resource));
        // A mod added after the loadout was saved stays as it is.
        if (!loadouts.knowsMod(loadoutId, keys))
            continue;
        const bool want = loadouts.isEnabledIn(loadoutId, keys);
        if (want == item->enabled())
            continue;
        (want ? turnOn : turnOff).append(item->fileId());
    }
    if (turnOn.isEmpty() && turnOff.isEmpty())
        return;

    const QStringList stuck = switchFiles(turnOn, true) + switchFiles(turnOff, false);
    const auto moved = [&stuck](QStringList keys) {
        keys.removeIf([&stuck](const QString& key) { return stuck.contains(key); });
        return keys;
    };
    const QStringList on = moved(turnOn);
    const QStringList off = moved(turnOff);
    if (!stuck.isEmpty())
        say(QStringLiteral("warning"), tr("%Ln files could not be switched", "", static_cast<int>(stuck.size())), namesOf(stuck).mid(0, 3).join(QLatin1String(", ")));
    if (!on.isEmpty() || !off.isEmpty())
        record(tr("Switched to %1").arg(loadoutId), tr("%Ln mods changed", "", static_cast<int>(on.size() + off.size())),
               [this, on, off] { return namesOf(switchFiles(on, false) + switchFiles(off, true)); });
    if (!stuck.isEmpty()) {
        refreshLoadouts();
        return;
    }
    m_activeLoadout = loadoutId;
    emit loadoutsChanged();
}

void InstanceContent::saveLoadout(const QString& name)
{
    MinecraftInstance* inst = minecraft();
    auto* model = qobject_cast<ModFolderModel*>(modelFor(QStringLiteral("mod")));
    const QString clean = name.trimmed();
    if (!inst || !model || clean.isEmpty())
        return;
    QList<QStringList> enabledKeys;
    QList<QStringList> allKeys;
    const int rows = model->rowCount();
    for (int row = 0; row < rows; row++) {
        const auto& mod = static_cast<const Mod&>(model->ResourceFolderModel::at(row));
        const QStringList keys = ModGroups::keysFor(mod);
        allKeys.append(keys);
        if (mod.enabled())
            enabledKeys.append(keys);
    }
    ModLoadouts loadouts(inst->instanceRoot());
    loadouts.load();
    loadouts.capture(clean, enabledKeys, allKeys);
    if (!loadouts.save()) {
        say(QStringLiteral("error"), tr("Could not save the loadout"), tr("The instance folder is not writable."));
        return;
    }
    refreshLoadouts();
}

void InstanceContent::removeLoadout(const QString& loadoutId)
{
    MinecraftInstance* inst = minecraft();
    if (!inst)
        return;
    ModLoadouts loadouts(inst->instanceRoot());
    loadouts.load();
    loadouts.remove(loadoutId);
    if (!loadouts.save())
        say(QStringLiteral("error"), tr("Could not remove the loadout"), tr("The instance folder is not writable."));
    refreshLoadouts();
}

QObject* InstanceContent::find(const QString& name) const
{
    for (ContentItem* item : m_all) {
        if (item->name() == name)
            return item;
    }
    return nullptr;
}

void InstanceContent::reveal(QObject* object)
{
    if (auto* item = qobject_cast<ContentItem*>(object))
        DesktopServices::openPath(QFileInfo(item->filePath()).absolutePath());
}

void InstanceContent::recordChoice(const QString& title, const QString& detail, const std::function<void()>& undo)
{
    record(title, detail, [undo] {
        undo();
        return QStringList();
    }, false);
}

void InstanceContent::record(const QString& title, const QString& detail, std::function<QStringList()> undo, bool files)
{
    Change change;
    change.id = QStringLiteral("c%1").arg(100 + ++m_serial);
    change.when = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    change.title = title;
    change.detail = detail;
    change.undo = std::move(undo);
    change.files = files;
    m_history.prepend(change);
    while (m_history.size() > 30)
        m_history.removeLast();
    emit historyChanged();
}

QVariantList InstanceContent::history() const
{
    QList<const Change*> all;
    for (const Change& change : m_history)
        all.append(&change);
    for (const Change& change : m_snapshotHistory)
        all.append(&change);
    std::stable_sort(all.begin(), all.end(), [](const Change* a, const Change* b) { return a->when > b->when; });
    QVariantList out;
    for (const Change* change : std::as_const(all)) {
        out.append(QVariantMap{ { "changeId", change->id }, { "when", change->when }, { "title", change->title }, { "detail", change->detail } });
    }
    return out;
}

bool InstanceContent::undo(QString changeId)
{
    // Putting files back is changing files too, so it waits for the game like the change did; the entry stays.
    // A run of updates waits for the game itself.
    auto touchesFiles = [&changeId](const QList<Change>& list) {
        return std::any_of(list.cbegin(), list.cend(), [&changeId](const Change& change) { return change.id == changeId && change.files; });
    };
    if (!changeId.startsWith(QLatin1String("run:")) && (touchesFiles(m_history) || touchesFiles(m_snapshotHistory)) && refuseWhileRunning())
        return false;
    std::optional<Change> change;
    for (const QList<Change>* list : { &m_history, &m_snapshotHistory }) {
        for (const Change& each : *list) {
            if (!change && each.id == changeId)
                change = each;
        }
    }
    if (!change)
        return false;
    const QStringList left = change->undo ? change->undo() : QStringList();
    scheduleSync();
    if (!left.isEmpty()) {
        const QString what = left.size() <= 3 ? left.join(QLatin1String(", ")) : tr("%1 files").arg(left.size());
        say(QStringLiteral("error"), tr("Could not undo: %1").arg(change->title),
            (OnWindows ? tr("Not put back: %1. It may be there again already, open in another program, or gone from the recycle bin.") : tr("Not put back: %1. It may be there again already, open in another program, or gone from the trash.")).arg(what));
        return false;
    }
    for (QList<Change>* list : { &m_history, &m_snapshotHistory })
        list->removeIf([&changeId](const Change& each) { return each.id == changeId; });
    emit historyChanged();
    // A run of updates is put back off this thread and says itself how that went.
    if (!change->id.startsWith(QLatin1String("run:")))
        say(QStringLiteral("success"), tr("Undone: %1").arg(change->title));
    return true;
}

// A mod's version as it is now, before an older one takes its place.
::Updates::WentOut InstanceContent::leaving(ContentItem* item) const
{
    ::Updates::WentOut out;
    out.key = updateKey(item);
    out.version = item->version();
    out.fileName = item->fileName();
    out.came = static_cast<qint64>(item->lastUpdated());
    if (ResourceFolderModel* model = modelFor(item->kind())) {
        if (Resource::Ptr resource = model->find(item->enabled() ? item->resourceId() : item->resourceId() + QStringLiteral(".disabled")); resource && resource->metadata())
            out.versionId = resource->metadata()->fileId.toString();
    }
    return out;
}

// The mod updates the launcher has made and still has the old files for.
void InstanceContent::refreshHistory()
{
    MinecraftInstance* inst = minecraft();
    m_snapshotHistory.clear();
    m_before.clear();
    if (!inst)
        return;
    const QString root = ModUpdateBackup::snapshotsRoot(inst);
    const QStringList names = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    static const QRegularExpression versionLine(QStringLiteral("x-prismlauncher-version-number\\s*=\\s*\"([^\"]*)\""));
    for (const QString& name : names) {
        const QString path = QDir(root).filePath(name);
        const auto backup = ModUpdateBackup::load(path);
        if (!backup || backup->entries().isEmpty())
            continue;
        QStringList titles;
        for (const auto& entry : backup->entries()) {
            titles.append(entry.name.isEmpty() ? entry.newFile : entry.name);
            QString before;
            if (!entry.oldIndexFile.isEmpty()) {
                QFile index(QDir(path).filePath(QStringLiteral("index/") + entry.oldIndexFile));
                if (index.open(QIODevice::ReadOnly))
                    before = versionLine.match(QString::fromUtf8(index.readAll())).captured(1);
            }
            if (!entry.newFile.isEmpty())
                m_before.insert(entry.newFile, { before, static_cast<double>(backup->created().toMSecsSinceEpoch()) });
        }
        Change change;
        change.id = QStringLiteral("snap:") + name;
        change.when = static_cast<double>(backup->created().toMSecsSinceEpoch());
        change.title = backup->entries().size() == 1 ? tr("Updated %1").arg(titles.first()) : tr("Updated %1 mods").arg(backup->entries().size());
        change.detail = titles.mid(0, 3).join(QLatin1String(", "));
        change.undo = [this, path] {
            auto* model = qobject_cast<ModFolderModel*>(modelFor(QStringLiteral("mod")));
            const auto backup = ModUpdateBackup::load(path);
            QStringList files;
            if (backup) {
                for (const auto& entry : backup->entries())
                    files.append(entry.name.isEmpty() ? entry.newFile : entry.name);
            }
            QList<::Updates::WentOut> out;
            if (backup) {
                for (const auto& entry : backup->entries()) {
                    if (ContentItem* there = m_byKey.value(QStringLiteral("mod:") + entry.newFile))
                        out.append(leaving(there));
                }
            }
            QStringList summary;
            const bool reverted = model && backup && backup->revert(model, summary);
            if (reverted) {
                backup->remove();
                if (UpdatesBackend* updates = UpdatesBackend::active(); updates && m_item)
                    updates->wentBack(m_item->instanceId(), out);
            }
            refreshHistory();
            return reverted ? QStringList() : files.isEmpty() ? QStringList{ QFileInfo(path).fileName() } : files;
        };
        m_snapshotHistory.append(change);
    }
    // Runs of updates, each one entry that puts every mod of it back.
    if (UpdatesBackend* updates = UpdatesBackend::active(); updates && m_item) {
        const QString id = m_item->instanceId();
        for (const QVariant& value : updates->runs(id)) {
            const QVariantMap run = value.toMap();
            const QString runId = run.value(QStringLiteral("runId")).toString();
            Change change;
            change.id = QStringLiteral("run:") + runId;
            change.when = run.value(QStringLiteral("when")).toDouble();
            change.title = run.value(QStringLiteral("title")).toString();
            change.detail = run.value(QStringLiteral("detail")).toString();
            change.undo = [id, runId] {
                if (UpdatesBackend* updates = UpdatesBackend::active())
                    updates->undoRun(id, runId);
                return QStringList();
            };
            m_snapshotHistory.append(change);
        }
    }
    emit historyChanged();
}

bool InstanceContent::rollback(QObject* object, bool)
{
    auto* item = qobject_cast<ContentItem*>(object);
    if (!item || item->previousVersion().isEmpty())
        return false;
    // The launcher keeps its last updates as a whole; going back means going back to before that update.
    for (const Change& change : std::as_const(m_snapshotHistory)) {
        if (std::abs(change.when - item->lastUpdated()) < 1000) {
            return undo(change.id);
        }
    }
    return false;
}

void InstanceContent::check()
{
    UpdatesBackend* updates = UpdatesBackend::active();
    if (!m_item || !updates)
        return;
    if (APPLICATION->settings()->get("ModMetadataDisabled").toBool()) {
        say(QStringLiteral("warning"), tr("Updates are off"), tr("Portal isn't saving where mods came from, so it can't check for newer versions."));
        return;
    }
    updates->check(m_item->instanceId());
}

QString InstanceContent::updateKey(QObject* object) const
{
    auto* item = qobject_cast<ContentItem*>(object);
    return item && !item->project().isEmpty() ? Discovery::projectKey(item->source(), item->project()) : QString();
}

QObject* InstanceContent::byUpdateKey(const QString& key) const
{
    if (key.isEmpty())
        return nullptr;
    for (ContentItem* item : m_all) {
        if (!item->project().isEmpty() && Discovery::projectKey(item->source(), item->project()) == key)
            return item;
    }
    return nullptr;
}

// The backend says what is newer; every row and count here takes it from there.
void InstanceContent::applyOffers()
{
    UpdatesBackend* updates = UpdatesBackend::active();
    if (!m_item || !updates)
        return;
    const QString id = m_item->instanceId();
    const QVariantMap state = updates->stateFor(id);
    const bool checking = state.value(QStringLiteral("state")).toString() == QLatin1String("checking");
    const double checkedAt = state.value(QStringLiteral("checkedAt")).toDouble();
    if (checking != m_checking || !qFuzzyCompare(checkedAt + 1, m_checkedAt + 1)) {
        m_checking = checking;
        m_checkedAt = checkedAt;
        emit checkingChanged();
    }
    const QStringList running = updates->keysRunning(id);
    const QSet<QString> runningSet(running.cbegin(), running.cend());
    const bool updating = !runningSet.isEmpty();
    if (updating != m_updating) {
        m_updating = updating;
        emit updatingChanged();
    }
    const QHash<QString, QString> versions = updates->rowVersions(id);
    if (versions == m_offerVersions && runningSet == m_running)
        return;
    m_offerVersions = versions;
    m_running = runningSet;
    for (ContentItem* item : std::as_const(m_all)) {
        const QString key = item->project().isEmpty() ? QString() : Discovery::projectKey(item->source(), item->project());
        item->setUpdateVersion(key.isEmpty() ? QString() : m_offerVersions.value(key));
        item->setUpdating(!key.isEmpty() && m_running.contains(key));
    }
    recount();
}

void InstanceContent::updateAll()
{
    UpdatesBackend* updates = UpdatesBackend::active();
    if (!m_item || !updates)
        return;
    if (updates->countFor(m_item->instanceId()) == 0) {
        check();
        return;
    }
    updates->start(m_item->instanceId(), {});
}

void InstanceContent::update(const QVariantList& list)
{
    UpdatesBackend* updates = UpdatesBackend::active();
    if (!m_item || !updates)
        return;
    QStringList keys;
    for (ContentItem* item : itemsFrom(list)) {
        if (item->hasUpdate() && !item->updating())
            keys.append(updateKey(item));
    }
    keys.removeAll(QString());
    if (!keys.isEmpty())
        updates->start(m_item->instanceId(), keys);
}

void InstanceContent::hold(const QVariantList& list, const QString& reason)
{
    UpdatesBackend* updates = UpdatesBackend::active();
    if (!m_item || !updates)
        return;
    const QString id = m_item->instanceId();
    QStringList keys;
    QStringList names;
    for (ContentItem* item : itemsFrom(list)) {
        const QString key = updateKey(item);
        if (key.isEmpty() || item->pinned())
            continue;
        keys.append(key);
        names.append(item->name());
    }
    if (keys.isEmpty())
        return;
    for (const QString& key : std::as_const(keys))
        updates->hold(id, key, reason);
    const QString what = names.size() == 1 ? names.constFirst() : tr("%1 files").arg(names.size());
    recordChoice(tr("Pinned %1").arg(what), reason.trimmed().isEmpty() ? tr("Update all skips it") : reason.trimmed(), [id, keys] {
        if (UpdatesBackend* updates = UpdatesBackend::active()) {
            for (const QString& key : keys)
                updates->release(id, key);
        }
    });
}

void InstanceContent::release(const QVariantList& list)
{
    UpdatesBackend* updates = UpdatesBackend::active();
    if (!m_item || !updates)
        return;
    const QString id = m_item->instanceId();
    QHash<QString, QString> reasons;
    QStringList names;
    for (ContentItem* item : itemsFrom(list)) {
        const QString key = updateKey(item);
        if (key.isEmpty() || !item->pinned())
            continue;
        reasons.insert(key, updates->offer(id, key).value(QStringLiteral("heldReason")).toString());
        names.append(item->name());
    }
    if (reasons.isEmpty())
        return;
    for (auto it = reasons.cbegin(); it != reasons.cend(); ++it)
        updates->release(id, it.key());
    recordChoice(tr("Unpinned %1").arg(names.size() == 1 ? names.constFirst() : tr("%1 files").arg(names.size())), tr("It gets updates again"), [id, reasons] {
        if (UpdatesBackend* updates = UpdatesBackend::active()) {
            for (auto it = reasons.cbegin(); it != reasons.cend(); ++it)
                updates->hold(id, it.key(), it.value());
        }
    });
}

void InstanceContent::skipVersion(QObject* object)
{
    UpdatesBackend* updates = UpdatesBackend::active();
    auto* item = qobject_cast<ContentItem*>(object);
    if (!m_item || !updates || !item)
        return;
    const QString id = m_item->instanceId();
    const QString key = updateKey(item);
    const QString version = item->updateVersion();
    if (key.isEmpty() || version.isEmpty())
        return;
    updates->skip(id, key);
    recordChoice(tr("Skipped %1 %2").arg(item->name(), version), tr("You'll still be offered newer versions"), [id, key] {
        if (UpdatesBackend* updates = UpdatesBackend::active())
            updates->unskip(id, key);
    });
}

void InstanceContent::updateNow(QObject* object)
{
    UpdatesBackend* updates = UpdatesBackend::active();
    const QString key = updateKey(object);
    if (m_item && updates && !key.isEmpty())
        updates->start(m_item->instanceId(), { key });
}

void InstanceContent::unskipVersion(QObject* object)
{
    UpdatesBackend* updates = UpdatesBackend::active();
    auto* item = qobject_cast<ContentItem*>(object);
    if (!m_item || !updates || !item)
        return;
    const QString key = updateKey(item);
    if (!key.isEmpty())
        updates->unskip(m_item->instanceId(), key);
}

// ---------------------------------------------------------------------------
// Versions and pins

namespace {

QString loaderWord(const QStringList& loaders)
{
    for (const QString& loader : loaders) {
        if (loader == QLatin1String("neoforge"))
            return QStringLiteral("NeoForge");
        if (loader == QLatin1String("forge") || loader == QLatin1String("fabric") || loader == QLatin1String("quilt"))
            return loader.left(1).toUpper() + loader.mid(1);
    }
    return {};
}

}  // namespace

QVariantList InstanceContent::versionRows() const
{
    QVariantList out;
    if (!m_versions)
        return out;
    // "Newest" is the newest one this instance can run.
    bool newestSeen = false;
    for (const ::Updates::Build& v : std::as_const(m_versions->builds)) {
        const bool fits = ::Updates::fitsGame(v, m_versions->game);
        const bool newest = fits && !newestSeen;
        newestSeen = newestSeen || fits;
        out.append(QVariantMap{ { "id", v.id },
                                { "version", v.number },
                                { "gameVersion", fits && !m_versions->game.isEmpty() ? m_versions->game : v.gameVersions.value(0) },
                                { "loader", loaderWord(v.loaders) },
                                { "channel", v.channel.isEmpty() ? QStringLiteral("release") : v.channel },
                                { "date", static_cast<double>(v.published) },
                                { "compatible", fits },
                                { "current", m_versions->isCurrent(v) },
                                { "latest", newest } });
    }
    return out;
}

QVariantList InstanceContent::versionsFor(QObject* object)
{
    auto* item = qobject_cast<ContentItem*>(object);
    if (!item)
        return {};
    if (m_versions && m_versions->fileId == item->fileId()) {
        if (m_versionsState == QLatin1String("ready"))
            return versionRows();
        if (m_versionsState == QLatin1String("loading"))
            return {};
    }
    loadVersions(item);
    return {};
}

void InstanceContent::loadVersions(ContentItem* item, int lookup)
{
    const int serial = ++m_versionsSerial;
    m_versions = std::make_unique<VersionChoice>();
    m_versions->fileId = item->fileId();
    m_versions->currentFile = item->fileName();
    auto finish = [this](const QString& state) {
        m_versionsState = state;
        emit versionsChanged();
    };

    MinecraftInstance* inst = minecraft();
    ResourceFolderModel* model = modelFor(item->kind());
    const Resource::Ptr resource =
        model ? model->find(item->enabled() ? item->resourceId() : item->resourceId() + QStringLiteral(".disabled")) : Resource::Ptr();
    if (!inst || !resource || !resource->metadata() || resource->metadata()->projectId.toString().isEmpty()) {
        // Older updates could lose their index entry. Identify the installed
        // bytes on both sites before declaring that no versions can be offered.
        if (inst && resource && lookup < 2 && !APPLICATION->settings()->get("ModMetadataDisabled").toBool() && !UpdatesBackend::scriptedWithoutStandIn()) {
            finish(QStringLiteral("loading"));
            const auto provider = lookup == 0 ? ModPlatform::ResourceProvider::MODRINTH : ModPlatform::ResourceProvider::FLAME;
            auto identify = makeShared<EnsureMetadataTask>(resource.get(), model->indexDir(), provider);
            auto* sequence = new SequentialTask(tr("Finding the file's download source"));
            if (identify->getHashingTask())
                sequence->addTask(identify->getHashingTask());
            sequence->addTask(identify);
            const QPointer<ContentItem> row(item);
            connect(sequence, &Task::finished, this, [this, sequence, row, resource, serial, lookup, model] {
                sequence->deleteLater();
                if (serial != m_versionsSerial || !row)
                    return;
                model->update();
                loadVersions(row, resource->metadata() ? 2 : lookup + 1);
            });
            sequence->start();
            return;
        }
        finish(QStringLiteral("untracked"));
        return;
    }

    // Asked where an update is looked for, so a scripted run's stand-in answers it too. Builds for another
    // loader are no use here; builds for another game version are listed, and marked.
    UpdatesBackend* updates = UpdatesBackend::active();
    const bool flame = resource->metadata()->provider == ModPlatform::ResourceProvider::FLAME;
    m_versions->key = Discovery::projectKey(flame ? QStringLiteral("curseforge") : QStringLiteral("modrinth"), resource->metadata()->projectId.toString());
    m_versions->slug = resource->metadata()->slug;
    m_versions->currentId = resource->metadata()->fileId.toString();
    m_versions->game = m_item->mcVersion();
    if (!updates) {
        finish(QStringLiteral("failed"));
        return;
    }
    finish(QStringLiteral("loading"));
    QPointer<InstanceContent> self(this);
    updates->versionsOf(m_item->instanceId(), m_versions->key, item->kind(), m_versions->currentId, [self, serial](bool ok, const QList<::Updates::Build>& builds) {
        if (!self || serial != self->m_versionsSerial || !self->m_versions)
            return;
        VersionChoice& versions = *self->m_versions;
        versions.builds = builds;
        if (std::none_of(builds.cbegin(), builds.cend(), [&versions](const ::Updates::Build& build) { return build.id == versions.currentId; }))
            versions.currentId.clear();
        self->m_versionsState = !ok ? QStringLiteral("failed") : builds.isEmpty() ? QStringLiteral("empty") : QStringLiteral("ready");
        emit self->versionsChanged();
    });
}

void InstanceContent::storePins()
{
    if (!m_pins.save())
        say(QStringLiteral("error"), tr("Could not save the pin"), tr("The instance folder is not writable."));
    if (UpdatesBackend* updates = UpdatesBackend::active(); updates && m_item)
        updates->reloadChoices(m_item->instanceId());
    // Every row is read again: the pin shows on the file it holds, whatever its name is now.
    m_everything = true;
    scheduleSync();
}

void InstanceContent::pinTo(QObject* object, const QString& buildId)
{
    auto* item = qobject_cast<ContentItem*>(object);
    if (!item || item->pinKey().isEmpty() || !m_versions || m_versions->fileId != item->fileId())
        return;
    // By its id: the builds for several games or loaders can all be called "0.5.1.j".
    const auto wanted = std::find_if(m_versions->builds.cbegin(), m_versions->builds.cend(), [&buildId](const ::Updates::Build& v) { return v.id == buildId; });
    if (wanted == m_versions->builds.cend())
        return;
    const QString version = wanted->number;

    const QString key = item->pinKey();
    const QString name = item->name();
    const bool wasPinned = m_pins.isPinned(key);
    const QString heldBefore = m_pins.versionOf(key);
    auto hold = [this, key, name, version, wasPinned, heldBefore] {
        m_pins.pin(key, version);
        storePins();
        recordChoice(tr("Pinned %1 to %2").arg(name, version), tr("Update all skips it"), [this, key, wasPinned, heldBefore] {
            if (wasPinned)
                m_pins.pin(key, heldBefore);
            else
                m_pins.unpin(key);
            storePins();
        });
    };

    if (m_versions->isCurrent(*wanted)) {
        hold();
        return;
    }

    ResourceFolderModel* model = modelFor(item->kind());
    UpdatesBackend* updates = UpdatesBackend::active();
    if (!minecraft() || !model || !updates || !m_item)
        return;
    if (m_updating) {
        say(QStringLiteral("error"), tr("Could not change %1").arg(name),
            tr("%1 is already updating. Pick the version again when that's done.").arg(m_item->name()));
        return;
    }

    // The road an update takes: the queue (pause, cancel, a named reason when it fails), the swap that keeps
    // the old file until the new one is checked, and a run in History that puts it back, hold and all.
    // Picked while the game runs, the new file goes in when it closes, as an update's does.
    UpdatesBackend::HandPick pick;
    pick.key = m_versions->key;
    pick.build = *wanted;
    pick.title = name;
    pick.slug = m_versions->slug;
    pick.type = item->kind();
    pick.folder = model->dir().absolutePath();
    pick.indexDir = model->indexDir().absolutePath();
    pick.fileName = item->fileName();
    pick.disabled = !item->enabled();
    pick.fromVersion = item->version();
    pick.origin = item->origin();

    item->setUpdating(true);
    m_updating = true;
    emit updatingChanged();
    // The list was about the file that is going; the next question asks the site again.
    m_versionsSerial++;
    m_versions.reset();
    m_versionsState.clear();
    emit versionsChanged();

    QPointer<InstanceContent> self(this);
    QPointer<ResourceFolderModel> folder(model);
    updates->changeTo(m_item->instanceId(), pick, [self, folder](bool ok, const QString&) {
        if (!self)
            return;
        if (self->m_updating) {
            self->m_updating = false;
            emit self->updatingChanged();
            for (ContentItem* row : std::as_const(self->m_all))
                row->setUpdating(false);
        }
        if (folder)
            folder->update();
        self->refreshHistory();
        if (!ok)
            self->scheduleSync();
    });
}

void InstanceContent::unpin(const QVariantList& list)
{
    QHash<QString, QString> held;
    QStringList names;
    for (ContentItem* item : itemsFrom(list)) {
        if (!item->pinned() || item->pinKey().isEmpty())
            continue;
        held.insert(item->pinKey(), m_pins.versionOf(item->pinKey()));
        names.append(item->name());
    }
    if (held.isEmpty())
        return;
    for (auto it = held.cbegin(); it != held.cend(); ++it)
        m_pins.unpin(it.key());
    storePins();
    recordChoice(tr("Unpinned %1").arg(names.size() == 1 ? names.first() : tr("%1 files").arg(names.size())), QString(), [this, held] {
        for (auto it = held.cbegin(); it != held.cend(); ++it)
            m_pins.pin(it.key(), it.value());
        storePins();
    });
}

// ---------------------------------------------------------------------------
// The sets saved at clean exits

#ifdef LAUNCHER_UI_DRIVER
void InstanceContent::lab(const QVariantMap& command)
{
    MinecraftInstance* inst = minecraft();
    auto* model = qobject_cast<ModFolderModel*>(modelFor(QStringLiteral("mod")));
    if (!inst || !model || command.value(QStringLiteral("what")).toString() != QLatin1String("captureGood"))
        return;
    GoodSets::Set set;
    set.when = command.value(QStringLiteral("when")).toDouble();
    set.reason = QStringLiteral("Closed cleanly");
    set.mods = GoodSetRecorder::modsOf(inst);
    if (GoodSets::capture(inst->instanceRoot(), model->dir().absolutePath(), model->indexDir().absolutePath(), set))
        loadGoodSets();
}
#endif

void InstanceContent::loadGoodSets()
{
    MinecraftInstance* inst = minecraft();
    if (!inst)
        return;
    const int generation = ++m_goodGeneration;
    m_goodReading = true;
    const QString root = inst->instanceRoot();
    const QString game = inst->gameRoot();
    QPointer<InstanceContent> self(this);
    (void)QtConcurrent::run([self, root, game, generation] {
        const QList<GoodSets::Set> sets = GoodSets::list(root);
        QHash<QString, QSet<QString>> kept;
        QHash<QString, QSet<QString>> config;
        PlaySetup::Setup now;
        for (const GoodSets::Set& set : sets) {
            kept.insert(set.id, GoodSets::keptFiles(root, set.id));
            config.insert(set.id, PlaySetup::keptFiles(GoodSets::storedConfig(root, set.id)));
            // Nothing to hold them against, nothing to read.
            if (set.setup.known && !now.known)
                PlaySetup::readFiles(game, now, set.setup);
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, sets, kept, config, now, generation] {
                if (!self || generation != self->m_goodGeneration)
                    return;
                self->m_goodReading = false;
                if (sets.isEmpty() && self->m_goodSets.isEmpty())
                    return;
                self->m_goodSets = sets;
                self->m_goodKept = kept;
                self->m_goodConfig = config;
                self->m_setupNow = now;
                emit self->snapshotsChanged();
            },
            Qt::QueuedConnection);
    });
}

namespace {

QVariantMap describeSet(const GoodSets::Set& set)
{
    return QVariantMap{ { "snapshotId", set.id },
                        { "when", set.when },
                        { "reason", set.reason },
                        { "seconds", set.seconds },
                        { "modCount", static_cast<int>(set.mods.size()) },
                        { "enabledCount", set.enabledCount() } };
}

}  // namespace

QVariantList InstanceContent::snapshots() const
{
    QVariantList out;
    for (const GoodSets::Set& set : m_goodSets)
        out.append(describeSet(set));
    return out;
}

std::optional<GoodSets::Set> InstanceContent::goodSetBefore(double when) const
{
    return GoodSets::lastBefore(m_goodSets, when);
}

QVariant InstanceContent::lastGoodBefore(double when) const
{
    const auto set = goodSetBefore(when);
    return set ? QVariant(describeSet(*set)) : jsNull();
}

QList<GoodSets::Step> InstanceContent::stepsTo(const QString& snapshotId) const
{
    const auto found = std::find_if(m_goodSets.begin(), m_goodSets.end(), [&snapshotId](const GoodSets::Set& set) { return set.id == snapshotId; });
    if (found == m_goodSets.end())
        return {};
    QList<GoodSets::Mod> now;
    QSet<QString> pinned;
    for (ContentItem* item : m_all) {
        if (item->kind() != QLatin1String("mod"))
            continue;
        GoodSets::Mod mod;
        mod.file = item->fileName();
        mod.key = GoodSets::keyOf(item->modId(), mod.file);
        mod.name = item->name();
        mod.version = item->version();
        mod.enabled = item->enabled();
        now.append(mod);
        if (item->pinned())
            pinned.insert(mod.key);
    }
    return GoodSets::diff(now, *found, pinned, m_goodKept.value(snapshotId));
}

QVariantList InstanceContent::snapshotDiff(const QVariant& snapshot) const
{
    QVariantList out;
    for (const GoodSets::Step& step : stepsTo(snapshot.toMap().value(QStringLiteral("snapshotId")).toString())) {
        const QString file = QStringLiteral("mod:") + step.file;
        const ::Updates::Told told = ::Updates::tellApart(step.to, step.from, step.name);
        const QString said = step.kind == QLatin1String("version") ? tr("%1 %2 to %3", "a mod, its old version and its new one").arg(step.name, told.from, told.to)
                             : step.kind == QLatin1String("on")    ? tr("%1 off").arg(step.name)
                                                                   : tr("%1 on").arg(step.name);
        out.append(QVariantMap{
            { "key", file }, { "fileId", file }, { "name", step.name }, { "kind", step.kind }, { "from", step.from }, { "to", step.to }, { "back", true }, { "said", said } });
    }
    const QString id = snapshot.toMap().value(QStringLiteral("snapshotId")).toString();
    for (const GoodSets::Set& set : m_goodSets) {
        if (set.id != id)
            continue;
        for (const PlaySetup::Line& line : linesTo(set)) {
            // The other way round from how it changed: this is what going back does.
            const QString said = line.key == QLatin1String("files")                ? line.name
                                 : line.from.isEmpty() || line.to.isEmpty()          ? tr("%1 changed").arg(line.name)
                                 : line.key == QLatin1String("boost") || (line.key == QLatin1String("shaders") && line.to == PlaySetup::Words::tr("off")) ? tr("%1 %2", "a setting and what it is now").arg(line.name, line.to)
                                                                                     : tr("%1 %2 to %3", "a setting, what it was and what it is").arg(line.name, line.from, line.to);
            out.append(QVariantMap{ { "key", line.key }, { "fileId", QString() }, { "name", line.name }, { "kind", QStringLiteral("setting") },
                                    { "from", line.to }, { "to", line.from }, { "files", line.files }, { "back", line.back }, { "said", said } });
        }
    }
    return out;
}

bool InstanceContent::boostNewSince(double when) const
{
    const auto good = goodSetBefore(when);
    MinecraftInstance* inst = minecraft();
    if (!good || !inst || !good->setup.known)
        return false;
    const PlaySetup::Setup now = GoodSetRecorder::setupOf(inst);
    return now.boost && (!good->setup.boost || (!good->setup.portal.isEmpty() && good->setup.portal != now.portal));
}

PlaySetup::Setup InstanceContent::setupNow() const
{
    MinecraftInstance* inst = minecraft();
    if (!inst || !m_setupNow.known)
        return {};
    PlaySetup::Setup now = GoodSetRecorder::setupOf(inst);
    now.drivers = m_setupNow.drivers;
    now.switches = m_setupNow.switches;
    now.files = m_setupNow.files;
    return now;
}

QList<PlaySetup::Line> InstanceContent::linesTo(const GoodSets::Set& then) const
{
    return PlaySetup::since(then.setup, setupNow(), m_goodConfig.value(then.id));
}

int InstanceContent::putBackSetup(const GoodSets::Set& then, const QString& only, QList<std::function<QStringList()>>& undo, QStringList& failed)
{
    MinecraftInstance* inst = minecraft();
    if (!inst || !m_settings)
        return 0;
    const PlaySetup::Setup now = setupNow();
    const PlaySetup::Setup& was = then.setup;
    const QDir game(inst->gameRoot());
    QPointer<InstanceSettings> settings = m_settings;
    QPointer<InstanceComponents> components = qobject_cast<InstanceComponents*>(settings->components());
    const auto writeOptions = [game](const QMap<QString, QString>& values, const QStringList& keys) {
        QStringList bad;
        for (auto it = values.cbegin(); it != values.cend(); ++it) {
            const QString file = it.key().section(QLatin1Char('|'), 0, 0);
            const QString key = it.key().section(QLatin1Char('|'), 1);
            QFile options(game.filePath(file));
            if (!keys.contains(key) || !options.open(QIODevice::ReadOnly))
                continue;
            const QByteArray before = options.readAll();
            options.close();
            const QByteArray after = PlaySetup::withValue(before, key, it.value());
            if (after != before && !KeptFile::save(options.fileName(), after).isEmpty())
                bad.append(file);
        }
        return bad;
    };
    int done = 0;
    for (const PlaySetup::Line& line : linesTo(then)) {
        if (!line.back || (!only.isEmpty() && line.key != only))
            continue;
        if (line.key == QLatin1String("minecraft") || line.key == QLatin1String("loader")) {
            if (!components)
                continue;
            const QString uid = line.key == QLatin1String("loader") ? was.loader : QStringLiteral("net.minecraft");
            const QString before = line.key == QLatin1String("loader") ? now.loaderVersion : now.minecraft;
            components->setVersion(uid, line.key == QLatin1String("loader") ? was.loaderVersion : was.minecraft);
            undo.append([components, uid, before] {
                if (components)
                    components->setVersion(uid, before);
                return QStringList();
            });
        } else if (line.key == QLatin1String("java")) {
            settings->setJavaPath(was.javaPath);
            undo.append([settings, managed = now.javaManaged, path = now.javaPath] {
                if (settings && managed)
                    settings->setJavaManaged(true);
                else if (settings)
                    settings->setJavaPath(path);
                return QStringList();
            });
        } else if (line.key == QLatin1String("memory")) {
            const bool own = settings->own().value(QStringLiteral("memoryMb")).toBool();
            settings->setMemoryMb(was.memory);
            undo.append([settings, own, before = now.memory] {
                if (settings && own)
                    settings->setMemoryMb(before);
                else if (settings)
                    settings->resetOwn({ QStringLiteral("memoryMb") });
                return QStringList();
            });
        } else if (line.key == QLatin1String("args")) {
            const bool own = settings->own().value(QStringLiteral("javaArguments")).toBool();
            const QString before = settings->jvmArgs();
            settings->setJvmArgs(was.args);
            undo.append([settings, own, before] {
                if (settings && own)
                    settings->setJvmArgs(before);
                else if (settings)
                    settings->resetOwn({ QStringLiteral("javaArguments") });
                return QStringList();
            });
        } else if (line.key == QLatin1String("boost")) {
            const bool own = settings->boostOwn();
            settings->setBoost(was.boost);
            undo.append([settings, own, before = now.boost] {
                if (settings && own)
                    settings->setBoost(before);
                else if (settings)
                    settings->resetOwn({ QStringLiteral("boost") });
                return QStringList();
            });
        } else if (line.key == QLatin1String("packs") || line.key == QLatin1String("shaders")) {
            const QStringList keys = line.key == QLatin1String("packs") ? QStringList{ QStringLiteral("resourcePacks") } : QStringList{ QStringLiteral("shaderPack"), QStringLiteral("enableShaders") };
            const QStringList bad = writeOptions(was.switches, keys);
            failed += bad;
            if (!bad.isEmpty())
                continue;
            undo.append([writeOptions, keys, before = now.switches] { return writeOptions(before, keys); });
        } else if (line.key == QLatin1String("files")) {
            const QDir store(GoodSets::storedConfig(inst->instanceRoot(), then.id));
            // What is there now is held on to for undo; a file too big for that is not written over.
            auto before = std::make_shared<QHash<QString, std::optional<QByteArray>>>();
            for (const QString& path : line.files) {
                QFile kept(store.filePath(path));
                if (!kept.open(QIODevice::ReadOnly))
                    continue;
                const QString target = game.filePath(path);
                QFile there(target);
                std::optional<QByteArray> bytes;
                if (there.exists()) {
                    if (QFileInfo(target).isSymLink() || there.size() > 16 * 1024 * 1024 || !there.open(QIODevice::ReadOnly)) {
                        failed.append(path);
                        continue;
                    }
                    bytes = there.readAll();
                    there.close();
                }
                if (!FS::ensureFilePathExists(target) || !KeptFile::save(target, kept.readAll()).isEmpty()) {
                    failed.append(path);
                    continue;
                }
                before->insert(path, bytes);
            }
            if (before->isEmpty())
                continue;
            undo.append([before, game] {
                QStringList bad;
                for (auto it = before->cbegin(); it != before->cend(); ++it) {
                    const QString target = game.filePath(it.key());
                    if (it.value() ? !KeptFile::save(target, *it.value()).isEmpty() : !QFile::remove(target))
                        bad.append(it.key());
                }
                return bad;
            });
        } else {
            continue;
        }
        done++;
    }
    return done;
}

int InstanceContent::restoreSnapshot(const QString& snapshotId, const QString& only)
{
    MinecraftInstance* inst = minecraft();
    auto* model = qobject_cast<ModFolderModel*>(modelFor(QStringLiteral("mod")));
    if (!inst || !model)
        return 0;
    QList<GoodSets::Step> steps = stepsTo(snapshotId);
    if (!only.isEmpty())
        steps.removeIf([&only](const GoodSets::Step& step) { return QStringLiteral("mod:") + step.file != only; });
    const auto found = std::find_if(m_goodSets.begin(), m_goodSets.end(), [&snapshotId](const GoodSets::Set& set) { return set.id == snapshotId; });
    if (found == m_goodSets.end())
        return 0;
    const GoodSets::Set then = *found;
    if ((steps.isEmpty() && linesTo(then).isEmpty()) || refuseWhileRunning())
        return 0;
    const double when = then.when;
    const QString root = inst->instanceRoot();
    QString one = steps.size() == 1 ? steps.first().name : QString();
    for (const PlaySetup::Line& line : linesTo(then)) {
        if (line.key == only)
            one = line.name;
    }

    // A file that was swapped: where the one that left went, and where the one that came back is.
    struct Swap {
        QString nowPath;
        QString inBin;
        QString nowIndex;
        QByteArray nowIndexBytes;
        QString thenPath;
        QString thenIndex;
    };
    QList<Swap> swaps;
    QStringList on;
    QStringList off;
    QList<::Updates::WentOut> out;
    int failed = 0;
    for (const GoodSets::Step& step : steps) {
        ContentItem* item = m_byKey.value(QStringLiteral("mod:") + step.file);
        if (!item)
            continue;
        if (step.kind != QLatin1String("version")) {
            (step.kind == QLatin1String("on") ? on : off).append(item->fileId());
            continue;
        }
        const ::Updates::WentOut gone = leaving(item);
        Swap swap;
        swap.nowPath = item->filePath();
        if (Resource::Ptr resource = model->find(item->enabled() ? item->resourceId() : item->resourceId() + QStringLiteral(".disabled"))) {
            swap.nowIndex = indexFileOf(*resource, model->indexDir());
            QFile index(swap.nowIndex);
            if (!swap.nowIndex.isEmpty() && index.open(QIODevice::ReadOnly))
                swap.nowIndexBytes = index.readAll();
        }
        swap.thenPath = model->dir().absoluteFilePath(step.thenEnabled ? step.thenFile : step.thenFile + QStringLiteral(".disabled"));
        if (!Bin::toBin(swap.nowPath, &swap.inBin) || swap.inBin.isEmpty()) {
            failed++;
            continue;
        }
        if (!GoodSets::deploy(GoodSets::storedFile(root, snapshotId, step.thenFile), swap.thenPath)) {
            moveBack(swap.inBin, swap.nowPath);
            failed++;
            continue;
        }
        if (!swap.nowIndex.isEmpty())
            QFile::remove(swap.nowIndex);
        if (!step.thenIndex.isEmpty()) {
            swap.thenIndex = model->indexDir().absoluteFilePath(step.thenIndex);
            FS::ensureFilePathExists(swap.thenIndex);
            QFile::remove(swap.thenIndex);
            QFile::copy(GoodSets::storedIndex(root, snapshotId, step.thenIndex), swap.thenIndex);
        }
        swaps.append(swap);
        out.append(gone);
    }
    const QStringList stuck = switchFiles(on, true) + switchFiles(off, false);
    for (QStringList* keys : { &on, &off })
        keys->removeIf([&stuck](const QString& key) { return stuck.contains(key); });
    failed += static_cast<int>(stuck.size());
    QList<std::function<QStringList()>> undoSetup;
    QStringList stuckSetup;
    const int doneSetup = putBackSetup(then, only, undoSetup, stuckSetup);
    failed += static_cast<int>(stuckSetup.size());
    const int done = static_cast<int>(swaps.size() + on.size() + off.size()) + doneSetup;
    if (failed > 0)
        say(QStringLiteral("warning"), tr("%Ln files could not be put back", "", failed), (OnWindows ? tr("They are in use, or the recycle bin is not available.") : tr("They are in use, or the trash is not available.")));
    if (done == 0)
        return 0;
    if (!swaps.isEmpty())
        model->update();
    if (done > doneSetup) {
        m_activeLoadout.clear();
        refreshLoadouts();
    }
    if (doneSetup > 0)
        loadGoodSets();
    if (UpdatesBackend* updates = UpdatesBackend::active(); updates && m_item)
        updates->wentBack(m_item->instanceId(), out);

    record(only.isEmpty() ? tr("Went back to mods that worked") : tr("Put %1 back").arg(one),
           tr("%1, %Ln changes", "", done).arg(DateText::say(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(when)), DateText::Style::Time)),
           [this, left = std::make_shared<QList<Swap>>(swaps), on, off, undoSetup] {
               QStringList failed;
               for (qsizetype i = undoSetup.size() - 1; i >= 0; i--)
                   failed += undoSetup.at(i)();
               if (!undoSetup.isEmpty())
                   loadGoodSets();
               for (qsizetype i = left->size() - 1; i >= 0; i--) {
                   const Swap& swap = left->at(i);
                   // The one that is there now steps aside, and goes only once the other is back. Switched on or off since,
                   // it has another name.
                   QString there = swap.thenPath;
                   if (!QFileInfo::exists(there))
                       there = there.endsWith(QLatin1String(".disabled")) ? there.chopped(9) : there + QStringLiteral(".disabled");
                   const QString aside = swap.thenPath + QStringLiteral(".going");
                   const bool present = QFileInfo::exists(there);
                   if ((present && !QFile::rename(there, aside)) || !moveBack(swap.inBin, swap.nowPath)) {
                       QFile::rename(aside, there);
                       failed.prepend(QFileInfo(swap.nowPath).fileName());
                       continue;
                   }
                   QFile::remove(aside);
                   if (!swap.thenIndex.isEmpty())
                       QFile::remove(swap.thenIndex);
                   if (!swap.nowIndex.isEmpty() && !swap.nowIndexBytes.isEmpty()) {
                       if (const QString why = KeptFile::save(swap.nowIndex, swap.nowIndexBytes); !why.isEmpty())
                           qWarning() << swap.nowIndex << "could not be put back:" << why;
                   }
                   left->removeAt(i);
               }
               failed += namesOf(switchFiles(on, false) + switchFiles(off, true));
               for (ResourceFolderModel* each : models())
                   each->update();
               return failed;
           });
    return done;
}

// ---------------------------------------------------------------------------

InstanceContentView::InstanceContentView(QObject* parent) : QAbstractListModel(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(0);
    connect(&m_timer, &QTimer::timeout, this, &InstanceContentView::rebuild);
}

QVariant InstanceContentView::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    if (role == SectionRole)
        return index.row() < m_heads.size() ? m_heads.at(index.row()) : QString();
    if (role != ItemRole)
        return {};
    return QVariant::fromValue(static_cast<QObject*>(m_rows.at(index.row())));
}

QHash<int, QByteArray> InstanceContentView::roleNames() const
{
    // `modelData` is what the delegates already ask for.
    return { { ItemRole, "modelData" }, { SectionRole, "section" } };
}

QObject* InstanceContentView::itemAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row) : nullptr;
}

int InstanceContentView::rowOf(QObject* item) const
{
    return static_cast<int>(m_rows.indexOf(qobject_cast<ContentItem*>(item)));
}

QObject* InstanceContentView::source() const
{
    return m_source;
}

void InstanceContentView::setSource(QObject* source)
{
    auto* content = qobject_cast<InstanceContent*>(source);
    if (content == m_source)
        return;
    if (m_source)
        disconnect(m_source, nullptr, this, nullptr);
    m_source = content;
    if (m_source) {
        // At once, not on the next turn: rows that were deleted must not be asked for in between.
        connect(m_source, &InstanceContent::changed, this, &InstanceContentView::rebuild);
        // Names are read from the files a moment after the rows appear; the order is made again when that is done.
        connect(m_source, &InstanceContent::loadingChanged, this, &InstanceContentView::schedule);
        connect(m_source, &InstanceContent::settled, this, &InstanceContentView::schedule);
        connect(m_source, &InstanceContent::enabledCountChanged, this, &InstanceContentView::recount);
        connect(m_source, &InstanceContent::updateCountChanged, this, &InstanceContentView::recount);
        connect(m_source, &InstanceContent::countsChanged, this, &InstanceContentView::recount);
        connect(m_source, &InstanceContent::troubleCountChanged, this, &InstanceContentView::recount);
    }
    emit sourceChanged();
    schedule();
}

void InstanceContentView::setKind(const QString& kind)
{
    if (m_kind == kind)
        return;
    m_kind = kind;
    emit kindChanged();
    schedule();
}

void InstanceContentView::setFilter(const QString& filter)
{
    if (m_query.filter == filter)
        return;
    m_query.filter = filter;
    emit filterChanged();
    schedule();
}

void InstanceContentView::setSearch(const QString& search)
{
    if (m_query.search == search)
        return;
    m_query.search = search;
    emit searchChanged();
    schedule();
}

void InstanceContentView::setSort(const QString& sort)
{
    if (m_query.sort == sort)
        return;
    m_query.sort = sort;
    emit sortChanged();
    schedule();
}

void InstanceContentView::setGroupBy(const QString& groupBy)
{
    if (m_query.groupBy == groupBy)
        return;
    m_query.groupBy = groupBy;
    emit groupByChanged();
    schedule();
}

void InstanceContentView::schedule()
{
    // Several inputs often change in one turn (the kind and the filter); build once.
    m_timer.start();
}

// Names the way people sort them: case does not matter and "Mod 2" comes before "Mod 10".
// Done here, not by QCollator: its sort keys do not follow digits as numbers on every platform.
int InstanceContentView::naturalCompare(const QString& a, const QString& b)
{
    qsizetype i = 0;
    qsizetype j = 0;
    while (i < a.size() && j < b.size()) {
        const QChar x = a.at(i);
        const QChar y = b.at(j);
        if (x.isDigit() && y.isDigit()) {
            qsizetype endA = i;
            qsizetype endB = j;
            while (endA < a.size() && a.at(endA).isDigit())
                endA++;
            while (endB < b.size() && b.at(endB).isDigit())
                endB++;
            // Without the zeros in front, a longer number is a bigger one.
            qsizetype startA = i;
            qsizetype startB = j;
            while (startA < endA - 1 && a.at(startA) == QLatin1Char('0'))
                startA++;
            while (startB < endB - 1 && b.at(startB) == QLatin1Char('0'))
                startB++;
            const qsizetype lengthA = endA - startA;
            const qsizetype lengthB = endB - startB;
            if (lengthA != lengthB)
                return lengthA < lengthB ? -1 : 1;
            const int same = QStringView(a).mid(startA, lengthA).compare(QStringView(b).mid(startB, lengthB));
            if (same != 0)
                return same < 0 ? -1 : 1;
            i = endA;
            j = endB;
        } else {
            const QChar foldedX = x.toCaseFolded();
            const QChar foldedY = y.toCaseFolded();
            if (foldedX != foldedY)
                return foldedX < foldedY ? -1 : 1;
            i++;
            j++;
        }
    }
    const qsizetype restA = a.size() - i;
    const qsizetype restB = b.size() - j;
    return restA == restB ? 0 : (restA < restB ? -1 : 1);
}

QString InstanceContentView::sectionOf(const Entry& entry, const QString& groupBy)
{
    if (groupBy == QLatin1String("origin"))
        return entry.origin == QLatin1String("pack") ? QStringLiteral("pack") : QStringLiteral("added");
    if (groupBy == QLatin1String("source"))
        return entry.source.isEmpty() ? QStringLiteral("local") : entry.source;
    if (groupBy == QLatin1String("enabled"))
        return entry.enabled ? QStringLiteral("on") : QStringLiteral("off");
    if (groupBy == QLatin1String("group"))
        return entry.group;
    return {};
}

int InstanceContentView::sectionRank(const QString& groupBy, const QString& section)
{
    if (groupBy == QLatin1String("origin"))
        return section == QLatin1String("added") ? 0 : 1;  // what the person added themselves is the short, interesting part
    if (groupBy == QLatin1String("source"))
        return section == QLatin1String("modrinth") ? 0 : section == QLatin1String("curseforge") ? 1 : 2;
    if (groupBy == QLatin1String("enabled"))
        return section == QLatin1String("on") ? 0 : 1;
    // Tags go by name; files without one come last.
    if (groupBy == QLatin1String("group"))
        return section.isEmpty() ? 1 : 0;
    return 0;
}

InstanceContentView::Result InstanceContentView::arrange(const QList<Entry>& entries, const Query& query)
{
    Result result;
    const QStringList words = query.search.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);

    const bool byAuthor = query.sort == QLatin1String("author");
    const bool byGroup = query.sort == QLatin1String("group");
    const bool byAdded = query.sort == QLatin1String("added");
    const bool byUpdated = query.sort == QLatin1String("updated");
    const bool bySize = query.sort == QLatin1String("size");
    const bool bySource = query.sort == QLatin1String("source");
    const bool byOrigin = query.sort == QLatin1String("origin");
    const bool byEnabled = query.sort == QLatin1String("enabled");
    const bool byOrder = query.sort == QLatin1String("order");
    const bool grouped = !query.groupBy.isEmpty();

    for (int i = 0; i < entries.size(); i++) {
        const Entry& entry = entries.at(i);
        result.all++;
        if (entry.enabled)
            result.enabled++;
        else
            result.disabled++;
        if (entry.hasUpdate)
            result.updates++;
        if (entry.trouble)
            result.trouble++;
        if ((query.filter == QLatin1String("enabled") && !entry.enabled) || (query.filter == QLatin1String("disabled") && entry.enabled) ||
            (query.filter == QLatin1String("updates") && !entry.hasUpdate) || (query.filter == QLatin1String("trouble") && !entry.trouble))
            continue;
        if (!words.isEmpty()) {
            const QString hay = (entry.name + QLatin1Char(' ') + entry.author + QLatin1Char(' ') + entry.fileName + QLatin1Char(' ') + entry.group +
                                 QLatin1Char(' ') + entry.description + QLatin1Char(' ') + entry.source)
                                    .toLower();
            bool all = true;
            for (const QString& word : words) {
                if (!hay.contains(word)) {
                    all = false;
                    break;
                }
            }
            if (!all)
                continue;
        }
        result.order.append(i);
    }

    QList<QString> heads;
    if (grouped) {
        heads.reserve(entries.size());
        for (const Entry& entry : entries)
            heads.append(sectionOf(entry, query.groupBy));
    }

    std::stable_sort(result.order.begin(), result.order.end(), [&](int x, int y) {
        const Entry& a = entries.at(x);
        const Entry& b = entries.at(y);
        if (grouped && heads.at(x) != heads.at(y)) {
            const int rankA = sectionRank(query.groupBy, heads.at(x));
            const int rankB = sectionRank(query.groupBy, heads.at(y));
            if (rankA != rankB)
                return rankA < rankB;
            return naturalCompare(heads.at(x), heads.at(y)) < 0;
        }
        if (byAuthor || byGroup || bySource || byOrigin) {
            const QString& textA = byAuthor ? a.author : byGroup ? a.group : bySource ? a.source : a.origin;
            const QString& textB = byAuthor ? b.author : byGroup ? b.group : bySource ? b.source : b.origin;
            // Files with nothing to show go last.
            if (textA.isEmpty() != textB.isEmpty())
                return textB.isEmpty();
            const int c = naturalCompare(textA, textB);
            if (c != 0)
                return c < 0;
        } else if (byAdded && a.added != b.added) {
            return a.added > b.added;  // newest first
        } else if (byUpdated && a.updated != b.updated) {
            return a.updated > b.updated;  // most recently updated first; never updated last
        } else if (bySize && a.size != b.size) {
            return a.size > b.size;  // biggest first
        } else if (byEnabled && a.enabled != b.enabled) {
            return a.enabled;
        } else if (byOrder && a.order != b.order) {
            // The way the game lists them: the pack that wins on top, the ones it has not selected below.
            if ((a.order < 0) != (b.order < 0))
                return b.order < 0;
            return a.order > b.order;
        }
        return naturalCompare(a.name, b.name) < 0;
    });

    if (grouped) {
        result.heads.reserve(result.order.size());
        for (int index : std::as_const(result.order)) {
            const QString& head = heads.at(index);
            result.heads.append(head);
            if (result.sections.isEmpty() || result.sections.last().first != head)
                result.sections.append({ head, 1 });
            else
                result.sections.last().second++;
        }
    }
    return result;
}
void InstanceContentView::rebuild()
{
    QList<ContentItem*> items;
    QList<Entry> entries;
    if (m_source) {
        for (ContentItem* item : m_source->all()) {
            if (item->kind() != m_kind)
                continue;
            items.append(item);
            const QString state = item->state();
            entries.append({ item->name(), item->author(), item->fileName(), item->group(), item->size(), item->added(), item->enabled(), item->hasUpdate(),
                             item->description(), item->source(), item->origin(), state != QLatin1String("on") && state != QLatin1String("off"),
                             item->lastUpdated(), item->order() });
        }
    }
    bool fromPack = false;
    bool added = false;
    for (const Entry& entry : std::as_const(entries)) {
        fromPack = fromPack || entry.origin == QLatin1String("pack");
        added = added || entry.origin == QLatin1String("added");
    }
    if ((fromPack && added) != m_originVaries) {
        m_originVaries = fromPack && added;
        emit originVariesChanged();
    }
    const Result result = arrange(entries, m_query);
    QList<ContentItem*> wanted;
    wanted.reserve(result.order.size());
    for (int index : result.order)
        wanted.append(items.at(index));
    const QVariantMap counts{ { "all", result.all }, { "enabled", result.enabled }, { "disabled", result.disabled }, { "updates", result.updates }, { "trouble", result.trouble } };
    if (counts != m_counts) {
        m_counts = counts;
        emit filterCountsChanged();
    }
    QVariantList sections;
    for (const auto& section : result.sections)
        sections.append(QVariantMap{ { "key", section.first }, { "count", section.second } });
    if (sections != m_sections) {
        m_sections = sections;
        emit sectionsChanged();
    }
    if (wanted == m_rows) {
        // The same rows in the same places, under other headings.
        if (result.heads != m_heads) {
            m_heads = result.heads;
            if (!m_rows.isEmpty())
                emit dataChanged(index(0), index(static_cast<int>(m_rows.size()) - 1), { SectionRole });
        }
        return;
    }
    // While rows come and go one run at a time the headings are looked up by row, so they are settled first
    // for the rows that stay and filled in for the rest at the end.
    m_heads.clear();

    const int before = static_cast<int>(m_rows.size());
    auto key = [](ContentItem* item) { return reinterpret_cast<quintptr>(item); };
    QList<quintptr> shownKeys;
    QList<quintptr> wantedKeys;
    shownKeys.reserve(m_rows.size());
    wantedKeys.reserve(wanted.size());
    for (ContentItem* item : std::as_const(m_rows))
        shownKeys.append(key(item));
    for (ContentItem* item : std::as_const(wanted))
        wantedKeys.append(key(item));
    const Plan steps = plan(shownKeys, wantedKeys);

    // Rows that go, from the back, a run at a time.
    for (int i = 0; i < steps.removals.size();) {
        const int last = steps.removals.at(i);
        int first = last;
        i++;
        while (i < steps.removals.size() && steps.removals.at(i) == first - 1) {
            first--;
            i++;
        }
        beginRemoveRows({}, first, last);
        m_rows.remove(first, last - first + 1);
        endRemoveRows();
    }
    // Rows that stay, in their new order: one change of layout, so their delegates survive.
    if (!steps.kept.isEmpty()) {
        QList<ContentItem*> ordered;
        ordered.reserve(steps.kept.size());
        for (int position : steps.kept)
            ordered.append(m_rows.at(position));
        if (ordered != m_rows) {
            emit layoutAboutToBeChanged();
            const QModelIndexList from = persistentIndexList();
            QList<QModelIndex> to;
            to.reserve(from.size());
            QHash<ContentItem*, int> where;
            for (int row = 0; row < ordered.size(); row++)
                where.insert(ordered.at(row), row);
            for (const QModelIndex& index : from)
                to.append(createIndex(where.value(m_rows.at(index.row()), 0), 0));
            m_rows = ordered;
            changePersistentIndexList(from, to);
            emit layoutChanged();
        }
    }
    // Rows that are new, front to back, a run at a time.
    for (int i = 0; i < steps.inserts.size();) {
        const int first = steps.inserts.at(i);
        int last = first;
        i++;
        while (i < steps.inserts.size() && steps.inserts.at(i) == last + 1) {
            last++;
            i++;
        }
        beginInsertRows({}, first, last);
        for (int at = first; at <= last; at++)
            m_rows.insert(at, wanted.at(at));
        endInsertRows();
    }
    m_heads = result.heads;
    if (!m_heads.isEmpty() && !m_rows.isEmpty())
        emit dataChanged(index(0), index(static_cast<int>(m_rows.size()) - 1), { SectionRole });
    if (static_cast<int>(m_rows.size()) != before)
        emit countChanged();
    emit arranged();
}

InstanceContentView::Plan InstanceContentView::plan(const QList<quintptr>& shown, const QList<quintptr>& wanted)
{
    Plan out;
    QHash<quintptr, int> place;
    place.reserve(wanted.size());
    for (int i = 0; i < wanted.size(); i++)
        place.insert(wanted.at(i), i);

    for (int i = static_cast<int>(shown.size()) - 1; i >= 0; i--) {
        if (!place.contains(shown.at(i)))
            out.removals.append(i);
    }
    QList<quintptr> left;
    for (quintptr key : shown) {
        if (place.contains(key))
            left.append(key);
    }
    // Positions in the list as it stands after the removals, in the order the wanted rows have them.
    QHash<quintptr, int> leftAt;
    for (int i = 0; i < left.size(); i++)
        leftAt.insert(left.at(i), i);
    for (quintptr key : wanted) {
        if (leftAt.contains(key))
            out.kept.append(leftAt.value(key));
    }
    for (int i = 0; i < wanted.size(); i++) {
        if (!leftAt.contains(wanted.at(i)))
            out.inserts.append(i);
    }
    return out;
}

// Toggling a file moves the counts but leaves the rows where they are, so nothing jumps under the pointer.
void InstanceContentView::recount()
{
    if (!m_source)
        return;
    int all = 0;
    int enabled = 0;
    int updates = 0;
    int trouble = 0;
    for (ContentItem* item : m_source->all()) {
        if (item->kind() != m_kind)
            continue;
        all++;
        if (item->enabled())
            enabled++;
        if (item->hasUpdate())
            updates++;
        const QString state = item->state();
        if (state != QLatin1String("on") && state != QLatin1String("off"))
            trouble++;
    }
    const QVariantMap counts{ { "all", all }, { "enabled", enabled }, { "disabled", all - enabled }, { "updates", updates }, { "trouble", trouble } };
    if (counts != m_counts) {
        m_counts = counts;
        emit filterCountsChanged();
    }
}

}  // namespace Portal
