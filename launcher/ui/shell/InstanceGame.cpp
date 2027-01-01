// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceGame.h"

#include <algorithm>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceItem.h"
#include "ShellCatalog.h"
#include "ShellNotice.h"
#include "meta/Index.h"
#include "meta/Version.h"
#include "meta/VersionList.h"
#include "minecraft/Component.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

const QString kGame = QStringLiteral("net.minecraft");

// Fabric and Quilt builds are not tied to a game version; the others name the one they are for.
bool tiedToGame(const QString& uid)
{
    return uid == QLatin1String("net.minecraftforge") || uid == QLatin1String("net.neoforged");
}

bool requiresGame(const Meta::Version::Ptr& version, const QString& mcVersion)
{
    for (const Meta::Require& require : version->requiredSet()) {
        if (require.uid == kGame)
            return require.equalsVersion == mcVersion;
    }
    return false;
}

}  // namespace

InstanceGame::InstanceGame(QObject* parent) : QObject(parent) {}

QObject* InstanceGame::instance() const
{
    return m_item;
}

void InstanceGame::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    m_item = item;
    emit instanceChanged();
}

QStringList InstanceGame::loaderUids()
{
    return { QStringLiteral("net.fabricmc.fabric-loader"), QStringLiteral("net.neoforged"), QStringLiteral("net.minecraftforge"),
             QStringLiteral("org.quiltmc.quilt-loader"), QStringLiteral("com.mumfrey.liteloader") };
}

InstanceGame::Plan InstanceGame::plan(const QList<Component>& now, const QString& mcVersion, const QString& loaderUid, const QString& loaderVersion)
{
    Plan out;
    const QStringList loaders = loaderUids();
    QString gameNow;
    QString loaderNow;
    for (const Component& component : now) {
        if (component.uid == kGame)
            gameNow = component.version;
        else if (component.uid == loaderUid)
            loaderNow = component.version;
        else if (loaders.contains(component.uid))
            out.remove.append(component.uid);
    }
    if (!mcVersion.isEmpty() && mcVersion != gameNow)
        out.set.append({ kGame, mcVersion });
    if (!loaderUid.isEmpty() && !loaderVersion.isEmpty() && loaderVersion != loaderNow)
        out.set.append({ loaderUid, loaderVersion });
    return out;
}

QList<InstanceGame::Component> InstanceGame::partsOf(PackProfile* profile)
{
    QList<Component> out;
    for (int row = 0; row < profile->rowCount(); row++) {
        if (const ComponentPtr component = profile->getComponent(static_cast<size_t>(row)))
            out.append({ component->getID(), component->getVersion() });
    }
    return out;
}

QString InstanceGame::putIn(PackProfile* profile, const Plan& plan)
{
    for (const Component& component : plan.set) {
        const ComponentPtr there = profile->getComponent(component.uid);
        if (there && there->isCustom())
            return there->getName();
    }
    for (const QString& uid : plan.remove) {
        if (!profile->remove(uid))
            qWarning() << "Could not take" << uid << "out of the component list";
    }
    for (const Component& component : plan.set) {
        profile->setComponentVersion(component.uid, component.version, component.uid == kGame);
        if (const ComponentPtr there = profile->getComponent(component.uid); there && !there->isEnabled())
            there->setEnabled(true);
    }
    profile->saveNow();
    return {};
}

QVariantList InstanceGame::loaderBuilds(const QString& loader, const QString& mcVersion) const
{
    QVariantList out;
    const QString uid = Catalog::loaderUid(loader);
    if (uid.isEmpty())
        return out;
    const Meta::VersionList::Ptr list = APPLICATION->metadataIndex()->get(uid);
    if (!list->isLoaded())
        return out;
    QList<Meta::Version::Ptr> fitting;
    const bool tied = tiedToGame(uid);
    for (const Meta::Version::Ptr& version : list->versions()) {
        if (!tied || requiresGame(version, mcVersion))
            fitting.append(version);
    }
    std::stable_sort(fitting.begin(), fitting.end(), [](const Meta::Version::Ptr& a, const Meta::Version::Ptr& b) { return a->rawTime() > b->rawTime(); });
    // The newest are the ones anyone picks; a list of every build ever made helps nobody.
    const qsizetype count = std::min<qsizetype>(fitting.size(), 40);
    for (qsizetype i = 0; i < count; i++)
        out.append(QVariantMap{ { "version", fitting.at(i)->version() }, { "recommended", fitting.at(i)->isRecommended() } });
    return out;
}

