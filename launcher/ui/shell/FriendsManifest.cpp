// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsManifest.h"

#include <QRegularExpression>
#include <QSet>
#include <QtConcurrentRun>

#include <algorithm>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceItem.h"
#include "PlayMods.h"
#include "ShellNull.h"
#include "minecraft/MinecraftInstance.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "settings/SettingsObject.h"
#include "tools/PackSquash.h"

namespace Portal {

using namespace PortalSocial;
using Response = ModrinthShared::Response;

// ---------------------------------------------------------------------------
// Rows

ShareRows::ShareRows(const QStringList& roles, QObject* parent) : QAbstractListModel(parent), m_roles(roles) {}

int ShareRows::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant ShareRows::data(const QModelIndex& index, int role) const
{
    const int at = role - Qt::UserRole - 1;
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size() || at < 0 || at >= m_roles.size())
        return {};
    return m_rows.at(index.row()).value(m_roles.at(at));
}

QHash<int, QByteArray> ShareRows::roleNames() const
{
    QHash<int, QByteArray> names;
    for (int i = 0; i < m_roles.size(); i++)
        names.insert(Qt::UserRole + 1 + i, m_roles.at(i).toUtf8());
    return names;
}

QVariant ShareRows::get(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return jsNull();
    return m_rows.at(row);
}

void ShareRows::reset(const QList<QVariantMap>& rows)
{
    const auto before = m_rows.size();
    beginResetModel();
    m_rows = rows;
    endResetModel();
    if (before != m_rows.size())
        emit countChanged();
}

void ShareRows::set(int row, const QString& name, const QVariant& value)
{
    const int role = static_cast<int>(m_roles.indexOf(name));
    if (row < 0 || row >= m_rows.size() || role < 0 || m_rows.at(row).value(name) == value)
        return;
    m_rows[row].insert(name, value);
    emit dataChanged(index(row), index(row), { Qt::UserRole + 1 + role });
}

// ---------------------------------------------------------------------------
// Asking Modrinth what the files are

namespace {

// One question after another, each list cut into pieces that fit a request.
struct Classifying {
    SocialApi* api = nullptr;
    QPointer<QObject> ctx;
    QStringList hashes;
    QStringList versionIds;
    QStringList projectIds;
    Classification known;
    std::function<void(bool, const Classification&)> done;
};

constexpr int kHashPiece = 500;
constexpr int kIdPiece = 100;

void askProjects(std::shared_ptr<Classifying> job, qsizetype from)
{
    if (from >= job->projectIds.size()) {
        job->done(true, job->known);
        return;
    }
    job->api->projects(job->ctx, job->projectIds.mid(from, kIdPiece), [job, from](const Response& res) {
        // A title that could not be read is not worth failing for; the version's own name stands in.
        if (res.ok) {
            const auto titles = parseProjectTitles(res.json);
            for (auto it = titles.constBegin(); it != titles.constEnd(); ++it)
                job->known.titles.insert(it.key(), it.value());
        }
        askProjects(job, from + kIdPiece);
    });
}

void askVersions(std::shared_ptr<Classifying> job, qsizetype from)
{
    if (from >= job->versionIds.size()) {
        job->projectIds = projectIdsIn(job->known.facts);
        askProjects(job, 0);
        return;
    }
    job->api->versions(job->ctx, job->versionIds.mid(from, kIdPiece), [job, from](const Response& res) {
        if (res.ok) {
            const auto facts = parseVersions(res.json);
            for (auto it = facts.constBegin(); it != facts.constEnd(); ++it)
                job->known.facts.insert(it.key(), it.value());
        }
        askVersions(job, from + kIdPiece);
    });
}

void askHashes(std::shared_ptr<Classifying> job, qsizetype from)
{
    if (from >= job->hashes.size()) {
        job->versionIds = versionIdsIn(job->known.versionBySha1);
        askVersions(job, 0);
        return;
    }
    job->api->versionFiles(job->ctx, job->hashes.mid(from, kHashPiece), [job, from](const Response& res) {
        // Without this answer every mod would look like a file to upload, which is not something to guess at.
        if (!res.ok) {
            job->done(false, job->known);
            return;
        }
        const auto found = parseVersionFiles(res.json);
        for (auto it = found.constBegin(); it != found.constEnd(); ++it)
            job->known.versionBySha1.insert(it.key(), it.value());
        askHashes(job, from + kHashPiece);
    });
}

}  // namespace

