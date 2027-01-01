// SPDX-License-Identifier: GPL-3.0-only
#include "WorldTrialBackend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QtQml>

#include "InstanceItem.h"
#include "InstanceWorlds.h"
#include "NoticesBackend.h"
#include "ShellCatalog.h"
#include "UpdatesBackend.h"
#include "WorldMove.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverParse.h"
#include "minecraft/MinecraftInstance.h"
#include "modplatform/PackUpdateChecker.h"
#include "settings/SettingsObject.h"
#include "worldspace/WorldFiles.h"
#include "worldtest/TrialFiles.h"
#include "worldtest/TrialMods.h"
#include "worldtest/WorldTrial.h"

namespace Portal {

namespace {

using WorldTest::WorldTrial;

QString wordOf(WorldTrial::Step step)
{
    switch (step) {
        case WorldTrial::Step::Copying:
            return QStringLiteral("copy");
        case WorldTrial::Step::Preparing:
        case WorldTrial::Step::Fetching:
            return QStringLiteral("fetch");
        case WorldTrial::Step::Starting:
            return QStringLiteral("start");
        case WorldTrial::Step::Opening:
            return QStringLiteral("open");
        case WorldTrial::Step::Looking:
            return QStringLiteral("look");
        case WorldTrial::Step::Closing:
        case WorldTrial::Step::Judging:
            return QStringLiteral("compare");
        case WorldTrial::Step::Idle:
            break;
    }
    return {};
}

QString noticeKey(const QString& instanceId, const QString& folder)
{
    return QStringLiteral("worldtest.") + instanceId + QLatin1Char('/') + folder;
}

}  // namespace

WorldTrialView::WorldTrialView(QObject* parent) : QObject(parent)
{
    WorldTrial* trial = WorldTrial::get();
    connect(trial, &WorldTrial::changed, this, &WorldTrialView::changed);
    connect(trial, &WorldTrial::ended, this, [this](const QString& instanceId, const QString& folder, const QString&, const QString& problem, bool) {
        if (!m_item || instanceId != m_item->instanceId() || folder != m_folder)
            return;
        m_problem = problem;
        read();
        if (m_shown)
            settle();
    });
    if (WorldMove* move = WorldMove::active()) {
        connect(move, &WorldMove::changed, this, [this](const QString& instanceId) {
            if (m_item && instanceId == m_item->instanceId())
                emit changed();
        });
        connect(move, &WorldMove::brought, this, [this](const QString& instanceId, bool all) {
            if (!m_item || instanceId != m_item->instanceId())
                return;
            read();
            emit modsBrought(all);
        });
    }
}

WorldTrialView::~WorldTrialView() = default;

void WorldTrialView::registerTypes(const char* uri)
{
    qmlRegisterType<WorldTrialView>(uri, 1, 0, "WorldTrialView");
}

QObject* WorldTrialView::instance() const
{
    return m_item;
}

void WorldTrialView::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    m_item = item;
    m_problem.clear();
    m_pack.clear();
    m_packState = QStringLiteral("none");
    emit packChanged();
    emit targetChanged();
    read();
}

void WorldTrialView::setFolder(const QString& folder)
{
    if (folder == m_folder)
        return;
    m_folder = folder;
    m_problem.clear();
    emit targetChanged();
    read();
}

void WorldTrialView::setShown(bool shown)
{
    if (shown == m_shown)
        return;
    m_shown = shown;
    emit shownChanged();
    if (shown) {
        read();
        settle();
    }
}

void WorldTrialView::settle()
{
    if (m_item && !m_folder.isEmpty())
        NoticeCentre::settle(noticeKey(m_item->instanceId(), m_folder));
}

void WorldTrialView::read()
{
    m_result.clear();
    m_bring = {};
    if (m_item && m_item->instance() && !m_folder.isEmpty()) {
        QJsonObject kept = WorldTrial::get()->result(m_item->instance(), m_folder);
        if (!kept.isEmpty()) {
            const QJsonObject verdict = kept.take(QStringLiteral("verdict")).toObject();
            m_bring = kept.take(QStringLiteral("bring")).toObject();
            m_result = kept.toVariantMap();
            int fresh = 0;
            int added = 0;
            for (const QJsonValue& one : m_bring.value(QStringLiteral("taken")).toArray())
                (one.toObject().value(QStringLiteral("old")).toString().isEmpty() ? added : fresh)++;
            QStringList off;
            for (const QJsonValue& one : m_bring.value(QStringLiteral("off")).toArray())
                off.append(one.toObject().value(QStringLiteral("title")).toString());
            m_result.insert(QStringLiteral("updates"), fresh);
            m_result.insert(QStringLiteral("adds"), added);
            m_result.insert(QStringLiteral("off"), off);
            m_result.insert(verdict.toVariantMap());
        }
    }
    emit changed();
}

bool WorldTrialView::mine() const
{
    const WorldTrial* trial = WorldTrial::get();
    return trial->busy() && m_item && trial->instanceId() == m_item->instanceId() && trial->folder() == m_folder;
}