void InstanceGame::done(bool ok, const QString& title, const QString& detail)
{
    m_task.reset();
    if (m_busy) {
        m_busy = false;
        emit busyChanged();
    }
    if (m_item)
        m_item->refreshDetails(true);
    say(ok ? QStringLiteral("success") : QStringLiteral("warning"), title, detail);
    emit finished(ok);
}

void InstanceGame::change(const QString& mcVersion, const QString& loader, const QString& loaderVersion)
{
    auto* inst = m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr;
    if (!inst || m_busy)
        return;
    if (m_item->running() || m_item->launching()) {
        say(QStringLiteral("warning"), tr("Close the game first"), tr("The version cannot change while Minecraft is open."));
        return;
    }

    Meta::Index* index = APPLICATION->metadataIndex();
    const QString loaderUid = Catalog::loaderUid(loader);
    // A version nobody has heard of would be set as an empty entry, and the instance would not start.
    if (!index->get(kGame)->hasVersion(mcVersion)) {
        say(QStringLiteral("error"), tr("Minecraft %1 is not in the version list").arg(mcVersion), tr("Wait for the list to load and try again."));
        return;
    }
    if (!loaderUid.isEmpty() && !index->get(loaderUid)->hasVersion(loaderVersion)) {
        say(QStringLiteral("error"), tr("%1 %2 is not in the version list").arg(loader, loaderVersion), tr("Wait for the list to load and try again."));
        return;
    }

    PackProfile* profile = inst->loadedPackProfile();
    if (!profile) {
        say(QStringLiteral("error"), tr("The instance's mmc-pack.json cannot be read"), tr("Fix or replace the file before changing the version."));
        return;
    }
    const Plan steps = plan(partsOf(profile), mcVersion, loaderUid, loaderVersion);
    if (steps.nothing()) {
        emit finished(true);
        return;
    }

    if (const QString edited = putIn(profile, steps); !edited.isEmpty()) {
        say(QStringLiteral("warning"), tr("%1 is customized").arg(edited),
            tr("Its version cannot change while its description is edited by hand. Revert it in the component list under Settings first."));
        emit finished(false);
        return;
    }
    if (std::any_of(steps.set.begin(), steps.set.end(), [](const Component& component) { return component.uid == kGame; })) {
        // The same two steps the classic page takes: the Java picked for the old version may
        // not fit the new one, and a version chosen by hand is no longer "always the newest".
        SettingsObject* settings = inst->settings();
        if (APPLICATION->settings()->get("AutomaticJavaSwitch").toBool() && settings->get("AutomaticJava").toBool() &&
            settings->get("OverrideJavaLocation").toBool()) {
            settings->set("OverrideJavaLocation", false);
            settings->set("JavaPath", QString());
        }
        if (settings->get("UseLatestMinecraftVersion").toBool())
            settings->set("UseLatestMinecraftVersion", false);
    }

    const QString what = loaderUid.isEmpty() ? tr("Minecraft %1").arg(mcVersion) : tr("Minecraft %1 with %2 %3").arg(mcVersion, loader, loaderVersion);
    m_busy = true;
    emit busyChanged();
    // Fetches the descriptions of the new versions, and whatever they depend on.
    profile->resolve(Net::Mode::Online);
    m_task = profile->getCurrentTask();
    if (!m_task || !m_task->isRunning()) {
        done(true, tr("Now on %1").arg(what), tr("The game files will be downloaded the next time you play."));
        return;
    }
    QPointer<MinecraftInstance> guard(inst);
    connect(m_task.get(), &Task::finished, this, [this, what, guard] {
        const bool ok = m_task && m_task->wasSuccessful();
        if (guard)
            guard->getPackProfile()->saveNow();
        if (ok)
            done(true, tr("Now on %1").arg(what), tr("The game files will be downloaded the next time you play."));
        else
            done(false, tr("Set to %1, but its details could not be downloaded").arg(what), tr("Check your connection. Portal will try again when you play."));
    });
}

}  // namespace Portal