void classifyScan(SocialApi* api, QObject* ctx, const ScanResult& scan, std::function<void(bool, const Classification&)> done)
{
    auto job = std::make_shared<Classifying>();
    job->api = api;
    job->ctx = ctx;
    job->hashes = hashesOf(scan);
    job->done = std::move(done);
    askHashes(job, 0);
}

void resolveVersions(SocialApi* api, QObject* ctx, const QStringList& versionIds, std::function<void(const Classification&)> done)
{
    auto job = std::make_shared<Classifying>();
    job->api = api;
    job->ctx = ctx;
    job->versionIds = versionIds;
    job->done = [done = std::move(done)](bool, const Classification& known) { done(known); };
    askVersions(job, 0);
}

// ---------------------------------------------------------------------------
// The review

ShareManifest::ShareManifest(SocialApi* api, InstanceItem* instance, QObject* parent)
    : QObject(parent)
    , m_api(api)
    , m_instance(instance)
    , m_rows(new ShareRows({ QStringLiteral("itemId"), QStringLiteral("name"), QStringLiteral("version"), QStringLiteral("kind"),
                             QStringLiteral("source"), QStringLiteral("size"), QStringLiteral("optional"), QStringLiteral("reason"),
                             QStringLiteral("shared"), QStringLiteral("side"), QStringLiteral("neededBy") },
                           this))
{
    connect(m_rows, &ShareRows::countChanged, this, &ShareManifest::matchCountChanged);
    reload();
}

ShareManifest::~ShareManifest()
{
    if (m_abort)
        m_abort->store(true);
}

QObject* ShareManifest::instance() const
{
    return m_instance;
}

bool ShareManifest::canShrink() const
{
    return PackSquash::isAvailable();
}

bool ShareManifest::shrinkPacks() const
{
    return canShrink() && APPLICATION->settings()->get("OptimizeSharedPacks").toBool();
}

void ShareManifest::setShrinkPacks(bool on)
{
    if (!canShrink() || on == shrinkPacks())
        return;
    // The launcher's own switch; the push reads it when it gets to a resource pack.
    APPLICATION->settings()->set("OptimizeSharedPacks", on);
    emit changed();
}

void ShareManifest::setIncludeConfigs(bool on)
{
    if (on == m_includeConfigs)
        return;
    m_includeConfigs = on;
    recount();
    rebuild();
}

void ShareManifest::setFilter(const QString& filter)
{
    if (filter == m_filter)
        return;
    m_filter = filter;
    emit filterChanged();
    rebuild();
}

void ShareManifest::setSearch(const QString& search)
{
    if (search == m_search)
        return;
    m_search = search;
    emit searchChanged();
    rebuild();
}

void ShareManifest::startOver()
{
    m_items.clear();
    m_fromPack = false;
    if (m_instance && m_instance->instance()) {
        if (const auto attachment = ModrinthShared::Attachment::load(m_instance->instance()->instanceRoot()); attachment && attachment->isOwner()) {
            m_packProjects = attachment->optionalProjects;
            m_packFiles = attachment->optionalFiles;
            m_packLeftOut = attachment->leftOut;
            m_fromPack = true;
        }
    }
    recount();
    rebuild();
    reload();
}

void ShareManifest::reload()
{
    if (!m_instance || !m_instance->instance())
        return;
    if (m_abort)
        m_abort->store(true);
    m_abort = std::make_shared<std::atomic_bool>(false);
    m_loading = true;
    m_error.clear();
    emit changed();

    const int generation = ++m_generation;
    const QString gameRoot = m_instance->instance()->gameRoot();
    QPointer<ShareManifest> self(this);
    auto abort = m_abort;
    // Every file that is switched on is read to the end for its hash, which takes a while for a big pack.
    const QString modsRoot = m_instance->instance()->modsRoot();
    const QString loader = Runtime::loaderId(gameFactsOf(m_instance).loader);
    (void)QtConcurrent::run([self, gameRoot, modsRoot, loader, abort, generation] {
        const ScanResult scan = scanGameRoot(gameRoot, abort.get());
        const auto tags = scan.aborted ? QHash<QString, ModSides::Tag>() : ModSides::tags(modsRoot, loader);
        QMetaObject::invokeMethod(
            qApp,
            [self, scan, tags, generation] {
                if (!self || generation != self->m_generation || scan.aborted)
                    return;
                self->m_scan = scan;
                self->m_tags = tags;
                classifyScan(self->m_api, self, scan, [self, generation](bool ok, const Classification& known) {
                    if (!self || generation != self->m_generation)
                        return;
                    // What was chosen before a reload stays chosen.
                    QSet<QString> optional;
                    QStringList leftOut;
                    for (const ManifestRow& row : std::as_const(self->m_items)) {
                        if (row.optional)
                            optional.insert(optionalKeyOf(row));
                        if (row.leftOut)
                            leftOut.append(optionalKeyOf(row));
                    }
                    if (self->m_items.isEmpty() && self->m_fromPack) {
                        optional = QSet<QString>(self->m_packProjects.cbegin(), self->m_packProjects.cend());
                        optional.unite(QSet<QString>(self->m_packFiles.cbegin(), self->m_packFiles.cend()));
                        leftOut = self->m_packLeftOut;
                    }
                    self->m_items = ok ? buildManifestRows(self->m_scan, known) : QList<ManifestRow>();
                    for (ManifestRow& row : self->m_items) {
                        row.optional =
                            row.kind == QLatin1String("mod") && row.source != QLatin1String("disabled") && optional.contains(optionalKeyOf(row));
                    }
                    markLeftOut(self->m_items, leftOut);
                    self->m_error =
                        ok ? QString() : tr("Could not check which of these mods are on Modrinth. Check your connection and try again.");
                    self->m_loading = false;
                    self->recount();
                    self->rebuild();
                });
            },
            Qt::QueuedConnection);
    });
}

