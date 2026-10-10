// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceContent.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QtConcurrentRun>

#include <algorithm>
#include <optional>

#include "Application.h"
#include "BaseInstance.h"
#include "ContentImageProvider.h"
#include "DesktopServices.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverParse.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "ShellNotice.h"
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
#include "modplatform/flame/FlameCheckUpdate.h"
#include "modplatform/modrinth/ModrinthCheckUpdate.h"
#include "tasks/ConcurrentTask.h"
#include "tasks/SequentialTask.h"

namespace Portal {

// Everything one check for updates found, kept until the updates are installed.
struct UpdatePlan {
    // Searched with these, which the check task keeps references to.
    QList<Resource*> modrinth;
    QList<Resource*> flame;
    std::vector<Version> versions;
    // file name (without .disabled) -> what installs the newer version
    QHash<QString, std::shared_ptr<CheckUpdateTask::Update>> found;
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

QString nameOfLoader(unsigned flags)
{
    using namespace ModPlatform;
    QStringList names;
    auto add = [&](ModLoaderType type, const char* name) {
        if (flags & static_cast<unsigned>(type))
            names.append(QString::fromLatin1(name));
    };
    add(NeoForge, "NeoForge");
    add(Forge, "Forge");
    add(Fabric, "Fabric");
    add(Quilt, "Quilt");
    add(LiteLoader, "LiteLoader");
    add(Babric, "Babric");
    add(LegacyFabric, "Legacy Fabric");
    add(Ornithe, "Ornithe");
    add(Rift, "Rift");
    return names.join(QLatin1String(" or "));
}

// The packwiz file that holds what the launcher knows about one resource.
QString indexFileOf(const Resource& resource, const QDir& indexDir)
{
    const QString slug = resource.metadata() ? resource.metadata()->slug : resource.name();
    if (slug.isEmpty())
        return {};
    const QString expected = slug + QStringLiteral(".pw.toml");
    if (indexDir.exists(expected))
        return indexDir.absoluteFilePath(expected);
    for (const QString& name : indexDir.entryList(QDir::Files)) {
        if (QString::compare(name, expected, Qt::CaseInsensitive) == 0)
            return indexDir.absoluteFilePath(name);
    }
    return {};
}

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
    detach();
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
    m_plan.reset();
    m_updated = false;
    m_loading = true;
    // The views drop their rows first; only then are the old ones deleted.
    emit changed();
    qDeleteAll(old);
    m_everything = true;
    m_dirty.clear();
    m_namesMoved = false;
    emit instanceChanged();
    emit itemsChanged();
    emit loadingChanged();
    attach();
    recount();
}

void InstanceContent::detach()
{
    for (const auto& link : std::as_const(m_links))
        disconnect(link);
    m_links.clear();
    m_syncTimer.stop();
    m_loadTimer.stop();
    if (m_item) {
        for (ResourceFolderModel* model : models())
            model->stopWatching();
    }
}

void InstanceContent::attach()
{
    if (!m_item || !minecraft())
        return;
    m_links << connect(m_item, &InstanceItem::detailsChanged, this, [this] {
        m_everything = true;
        scheduleSync();
    });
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
    m_loadTimer.start();
    scheduleSync();
    refreshHistory();
    refreshLoadouts();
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
    emit loadingChanged();
}

// Compares the folder models with the rows already made and brings the rows up to date.
void InstanceContent::sync()
{
    MinecraftInstance* inst = minecraft();
    if (!inst)
        return;

    // What the library already knows about the instance; the launcher's component list may not be loaded yet.
    const unsigned active = supportedLoaders(m_item->loader(), m_item->mcVersion());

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
        for (ContentItem* item : std::as_const(m_all)) {
            if (seen.contains(item->fileId())) {
                kept.append(item);
            } else {
                m_byKey.remove(item->fileId());
                item->deleteLater();
                structural = true;
            }
        }
        m_all = kept;
    }

    if (structural) {
        QVariantList list;
        list.reserve(m_all.size());
        for (ContentItem* item : std::as_const(m_all))
            list.append(QVariant::fromValue(static_cast<QObject*>(item)));
        m_itemsVariant = list;
        emit itemsChanged();
    }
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
}

