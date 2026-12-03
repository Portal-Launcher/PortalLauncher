// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceComponents.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

#include "Application.h"
#include "BaseInstance.h"
#include "Exception.h"
#include "InstanceItem.h"
#include "ShellNotice.h"
#include "meta/Version.h"
#include "meta/VersionList.h"
#include "minecraft/Component.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "settings/SettingsObject.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

const QString kGame = QStringLiteral("net.minecraft");

// A scripted run must not open dialogs or start programs.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

// A version that names the game version it is for fits only that one; the others fit any.
bool fitsGame(const Meta::Version::Ptr& version, const QString& mcVersion)
{
    for (const Meta::Require& require : version->requiredSet()) {
        if (require.uid == kGame && !require.equalsVersion.isEmpty())
            return require.equalsVersion == mcVersion;
    }
    return true;
}

}  // namespace

InstanceComponents::InstanceComponents(QObject* parent) : QObject(parent) {}

QObject* InstanceComponents::instance() const
{
    return m_item;
}

void InstanceComponents::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    m_item = item;
    if (m_watched)
        disconnect(m_watched, nullptr, this, nullptr);
    m_watched = nullptr;
    m_versionsFor.clear();
    m_versions.clear();
    m_versionsTask.reset();
    emit instanceChanged();
    emit versionsChanged();
    emit changed();
}

PackProfile* InstanceComponents::profile() const
{
    auto* inst = m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr;
    // A list that could not be read is no list at all: nothing here may act on it as if it were empty.
    PackProfile* list = inst ? inst->getPackProfile() : nullptr;
    return list && list->isLoaded() ? list : nullptr;
}

// The list is read from disk the first time it is asked for, and followed from then on.
void InstanceComponents::watch()
{
    auto* inst = m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr;
    PackProfile* list = inst ? inst->getPackProfile() : nullptr;
    if (!list || list == m_watched)
        return;
    m_watched = list;
    // The library does not open an instance's component list; the classic window does when it opens one.
    if (!inst->loadedPackProfile())
        return;
    // Reads the descriptions already on this PC, so the rows can say what each one allows.
    if (m_item && !m_item->running() && !m_item->launching() && !list->getCurrentTask())
        list->resolve(Net::Mode::Offline);
    connect(list, &QAbstractItemModel::modelReset, this, &InstanceComponents::changed);
    connect(list, &QAbstractItemModel::rowsInserted, this, &InstanceComponents::changed);
    connect(list, &QAbstractItemModel::rowsRemoved, this, &InstanceComponents::changed);
    connect(list, &QAbstractItemModel::rowsMoved, this, &InstanceComponents::changed);
    connect(list, &QAbstractItemModel::dataChanged, this, &InstanceComponents::changed);
}

QVariantList InstanceComponents::all() const
{
    const_cast<InstanceComponents*>(this)->watch();
    QVariantList out;
    PackProfile* list = profile();
    if (!list)
        return out;
    for (int row = 0; row < list->rowCount(); row++) {
        const ComponentPtr component = list->getComponent(static_cast<size_t>(row));
        if (!component)
            continue;
        // Until its description has been read, the component itself reports that as a problem. It is not one.
        const bool loaded = component->getVersionFile() != nullptr;
        QString problem;
        if (loaded && component->getProblemSeverity() != ProblemSeverity::None) {
            const auto problems = component->getProblems();
            problem = problems.isEmpty() ? tr("Something is wrong with this component.") : problems.first().m_description;
        }
        out.append(QVariantMap{ { "uid", component->getID() },
                                { "name", component->getName() },
                                { "version", component->getVersion() },
                                { "enabled", component->isEnabled() },
                                { "custom", component->isCustom() },
                                { "canDisable", component->canBeDisabled() },
                                { "canMove", component->isMoveable() },
                                { "canRemove", component->isRemovable() },
                                { "canCustomize", component->isCustomizable() },
                                { "canRevert", component->isRevertible() },
                                { "canChangeVersion", component->isVersionChangeable(false) },
                                { "loaded", loaded },
                                { "problem", problem } });
    }
    return out;
}

int InstanceComponents::rowOf(const QString& uid) const
{
    PackProfile* list = profile();
    if (!list)
        return -1;
    for (int row = 0; row < list->rowCount(); row++) {
        const ComponentPtr component = list->getComponent(static_cast<size_t>(row));
        if (component && component->getID() == uid)
            return row;
    }
    return -1;
}

// Nothing here may change under a running game: it is what the game was started from.
bool InstanceComponents::locked() const
{
    if (!m_item || !profile())
        return true;
    if (m_item->running() || m_item->launching()) {
        say(QStringLiteral("warning"), tr("Close the game first"), tr("The components cannot change while Minecraft is open."));
        return true;
    }
    return false;
}