QString WorldTrialView::state() const
{
    if (m_lab.contains(QStringLiteral("step")))
        return QStringLiteral("working");
    return mine() ? QStringLiteral("working") : WorldTrial::get()->busy() ? QStringLiteral("other") : QStringLiteral("none");
}

QString WorldTrialView::step() const
{
    return m_lab.contains(QStringLiteral("step")) ? m_lab.value(QStringLiteral("step")).toString() : mine() ? wordOf(WorldTrial::get()->step()) : QString();
}

double WorldTrialView::progress() const
{
    return m_lab.contains(QStringLiteral("step")) ? m_lab.value(QStringLiteral("progress"), -1).toDouble() : mine() ? WorldTrial::get()->progress() : -1;
}

bool WorldTrialView::asking() const
{
    return m_lab.value(QStringLiteral("asking")).toBool() || (mine() && WorldTrial::get()->asking());
}

QString WorldTrialView::trying() const
{
    return m_lab.contains(QStringLiteral("trying")) ? m_lab.value(QStringLiteral("trying")).toString() : WorldTrial::get()->busy() ? WorldTrial::get()->target().name : QString();
}

bool WorldTrialView::bringing() const
{
    return m_item && WorldMove::active() && WorldMove::active()->bringing(m_item->instanceId());
}

int WorldTrialView::left() const
{
    if (m_lab.contains(QStringLiteral("left")))
        return m_lab.value(QStringLiteral("left")).toInt();
    const WorldMove* move = WorldMove::active();
    return m_item && move && move->owes(m_item->instanceId()) && !move->bringing(m_item->instanceId()) ? move->left(m_item->instanceId()) : 0;
}

void WorldTrialView::letBe()
{
    if (m_item && WorldMove::active())
        WorldMove::active()->drop(m_item->instanceId());
}

void WorldTrialView::start(const QString& minecraft, const QString& loader, const QString& loaderVersion)
{
    if (!m_item || !m_item->instance())
        return;
    WorldTest::Target target;
    target.minecraft = minecraft;
    target.loader = loader;
    target.loaderUid = Catalog::loaderUid(loader);
    target.loaderVersion = target.loaderUid.isEmpty() ? QString() : loaderVersion;
    target.name = tr("Minecraft %1").arg(minecraft);
    m_problem = WorldTrial::get()->begin(m_item->instance(), m_folder, m_worldName, target);
    emit changed();
}

void WorldTrialView::startPack()
{
    if (!m_item || !m_item->instance() || m_packState != QLatin1String("ready"))
        return;
    WorldTest::Target target;
    target.packUrl = m_pack.value(QStringLiteral("url")).toString();
    target.packVersionId = m_pack.value(QStringLiteral("versionId")).toString();
    target.packVersion = m_pack.value(QStringLiteral("version")).toString();
    // Some packs put their own name into the version's.
    const QString name = m_item->instance()->getManagedPackName();
    target.name = target.packVersion.contains(name, Qt::CaseInsensitive) || name.isEmpty() ? target.packVersion : name + QLatin1Char(' ') + target.packVersion;
    m_problem = target.packUrl.isEmpty() ? tr("This version of the pack has to be downloaded by hand, so Portal can't try it.")
                                         : WorldTrial::get()->begin(m_item->instance(), m_folder, m_worldName, target);
    emit changed();
}

void WorldTrialView::stop()
{
    if (mine())
        WorldTrial::get()->stop();
}

void WorldTrialView::again()
{
    m_problem.clear();
    m_result.clear();
    emit changed();
}

void WorldTrialView::lookForPack()
{
    MinecraftInstance* instance = m_item ? m_item->instance() : nullptr;
    if (!instance || !instance->isManagedPack() || m_packState == QLatin1String("looking"))
        return;
    const QString type = instance->getManagedPackType();
    const bool flame = type == QLatin1String("flame");
    const auto set = [this](const QString& state) {
        m_packState = state;
        emit packChanged();
    };
    // A trial runs the pack without asking anything, and one from GitHub has to be agreed to first.
    if (type == QLatin1String("github")) {
        set(QStringLiteral("github"));
        return;
    }
    if ((!flame && type != QLatin1String("modrinth")) || instance->getManagedPackID().isEmpty()) {
        set(QStringLiteral("failed"));
        return;
    }
    set(QStringLiteral("looking"));
    const QString url = flame ? Discovery::curseforgeBase() + QStringLiteral("/mods/%1/files?pageSize=50").arg(instance->getManagedPackID())
                              : Discovery::modrinthBase() + QStringLiteral("/project/%1/version?include_changelog=false").arg(instance->getManagedPackID());
    const QPointer<InstanceItem> asked(m_item);
    Discovery::fetch(this, QUrl::fromEncoded(url.toUtf8()), [this, asked, flame, type, set](const Discovery::Reply& reply) {
        if (!asked || asked != m_item || !asked->instance())
            return;
        if (!reply.ok) {
            set(QStringLiteral("failed"));
            return;
        }
        const QJsonDocument document = QJsonDocument::fromJson(reply.body);
        const QJsonArray list = flame ? document.object().value(QStringLiteral("data")).toArray() : document.array();
        QVector<ModPlatform::IndexedVersion> versions;
        for (const QJsonValue& value : list) {
            const Discovery::ParsedVersion parsed = flame ? Discovery::curseforgeVersion(value.toObject()) : Discovery::modrinthVersion(value.toObject());
            if (parsed.indexed.fileId.isValid())
                versions.append(parsed.indexed);
        }
        const auto newer = PackUpdateChecker::findNewerVersion(asked->instance(), type, versions);
        if (!newer) {
            set(QStringLiteral("newest"));
            return;
        }
        m_pack = { { "version", newer->version }, { "versionId", newer->fileId.toString() }, { "minecraft", newer->mcVersion.value(0) }, { "url", newer->downloadUrl } };
        set(QStringLiteral("ready"));
    });
}