ContentItem::Data InstanceContent::read(const QString& kind, int row, ResourceFolderModel* model, const QString&, unsigned supported) const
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
    d.version = resource.version();
    d.homepage = resource.homepage();
    d.author = m_packAuthors.value(d.filePath);

    QStringList issues;
    // The game version the files say they were made for, against the instance's own.
    const QString game = m_item ? m_item->mcVersion() : QString();
    if (resource.metadata() && !game.isEmpty() && !resource.metadata()->mcVersions.isEmpty() && !resource.metadata()->mcVersions.contains(game) &&
        kind != QLatin1String("datapack"))
        issues.append(tr("Not listed as compatible with Minecraft %1.").arg(game));
    if (kind == QLatin1String("mod")) {
        const auto& mod = static_cast<const Mod&>(resource);
        d.author = mod.authors().join(QLatin1String(", "));
        d.modId = mod.mod_id();
        if (d.homepage.isEmpty())
            d.homepage = mod.homepage();
        d.iconEntry = mod.iconPath();
        d.group = static_cast<ModFolderModel*>(model)->groupOf(row);
        if (resource.metadata()) {
            const QString wrong = loaderMismatch(static_cast<unsigned>(resource.metadata()->loaders.toInt()), supported);
            if (!wrong.isEmpty())
                issues.append(wrong);
        }
    } else if (kind == QLatin1String("resourcepack") || kind == QLatin1String("datapack")) {
        d.iconEntry = QStringLiteral("pack.png");
    }
    if (!d.iconEntry.isEmpty() && m_icons.value(iconKey(d.filePath, d.iconEntry), false))
        d.icon = ContentImageProvider::entryUrl(d.filePath, d.iconEntry);
    if (d.icon.isEmpty())
        d.icon = m_remoteIcons.value(d.filePath);
    d.issue = issues.join(QLatin1Char(' '));

    if (const auto* found = m_plan ? &m_plan->found : nullptr; found && found->contains(d.fileName))
        d.updateVersion = found->value(d.fileName)->newVersion;
    const auto before = m_before.value(d.fileName);
    d.previousVersion = before.first;
    d.lastUpdated = before.second;
    return d;
}

unsigned InstanceContent::supportedLoaders(const QString& loader, const QString& game)
{
    using namespace ModPlatform;
    auto bit = [](ModLoaderType type) { return static_cast<unsigned>(type); };
    if (loader == QLatin1String("NeoForge"))
        return bit(NeoForge) | (game == QLatin1String("1.20.1") ? bit(Forge) : 0u);
    if (loader == QLatin1String("Forge"))
        return bit(Forge);
    if (loader == QLatin1String("Fabric"))
        return bit(Fabric);
    // Quilt loads Fabric mods.
    if (loader == QLatin1String("Quilt"))
        return bit(Quilt) | bit(Fabric);
    return 0;
}