void InstanceComponents::afterChange()
{
    if (PackProfile* list = profile())
        list->saveNow();
    if (m_item)
        m_item->refreshDetails(true);
    emit changed();
}

void InstanceComponents::readVersions()
{
    QVariantList out;
    PackProfile* list = profile();
    const ComponentPtr component = list ? list->getComponent(m_versionsFor) : nullptr;
    const auto versions = component ? component->getVersionList() : nullptr;
    if (versions && versions->isLoaded()) {
        const QString game = list->getComponentVersion(kGame);
        QList<Meta::Version::Ptr> fitting;
        for (const Meta::Version::Ptr& version : versions->versions()) {
            if (m_versionsFor == kGame || fitsGame(version, game))
                fitting.append(version);
        }
        std::stable_sort(fitting.begin(), fitting.end(), [](const Meta::Version::Ptr& a, const Meta::Version::Ptr& b) { return a->rawTime() > b->rawTime(); });
        for (const Meta::Version::Ptr& version : fitting)
            out.append(QVariantMap{ { "version", version->version() }, { "recommended", version->isRecommended() } });
    }
    m_versions = out;
}

void InstanceComponents::wantVersions(const QString& uid)
{
    m_versionsFor = uid;
    m_versions.clear();
    m_versionsTask.reset();
    PackProfile* list = profile();
    const ComponentPtr component = list ? list->getComponent(uid) : nullptr;
    const auto versions = component ? component->getVersionList() : nullptr;
    if (!versions) {
        emit versionsChanged();
        return;
    }
    if (versions->isLoaded()) {
        readVersions();
        emit versionsChanged();
        return;
    }
    m_versionsTask = versions->loadTask(Net::Mode::Online);
    Task* raw = m_versionsTask.get();
    connect(raw, &Task::finished, this, [this, raw, uid] {
        // Another component was asked about meanwhile.
        if (m_versionsTask.get() != raw || m_versionsFor != uid)
            return;
        m_versionsTask.reset();
        readVersions();
        emit versionsChanged();
    });
    emit versionsChanged();
    if (!raw->isRunning())
        raw->start();
}

void InstanceComponents::setVersion(const QString& uid, const QString& version)
{
    if (locked() || version.isEmpty())
        return;
    PackProfile* list = profile();
    const ComponentPtr component = list->getComponent(uid);
    if (!component || component->getVersion() == version)
        return;
    const bool game = uid == kGame;
    if (game && m_item->instance()) {
        // The same two steps the classic page takes: the Java picked for the old version
        // may not fit the new one, and a pinned version is no longer "the newest".
        SettingsObject* settings = m_item->instance()->settings();
        if (APPLICATION->settings()->get("AutomaticJavaSwitch").toBool() && settings->get("AutomaticJava").toBool() &&
            settings->get("OverrideJavaLocation").toBool()) {
            settings->set("OverrideJavaLocation", false);
            settings->set("JavaPath", QString());
        }
        if (settings->get("UseLatestMinecraftVersion").toBool())
            settings->set("UseLatestMinecraftVersion", false);
    }
    if (!list->setComponentVersion(uid, version, game)) {
        say(QStringLiteral("warning"), tr("%1 stays on %2").arg(component->getName(), component->getVersion()),
            tr("A customized component keeps its version. Revert it first."));
        return;
    }
    list->resolve(Net::Mode::Online);
    afterChange();
}

void InstanceComponents::setEnabled(const QString& uid, bool on)
{
    if (locked())
        return;
    const ComponentPtr component = profile()->getComponent(uid);
    if (!component || !component->canBeDisabled() || component->isEnabled() == on)
        return;
    component->setEnabled(on);
    afterChange();
}

void InstanceComponents::move(const QString& uid, bool up)
{
    const int row = locked() ? -1 : rowOf(uid);
    if (row < 0)
        return;
    try {
        profile()->move(row, up ? PackProfile::MoveUp : PackProfile::MoveDown);
    } catch (const Exception& e) {
        say(QStringLiteral("warning"), tr("That component cannot move"), e.cause());
        return;
    }
    afterChange();
}

void InstanceComponents::remove(const QString& uid)
{
    const int row = locked() ? -1 : rowOf(uid);
    if (row < 0)
        return;
    const QString name = profile()->getComponent(static_cast<size_t>(row))->getName();
    if (!profile()->remove(row)) {
        say(QStringLiteral("warning"), tr("%1 could not be removed").arg(name), tr("Its file is still in the instance folder."));
        return;
    }
    profile()->reload(Net::Mode::Offline);
    afterChange();
}