void ShareManifest::recount()
{
    m_modCount = m_modrinthCount = m_uploadCount = m_disabledCount = m_optionalCount = m_packCount = m_leftOutCount = 0;
    m_packBytes = m_uploadBytes = 0;
    for (const ManifestRow& row : std::as_const(m_items)) {
        if (row.source == QLatin1String("disabled")) {
            m_disabledCount++;
            continue;
        }
        if (row.leftOut) {
            m_leftOutCount++;
            continue;
        }
        if (row.kind == QLatin1String("mod"))
            m_modCount++;
        if (row.optional)
            m_optionalCount++;
        if (row.source == QLatin1String("modrinth")) {
            if (row.kind == QLatin1String("mod"))
                m_modrinthCount++;
            continue;
        }
        m_uploadCount++;
        m_uploadBytes += row.size;
        if (row.kind == QLatin1String("resourcepack")) {
            m_packCount++;
            m_packBytes += row.size;
        }
    }
    // A mod that friends may switch off is no reason to worry: they can do without it.
    m_missing.clear();
    if (m_leftOutCount > 0) {
        // A file name can be longer than the line the sentence is on.
        const auto brief = [](const QString& name) { return name.size() > 30 ? name.left(28).trimmed() + QChar(0x2026) : name; };
        QHash<QString, const ManifestRow*> sent;
        for (const ManifestRow& row : std::as_const(m_items)) {
            if (row.kind == QLatin1String("mod") && !row.leftOut && !row.optional && row.source != QLatin1String("disabled"))
                sent.insert(row.fileName, &row);
        }
        for (const ManifestRow& row : std::as_const(m_items)) {
            if (!row.leftOut || !m_missing.isEmpty())
                continue;
            for (const QString& file : m_tags.value(row.fileName).neededBy) {
                if (const ManifestRow* other = sent.value(file)) {
                    //: %1 and %2 are mods
                    m_missing = tr("%1 doesn't work without %2.").arg(brief(other->name), brief(row.name));
                    break;
                }
            }
        }
    }
    if (m_includeConfigs && m_scan.configFiles > 0) {
        m_uploadCount++;
        m_uploadBytes += static_cast<double>(m_scan.configBytes);
    }
    emit changed();
}