QString InstanceContent::loaderMismatch(unsigned loaderFlags, unsigned instanceFlags)
{
    // A file that does not say which loader it is for, or an instance without one, is never wrong.
    if (loaderFlags == 0 || instanceFlags == 0 || (loaderFlags & instanceFlags))
        return {};
    return tr("Built for %1, this instance runs %2.").arg(nameOfLoader(loaderFlags), nameOfLoader(instanceFlags));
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
                there = zip.goToFile(want.entry) != nullptr;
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
                    ? Discovery::modrinthBase() + QStringLiteral("/project/") + meta->project_id.toString()
                    : Discovery::curseforgeBase() + QStringLiteral("/mods/") + meta->project_id.toString();
                known[endpoint].append(path);
            } else if (item->kind() == QLatin1String("mod") && resource.fileinfo().isFile()) {
                unknown.append(path);
            }
        }
    }
    QPointer<InstanceContent> self(this);
    const auto lookup = [self](const QString& endpoint, const QStringList& paths) {
        Discovery::fetch(self, QUrl(endpoint), [self, paths](const Discovery::Reply& reply) {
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
                if (meta->provider == ModPlatform::ResourceProvider::FLAME && meta->project_id.toInt() > 0)
                    indexedProjects.insert(item->filePath(), meta->project_id.toString());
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
                auto file = zip.goToFile(entry);
                return file ? file->readAll() : QByteArray();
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
                mod.parse([&](MMCZip::ArchiveReader::File* file) {
                    if (!file->filename().endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)) {
                        file->skip();
                        return true;
                    }
                    const QString hash = QString::fromLatin1(QCryptographicHash::hash(file->readAll(), QCryptographicHash::Sha1).toHex());
                    if (hashes.contains(hash)) {
                        authors.insert(hashes.value(hash), it.value());
                        hashes.remove(hash);
                    }
                    return true;
                });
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
                Discovery::fetch(self, QUrl(Discovery::curseforgeBase() + QStringLiteral("/mods/") + it.value()),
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
                        Discovery::fetch(self, QUrl(Discovery::modrinthBase() + QStringLiteral("/project/") + it.key() + QStringLiteral("/members")),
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

void InstanceContent::recount()
{
    QVariantMap counts{ { "mod", 0 }, { "resourcepack", 0 }, { "shaderpack", 0 }, { "datapack", 0 } };
    int enabled = 0;
    int updates = 0;
    QSet<QString> tags;
    for (ContentItem* item : std::as_const(m_all)) {
        counts[item->kind()] = counts.value(item->kind()).toInt() + 1;
        if (item->kind() == QLatin1String("mod") && item->enabled())
            enabled++;
        if (item->hasUpdate())
            updates++;
        if (!item->group().isEmpty())
            tags.insert(item->group());
    }
    if (counts != m_counts) {
        m_counts = counts;
        emit countsChanged();
    }
    if (enabled != m_enabledCount) {
        m_enabledCount = enabled;
        emit enabledCountChanged();
    }
    if (updates != m_updateCount) {
        m_updateCount = updates;
        emit updateCountChanged();
        if (m_item)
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

    // Shared by the action and its undo.
    auto apply = [this](const QStringList& which, bool enable) {
        QHash<QString, QModelIndexList> byKind;
        QHash<QString, QHash<QString, int>> rows;
        for (const QString& key : which) {
            ContentItem* item = m_byKey.value(key);
            if (!item)
                continue;
            ResourceFolderModel* model = modelFor(item->kind());
            if (!model)
                continue;
            if (!rows.contains(item->kind()))
                rows.insert(item->kind(), rowsOf(model));
            const int row = rows[item->kind()].value(item->resourceId(), -1);
            if (row < 0)
                continue;
            byKind[item->kind()].append(model->index(row, 0));
            item->setEnabledNow(enable);
        }
        for (auto it = byKind.begin(); it != byKind.end(); ++it) {
            // The base class on purpose: the mod model's own version asks questions in a dialog.
            modelFor(it.key())->ResourceFolderModel::setResourceEnabled(it.value(), enable ? EnableAction::ENABLE : EnableAction::DISABLE);
        }
        scheduleSync();
    };
    apply(keys, on);
    record(on ? tr("Enabled %1").arg(describe(todo)) : tr("Disabled %1").arg(describe(todo)), QString(), [apply, keys, on] { apply(keys, !on); });
    m_activeLoadout.clear();
    recount();
    refreshLoadouts();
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
        if (!FS::trash(entry.original, &entry.inBin) || entry.inBin.isEmpty()) {
            say(QStringLiteral("error"), tr("Could not remove %1").arg(item->name()), tr("The file is in use or the recycle bin is not available."));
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
    record(tr("Removed %1").arg(names.size() == 1 ? names.first() : tr("%1 files").arg(names.size())), detail, [this, done] {
        for (const Trashed& entry : done) {
            moveBack(entry.inBin, entry.original);
            if (!entry.indexFile.isEmpty() && !entry.indexBytes.isEmpty()) {
                FS::ensureFilePathExists(entry.indexFile);
                QFile index(entry.indexFile);
                if (index.open(QIODevice::WriteOnly))
                    index.write(entry.indexBytes);
            }
        }
        m_gone.clear();
        for (ResourceFolderModel* model : models())
            model->update();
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

    auto apply = [this](const QStringList& on, const QStringList& off) {
        QModelIndexList enable;
        QModelIndexList disable;
        auto* mods = qobject_cast<ModFolderModel*>(modelFor(QStringLiteral("mod")));
        if (!mods)
            return;
        const QHash<QString, int> rows = rowsOf(mods);
        auto collect = [&](const QStringList& keys, QModelIndexList& into, bool value) {
            for (const QString& key : keys) {
                ContentItem* item = m_byKey.value(key);
                if (!item)
                    continue;
                const int row = rows.value(item->resourceId(), -1);
                if (row >= 0) {
                    into.append(mods->index(row, 0));
                    item->setEnabledNow(value);
                }
            }
        };
        collect(on, enable, true);
        collect(off, disable, false);
        mods->ResourceFolderModel::setResourceEnabled(enable, EnableAction::ENABLE);
        mods->ResourceFolderModel::setResourceEnabled(disable, EnableAction::DISABLE);
        scheduleSync();
    };
    apply(turnOn, turnOff);
    record(tr("Switched to %1").arg(loadoutId), tr("%1 mods changed").arg(turnOn.size() + turnOff.size()), [apply, turnOn, turnOff] { apply(turnOff, turnOn); });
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
    loadouts.save();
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

void InstanceContent::record(const QString& title, const QString& detail, std::function<void()> undo)
{
    Change change;
    change.id = QStringLiteral("c%1").arg(100 + ++m_serial);
    change.when = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    change.title = title;
    change.detail = detail;
    change.undo = std::move(undo);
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

void InstanceContent::undo(const QString& changeId)
{
    auto take = [&changeId](QList<Change>& list) -> std::optional<Change> {
        for (int i = 0; i < list.size(); i++) {
            if (list.at(i).id == changeId) {
                Change change = list.takeAt(i);
                return change;
            }
        }
        return std::nullopt;
    };
    std::optional<Change> change = take(m_history);
    if (!change)
        change = take(m_snapshotHistory);
    if (!change)
        return;
    if (change->undo)
        change->undo();
    scheduleSync();
    emit historyChanged();
    say(QStringLiteral("success"), tr("Undone: %1").arg(change->title));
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
            if (!model || !backup)
                return;
            QStringList summary;
            if (backup->revert(model, summary))
                backup->remove();
            refreshHistory();
        };
        m_snapshotHistory.append(change);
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
            undo(change.id);
            return true;
        }
    }
    return false;
}

void InstanceContent::check()
{
    MinecraftInstance* inst = minecraft();
    auto* model = qobject_cast<ModFolderModel*>(modelFor(QStringLiteral("mod")));
    if (!inst || !model || m_checking || m_updating)
        return;
    if (APPLICATION->settings()->get("ModMetadataDisabled").toBool()) {
        say(QStringLiteral("warning"), tr("Updates are off"), tr("Mod metadata is switched off in the launcher settings."));
        return;
    }

    auto plan = std::make_unique<UpdatePlan>();
    int untracked = 0;
    for (Resource* resource : model->allResources()) {
        if (!resource->metadata() || resource->status() == ResourceStatus::NoMetadata) {
            untracked++;
            continue;
        }
        if (resource->metadata()->provider == ModPlatform::ResourceProvider::MODRINTH)
            plan->modrinth.append(resource);
        else
            plan->flame.append(resource);
    }
    if (plan->modrinth.isEmpty() && plan->flame.isEmpty()) {
        say(QStringLiteral("info"), tr("Nothing to check"), tr("None of these mods came from Modrinth or CurseForge, so there is no one to ask."));
        return;
    }
    // The library does not open an instance's component list; the classic window does when it opens one.
    PackProfile* profile = inst->getPackProfile();
    ComponentPtr game = profile->getComponent(QStringLiteral("net.minecraft"));
    if (!game) {
        profile->reload(Net::Mode::Offline);
        game = profile->getComponent(QStringLiteral("net.minecraft"));
    }
    const QString gameVersion = game ? game->getVersion() : m_item->mcVersion();
    if (gameVersion.isEmpty()) {
        say(QStringLiteral("error"), tr("Could not check for updates"), tr("This instance does not say which Minecraft version it runs."));
        return;
    }
    plan->versions = { Version(gameVersion) };

    auto* seq = new SequentialTask(tr("Checking for updates"));
    auto holder = std::shared_ptr<UpdatePlan>(plan.release());
    shared_qobject_ptr<ModrinthCheckUpdate> modrinth;
    shared_qobject_ptr<FlameCheckUpdate> flame;
    const auto loaders = profile->getModLoadersList();
    if (!holder->modrinth.isEmpty()) {
        modrinth.reset(new ModrinthCheckUpdate(holder->modrinth, holder->versions, loaders, model));
        seq->addTask(modrinth);
    }
    if (!holder->flame.isEmpty()) {
        flame.reset(new FlameCheckUpdate(holder->flame, holder->versions, loaders, model));
        seq->addTask(flame);
    }

    m_checking = true;
    emit checkingChanged();
    QPointer<InstanceContent> self(this);
    connect(seq, &Task::finished, this, [self, seq, holder, modrinth, flame, untracked, model] {
        seq->deleteLater();
        if (!self)
            return;
        self->m_checking = false;
        emit self->checkingChanged();
        if (seq->wasSuccessful()) {
            auto next = std::make_unique<UpdatePlan>();
            auto collect = [&next, model](CheckUpdateTask* task) {
                for (auto& update : task->getUpdates()) {
                    for (Resource* resource : model->allResources()) {
                        if (resource->metadata() && resource->metadata()->hash == update.oldHash) {
                            next->found.insert(stableId(*resource), std::make_shared<CheckUpdateTask::Update>(update));
                            break;
                        }
                    }
                }
            };
            if (modrinth)
                collect(modrinth.get());
            if (flame)
                collect(flame.get());
            self->m_plan = std::move(next);
            self->m_checkedAt = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
            emit self->checkingChanged();
            self->scheduleSync();
            const int n = static_cast<int>(self->m_plan->found.size());
            if (n == 0)
                say(QStringLiteral("success"), tr("Everything is up to date"),
                    untracked > 0 ? tr("%1 files are not from Modrinth or CurseForge and were not checked.").arg(untracked) : QString());
            else
                say(QStringLiteral("info"), n == 1 ? tr("1 update found") : tr("%1 updates found").arg(n));
        } else {
            say(QStringLiteral("error"), tr("Could not check for updates"), tr("Check the connection and try again."));
        }
    });
    seq->start();
}

void InstanceContent::updateAll()
{
    if (!m_plan || m_plan->found.isEmpty()) {
        check();
        return;
    }
    QVariantList list;
    for (ContentItem* item : std::as_const(m_all)) {
        if (item->hasUpdate())
            list.append(QVariant::fromValue(static_cast<QObject*>(item)));
    }
    update(list);
}

void InstanceContent::update(const QVariantList& list)
{
    MinecraftInstance* inst = minecraft();
    auto* model = qobject_cast<ModFolderModel*>(modelFor(QStringLiteral("mod")));
    if (!inst || !model || !m_plan || m_updating || refuseWhileRunning())
        return;

    QList<ContentItem*> chosen;
    QList<ResourceDownloadTask::Ptr> tasks;
    for (ContentItem* item : itemsFrom(list)) {
        if (!item->hasUpdate() || item->updating() || !m_plan->found.contains(item->fileName()))
            continue;
        chosen.append(item);
        tasks.append(m_plan->found.value(item->fileName())->download);
    }
    if (tasks.isEmpty())
        return;

    // The old files are kept first, so the update can be taken back.
    if (!ModUpdateBackup::createSnapshot(inst, model, tasks))
        qWarning() << "Could not keep a copy of the old files; this update cannot be undone from the page.";

    auto* job = new ConcurrentTask(tr("Updating"), APPLICATION->settings()->get("NumberOfConcurrentDownloads").toInt());
    for (const auto& task : std::as_const(tasks))
        job->addTask(task);
    QStringList keys;
    QStringList names;
    for (ContentItem* item : std::as_const(chosen)) {
        item->setUpdating(true);
        keys.append(item->fileName());
        names.append(item->name());
    }
    m_updating = true;
    emit updatingChanged();

    QPointer<InstanceContent> self(this);
    connect(job, &Task::finished, this, [self, job, keys, names, model] {
        job->deleteLater();
        if (!self)
            return;
        const bool ok = job->wasSuccessful();
        self->m_updating = false;
        emit self->updatingChanged();
        for (ContentItem* item : std::as_const(self->m_all))
            item->setUpdating(false);
        if (ok && self->m_plan) {
            for (const QString& key : keys)
                self->m_plan->found.remove(key);
        }
        model->update();
        self->refreshHistory();
        self->scheduleSync();
        if (ok)
            say(QStringLiteral("success"), tr("Updates installed"), tr("You can undo this from History."));
        else
            say(QStringLiteral("error"), tr("Some updates did not install"), job->failReason());
    });
    job->start();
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
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size() || role != ItemRole)
        return {};
    return QVariant::fromValue(static_cast<QObject*>(m_rows.at(index.row())));
}

QHash<int, QByteArray> InstanceContentView::roleNames() const
{
    // `modelData` is what the delegates already ask for.
    return { { ItemRole, "modelData" } };
}

QObject* InstanceContentView::itemAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row) : nullptr;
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

InstanceContentView::Result InstanceContentView::arrange(const QList<Entry>& entries, const Query& query)
{
    Result result;
    const QStringList words = query.search.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);

    const bool byAuthor = query.sort == QLatin1String("author");
    const bool byGroup = query.sort == QLatin1String("group");
    const bool byAdded = query.sort == QLatin1String("added");
    const bool bySize = query.sort == QLatin1String("size");

    for (int i = 0; i < entries.size(); i++) {
        const Entry& entry = entries.at(i);
        result.all++;
        if (entry.enabled)
            result.enabled++;
        else
            result.disabled++;
        if (entry.hasUpdate)
            result.updates++;
        if ((query.filter == QLatin1String("enabled") && !entry.enabled) || (query.filter == QLatin1String("disabled") && entry.enabled) ||
            (query.filter == QLatin1String("updates") && !entry.hasUpdate))
            continue;
        if (!words.isEmpty()) {
            const QString hay = (entry.name + QLatin1Char(' ') + entry.author + QLatin1Char(' ') + entry.fileName + QLatin1Char(' ') + entry.group).toLower();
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

    std::stable_sort(result.order.begin(), result.order.end(), [&](int x, int y) {
        const Entry& a = entries.at(x);
        const Entry& b = entries.at(y);
        if (byAuthor || byGroup) {
            const QString& textA = byAuthor ? a.author : a.group;
            const QString& textB = byAuthor ? b.author : b.group;
            // Files with nothing to show go last.
            if (textA.isEmpty() != textB.isEmpty())
                return textB.isEmpty();
            const int c = naturalCompare(textA, textB);
            if (c != 0)
                return c < 0;
        } else if (byAdded && a.added != b.added) {
            return a.added > b.added;  // newest first
        } else if (bySize && a.size != b.size) {
            return a.size > b.size;  // biggest first
        }
        return naturalCompare(a.name, b.name) < 0;
    });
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
            entries.append({ item->name(), item->author(), item->fileName(), item->group(), item->size(), item->added(), item->enabled(), item->hasUpdate() });
        }
    }
    const Result result = arrange(entries, m_query);
    QList<ContentItem*> wanted;
    wanted.reserve(result.order.size());
    for (int index : result.order)
        wanted.append(items.at(index));
    const QVariantMap counts{ { "all", result.all }, { "enabled", result.enabled }, { "disabled", result.disabled }, { "updates", result.updates } };
    if (counts != m_counts) {
        m_counts = counts;
        emit filterCountsChanged();
    }
    if (wanted == m_rows)
        return;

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
    for (ContentItem* item : m_source->all()) {
        if (item->kind() != m_kind)
            continue;
        all++;
        if (item->enabled())
            enabled++;
        if (item->hasUpdate())
            updates++;
    }
    const QVariantMap counts{ { "all", all }, { "enabled", enabled }, { "disabled", all - enabled }, { "updates", updates } };
    if (counts != m_counts) {
        m_counts = counts;
        emit filterCountsChanged();
    }
}

}  // namespace Portal