void WorldTrialView::backUp(const QStringList& folders)
{
    MinecraftInstance* instance = m_item ? m_item->instance() : nullptr;
    if (!instance || m_backingUp)
        return;
    if (m_item->running() || m_item->launching()) {
        emit backedUp(false, tr("Close the game first."));
        return;
    }
    if (UpdatesBackend* updates = UpdatesBackend::active(); updates && updates->runFor(m_item->instanceId())) {
        emit backedUp(false, tr("Its mods are being updated. Try it once that is done."));
        return;
    }
    // The page can have been open for hours. What was true then need not be now.
    read();
    const bool ofPack = !m_result.value(QStringLiteral("packVersionId")).toString().isEmpty();
    if (m_result.isEmpty() || m_result.value(QStringLiteral("stale")).toBool()) {
        emit backedUp(false, tr("The world, its mods or its version have changed since it was tried. Try it once more first."));
        return;
    }
    m_backingUp = true;
    emit changed();
    // What the player saw is what is done, whatever is looked at meanwhile.
    const QJsonObject bring = ofPack ? QJsonObject() : m_bring;
    const QString minecraft = m_result.value(QStringLiteral("minecraft")).toString();
    Discovery::offThread<QString>(
        this,
        [root = instance->instanceRoot(), saves = instance->worldDir(), folders, taken = bring.value(QStringLiteral("taken")).toArray(), hand = WorldMove::handFolder()] {
            if (const QString mod = WorldTest::TrialMods::lost(taken, hand); !mod.isEmpty())
                return tr("The file of %1 you downloaded is not there any more. Download it again and try the world once more.").arg(mod);
            const QString open = tr("%1 is open in Minecraft. Close it first.");
            for (const QString& folder : folders) {
                const QString world = QDir(saves).filePath(folder);
                // This backup is the way back, so it has to be all of the world, at one moment.
                if (const QString link = WorldTest::planWorld(world, world).link; !link.isEmpty())
                    return tr("%1 has a linked folder (%2) that a backup can't include.").arg(folder, QFileInfo(link).fileName());
                if (WorldSpace::lockOf(world) == WorldSpace::Lock::Held)
                    return open.arg(folder);
                if (const QString problem = InstanceWorlds::backUpAs(root, world, QStringLiteral("update")); !problem.isEmpty())
                    return InstanceWorlds::plainReason(problem);
                if (WorldSpace::lockOf(world) == WorldSpace::Lock::Held)
                    return open.arg(folder);
            }
            return QString();
        },
        [this, id = m_item->instanceId(), folder = m_folder, minecraft, bring](const QString& backup) {
            QString problem = backup;
            // Written down before anything changes: from here on Portal knows what is to be done, whatever happens.
            if (problem.isEmpty() && !bring.isEmpty())
                problem = WorldMove::active() ? WorldMove::active()->plan(id, folder, minecraft, bring) : tr("Portal is closing.");
            m_backingUp = false;
            emit changed();
            emit backedUp(problem.isEmpty(), problem);
        });
}

void WorldTrialView::bringMods()
{
    if (m_item && WorldMove::active())
        WorldMove::active()->bring(m_item->instanceId(), m_shown);
}

void WorldTrialView::lab(const QVariantMap& command)
{
    m_lab = command.value(QStringLiteral("working")).toMap();
    if (command.contains(QStringLiteral("left")))
        m_lab.insert(QStringLiteral("left"), command.value(QStringLiteral("left")));
    if (command.contains(QStringLiteral("result")))
        m_result = command.value(QStringLiteral("result")).toMap();
    if (command.contains(QStringLiteral("problem")))
        m_problem = command.value(QStringLiteral("problem")).toString();
    if (command.contains(QStringLiteral("pack"))) {
        m_pack = command.value(QStringLiteral("pack")).toMap();
        m_packState = m_pack.value(QStringLiteral("state")).toString();
        emit packChanged();
    }
    emit changed();
}

}  // namespace Portal