void ShareManifest::rebuild()
{
    const QStringList words = m_search.toLower().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    QList<ManifestRow> list;
    for (const ManifestRow& row : std::as_const(m_items)) {
        const bool off = row.source == QLatin1String("disabled");
        const bool wanted = m_filter == QLatin1String("uploads") ? row.source == QLatin1String("upload") && !row.leftOut
                            : m_filter == QLatin1String("left")  ? off || row.leftOut
                                                                 : row.kind == QLatin1String("mod") && !off;
        if (wanted)
            list.append(row);
    }
    if (m_filter == QLatin1String("uploads")) {
        // The two that are not files in the instance's folders: the config bundle and the server list.
        if (m_includeConfigs && m_scan.configFiles > 0) {
            ManifestRow row;
            row.itemId = QStringLiteral("configs");
            row.name = tr("Config files");
            row.version = tr("%n file(s)", nullptr, m_scan.configFiles);
            row.kind = QStringLiteral("files");
            row.source = QStringLiteral("upload");
            row.size = static_cast<double>(m_scan.configBytes);
            list.append(row);
        }
        if (m_scan.servers > 0) {
            ManifestRow row;
            row.itemId = QStringLiteral("servers");
            row.name = tr("Server list");
            row.version = tr("%n server(s)", nullptr, m_scan.servers);
            row.kind = QStringLiteral("files");
            row.source = QStringLiteral("upload");
            list.append(row);
        }
        std::stable_sort(list.begin(), list.end(), [](const ManifestRow& a, const ManifestRow& b) { return a.size > b.size; });
    } else {
        std::stable_sort(list.begin(), list.end(),
                         [](const ManifestRow& a, const ManifestRow& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
    }

    QList<QVariantMap> rows;
    m_shown.clear();
    for (const ManifestRow& row : std::as_const(list)) {
        const QString name = row.name.toLower();
        if (!std::all_of(words.begin(), words.end(), [&](const QString& word) { return name.contains(word); }))
            continue;
        m_shown.append(row.itemId);
        rows.append(QVariantMap{ { QStringLiteral("itemId"), row.itemId },
                                 { QStringLiteral("name"), row.name },
                                 { QStringLiteral("version"), row.version },
                                 { QStringLiteral("kind"), row.kind },
                                 { QStringLiteral("source"), row.source },
                                 { QStringLiteral("size"), row.size },
                                 { QStringLiteral("optional"), row.optional },
                                 { QStringLiteral("reason"), row.leftOut ? tr("You keep this one to yourself.") : row.reason },
                                 { QStringLiteral("shared"), !row.leftOut },
                                 { QStringLiteral("side"), m_tags.value(row.fileName).side },
                                 { QStringLiteral("neededBy"), static_cast<int>(m_tags.value(row.fileName).neededBy.size()) } });
    }
    m_rows->reset(rows);
    emit matchCountChanged();
}

void ShareManifest::setOptional(const QString& itemId, bool value)
{
    for (ManifestRow& row : m_items) {
        if (row.itemId != itemId)
            continue;
        if (row.kind != QLatin1String("mod") || row.source == QLatin1String("disabled") || row.optional == value)
            return;
        row.optional = value;
        m_rows->set(static_cast<int>(m_shown.indexOf(itemId)), QStringLiteral("optional"), value);
        recount();
        return;
    }
}

void ShareManifest::setShared(const QString& itemId, bool value)
{
    for (ManifestRow& row : m_items) {
        if (row.itemId != itemId)
            continue;
        if (row.kind != QLatin1String("mod") || row.source == QLatin1String("disabled") || row.leftOut != value)
            return;
        row.leftOut = !value;
        // The row stays where it is, so a slip is put right with a second press.
        m_rows->set(static_cast<int>(m_shown.indexOf(itemId)), QStringLiteral("shared"), value);
        recount();
        return;
    }
}

QVariantList ShareManifest::uploads() const
{
    QVariantList out;
    for (const ManifestRow& row : m_items) {
        if (row.source == QLatin1String("upload") && !row.leftOut)
            out.append(QVariantMap{ { QStringLiteral("name"), row.fileName }, { QStringLiteral("size"), row.size } });
    }
    if (m_includeConfigs && m_scan.configFiles > 0) {
        out.append(QVariantMap{ { QStringLiteral("name"), QStringLiteral("configs.zip") },
                                { QStringLiteral("size"), static_cast<double>(m_scan.configBytes) } });
    }
    return out;
}

PushOptions ShareManifest::pushOptions() const
{
    PushOptions options;
    options.setConfigSpec = true;
    options.configSpec = m_includeConfigs ? QStringLiteral("all") : QString();
    options.setOptional = true;
    QSet<QString> here;
    for (const ManifestRow& row : m_items) {
        if (row.source != QLatin1String("disabled")) {
            here.insert(optionalKeyOf(row));
            here.insert(row.fileName);
        }
        if (row.leftOut)
            options.leftOut.append(optionalKeyOf(row));
        if (!row.optional)
            continue;
        if (row.source == QLatin1String("modrinth") && !row.projectId.isEmpty())
            options.optionalProjects.append(row.projectId);
        else
            options.optionalFiles.append(row.fileName);
    }
    if (m_fromPack) {
        const auto keep = [&here](const QStringList& from, QStringList& to) {
            for (const QString& key : from) {
                if (!here.contains(key) && !to.contains(key))
                    to.append(key);
            }
        };
        keep(m_packProjects, options.optionalProjects);
        keep(m_packFiles, options.optionalFiles);
        keep(m_packLeftOut, options.leftOut);
    }
    options.force = true;
    return options;
}

}  // namespace Portal