void InstanceComponents::customize(const QString& uid)
{
    const int row = locked() ? -1 : rowOf(uid);
    if (row < 0)
        return;
    const ComponentPtr component = profile()->getComponent(static_cast<size_t>(row));
    // The description has to be on disk before a copy of it can be made.
    if (!component->getVersionFile() || !profile()->customize(row)) {
        say(QStringLiteral("warning"), tr("%1 cannot be customized yet").arg(component->getName()),
            tr("Its description has not been downloaded. Start the instance once, or try again in a moment."));
        return;
    }
    afterChange();
}

void InstanceComponents::revert(const QString& uid)
{
    const int row = locked() ? -1 : rowOf(uid);
    if (row < 0)
        return;
    const QString name = profile()->getComponent(static_cast<size_t>(row))->getName();
    if (!profile()->revertToBase(row)) {
        say(QStringLiteral("warning"), tr("%1 could not be reverted").arg(name));
        return;
    }
    profile()->resolve(Net::Mode::Online);
    afterChange();
}

void InstanceComponents::edit(const QString& uid)
{
    PackProfile* list = profile();
    const ComponentPtr component = list ? list->getComponent(uid) : nullptr;
    if (!component || !component->isCustom())
        return;
    const QString file = component->getFilename();
    if (!QFileInfo::exists(file)) {
        say(QStringLiteral("warning"), tr("The file of %1 is missing").arg(component->getName()), QDir::toNativeSeparators(file));
        return;
    }
    if (scripted()) {
        qInfo() << "Scripted run, not opening an editor for" << file;
        return;
    }
    if (!APPLICATION->openJsonEditor(file))
        say(QStringLiteral("warning"), tr("No editor opened"), tr("Choose a text editor under Settings, General, and try again."));
}

void InstanceComponents::add(const QString& what)
{
    if (scripted() || locked())
        return;
    QStringList files;
    if (what == QLatin1String("customJar")) {
        const QString file = QFileDialog::getOpenFileName(nullptr, tr("Choose a replacement for minecraft.jar"), QString(), tr("Jar files (*.jar)"));
        if (!file.isEmpty())
            files.append(file);
    } else if (what == QLatin1String("agent")) {
        files = QFileDialog::getOpenFileNames(nullptr, tr("Choose Java agents"), QString(), tr("Java agents (*.jar)"));
    } else if (what == QLatin1String("jarMod")) {
        files = QFileDialog::getOpenFileNames(nullptr, tr("Choose jar mods"), QString(), tr("Jar mods (*.zip *.jar)"));
    } else if (what == QLatin1String("component")) {
        files = QFileDialog::getOpenFileNames(nullptr, tr("Choose component files"), QString(), tr("Components (*.json)"));
    }
    if (!files.isEmpty())
        addFiles(what, files);
}

void InstanceComponents::addFiles(const QString& what, const QStringList& files)
{
    if (files.isEmpty() || locked())
        return;
    PackProfile* list = profile();
    if (what == QLatin1String("customJar")) {
        list->installCustomJar(files.first());
    } else if (what == QLatin1String("agent")) {
        list->installAgents(files);
    } else if (what == QLatin1String("jarMod")) {
        list->installJarMods(files);
    } else if (what == QLatin1String("component")) {
        if (!list->installComponents(files))
            say(QStringLiteral("warning"), tr("Some component files were not added"), tr("They are not component descriptions the launcher can read."));
    } else {
        return;
    }
    afterChange();
}

QString InstanceComponents::uidProblem(const QString& uid, const QStringList& taken)
{
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]*$"));
    if (uid.isEmpty())
        return tr("The component needs an id, such as org.example.patch.");
    if (!allowed.match(uid).hasMatch())
        return tr("An id holds letters, digits, dots, dashes and underscores, and starts with a letter or digit.");
    if (taken.contains(uid))
        return tr("This instance already has a component with that id.");
    return {};
}

QString InstanceComponents::addEmpty(const QString& uid, const QString& name)
{
    PackProfile* list = profile();
    if (!list)
        return tr("This instance has no component list.");
    QStringList taken;
    for (int row = 0; row < list->rowCount(); row++) {
        if (const ComponentPtr component = list->getComponent(static_cast<size_t>(row)))
            taken.append(component->getID());
    }
    const QString cleanUid = uid.trimmed();
    const QString cleanName = name.trimmed();
    const QString problem = uidProblem(cleanUid, taken);
    if (!problem.isEmpty())
        return problem;
    if (cleanName.isEmpty())
        return tr("The component needs a name.");
    if (locked())
        return tr("Close the game first.");
    if (!list->installEmpty(cleanUid, cleanName))
        return tr("The component's file could not be written.");
    afterChange();
    return {};
}

}  // namespace Portal
