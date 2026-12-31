// SPDX-License-Identifier: GPL-3.0-only
#include "OnboardingImport.h"

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QThreadPool>
#include <QtConcurrentRun>

#include <algorithm>
#include <memory>

#include "ActivityLedger.h"
#include "Application.h"
#include "InstanceList.h"
#include "InstanceTask.h"
#include "icons/IconList.h"
#include "modplatform/import_launchers/LauncherImportTask.h"
#include "modplatform/import_launchers/LauncherScanner.h"
#include "onboarding/ImportCopy.h"
#include "onboarding/ImportMarks.h"
#include "settings/SettingsObject.h"
#include "portalaccount/PlayLedger.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

QColor tintFor(const QString& id)
{
    static const QHash<QString, QString> tints = {
        { "prism", "#7aa8ff" },     { "multimc", "#9db0cf" },  { "polymc", "#c39bff" },     { "modrinth", "#4fe0a0" },
        { "curseforge", "#ff8a6b" }, { "mojang", "#b7e34a" },   { "gdlauncher", "#ffd166" }, { "atlauncher", "#56d4f0" },
        { "xmcl", "#8fd3ff" },      { "technic", "#ff9ec4" },
    };
    return QColor(tints.value(id, QStringLiteral("#b46cff")));
}

// The launcher's own icon, read from its program and kept as a picture in the data folder's
// cache, so the list can show it like any other image. Empty when the program is not found.
QUrl markFor(const QString& id, const QString& folder)
{
    const QStringList programs = Onboarding::programCandidates(id, folder, Onboarding::Places::ofThisPc(), OnboardingImport::scriptedScan());
    for (const QString& program : programs) {
        const QFileInfo info(program);
        if (!info.isFile())
            continue;
        const QPixmap icon = QFileIconProvider().icon(info).pixmap(QSize(64, 64));
        if (icon.isNull())
            continue;
        const QString path = QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("cache/marks/%1.png").arg(id));
        QDir().mkpath(QFileInfo(path).absolutePath());
        if (!icon.toImage().save(path, "PNG"))
            return {};
        // A new query each time, so a picture left from an earlier run is never shown from the cache.
        QUrl url = QUrl::fromLocalFile(path);
        url.setQuery(QString::number(info.lastModified().toSecsSinceEpoch()));
        return url;
    }
    return {};
}

bool sameDrive(const QString& a, const QString& b)
{
    return QStorageInfo(a).rootPath().compare(QStorageInfo(b).rootPath(), Qt::CaseInsensitive) == 0;
}

}  // namespace

// ---------------------------------------------------------------- items

void ImportCandidateItem::setSelected(bool on)
{
    if (m_selected == on)
        return;
    m_selected = on;
    emit selectedChanged();
}

Onboarding::ImportCandidate ImportCandidateItem::remembered() const
{
    Onboarding::ImportCandidate now = m_data;
    now.selected = m_selected;
    now.done = m_status == QLatin1String("done");
    return now;
}

void ImportCandidateItem::setState(const QString& status, double progress, const QString& error)
{
    const bool moved = m_status != status || m_error != error;
    m_status = status;
    m_progress = progress;
    m_error = error;
    if (moved)
        emit statusChanged();
    emit progressChanged();
}

ImportLauncherItem::ImportLauncherItem(const Onboarding::ImportGroup& group, QObject* parent)
    : QObject(parent),
      m_id(group.id),
      m_name(group.name),
      m_folder(group.folder),
      m_place(Onboarding::shortPlace(group.folder, Onboarding::Places::ofThisPc())),
      m_mark(markFor(group.id, group.folder)),
      m_tint(tintFor(group.id))
{
    for (const Onboarding::ImportCandidate& candidate : group.instances) {
        auto* item = new ImportCandidateItem(candidate, this);
        connect(item, &ImportCandidateItem::selectedChanged, this, &ImportLauncherItem::changed);
        connect(item, &ImportCandidateItem::statusChanged, this, &ImportLauncherItem::changed);
        m_items.append(item);
    }
}

QVariantList ImportLauncherItem::instances() const
{
    QVariantList out;
    for (ImportCandidateItem* item : m_items)
        out.append(QVariant::fromValue<QObject*>(item));
    return out;
}

int ImportLauncherItem::selectedCount() const
{
    return static_cast<int>(std::count_if(m_items.begin(), m_items.end(), [](const ImportCandidateItem* i) { return i->selected(); }));
}

double ImportLauncherItem::selectedBytes() const
{
    double sum = 0;
    for (const ImportCandidateItem* item : m_items)
        sum += item->selected() ? item->bytes() : 0;
    return sum;
}

double ImportLauncherItem::totalBytes() const
{
    double sum = 0;
    for (const ImportCandidateItem* item : m_items)
        sum += item->bytes();
    return sum;
}

int ImportLauncherItem::doneCount() const
{
    return static_cast<int>(
        std::count_if(m_items.begin(), m_items.end(), [](const ImportCandidateItem* i) { return i->selected() && i->status() == QLatin1String("done"); }));
}

int ImportLauncherItem::offeredCount() const
{
    return static_cast<int>(
        std::count_if(m_items.begin(), m_items.end(), [](const ImportCandidateItem* i) { return i->selected() || i->status() != QLatin1String("done"); }));
}

// ---------------------------------------------------------------- the controller

OnboardingImport::OnboardingImport(QObject* parent) : QObject(parent)
{
    connect(&m_watcher, &QFutureWatcher<Scanned>::finished, this, [this] {
        adopt(m_watcher.result());
        m_scanning = false;
        emit launchersChanged();
        emit selectionChanged();
        emit stateChanged();
        emit progressChanged();
        if (m_rescan) {
            m_rescan = false;
            scan();
        }
    });
}

bool OnboardingImport::scriptedScan()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

QStringList OnboardingImport::overrideRoots()
{
#ifdef LAUNCHER_UI_DRIVER
    // Only a build with the scripted driver honours this, so a released launcher
    // always looks in the usual places and nowhere else.
    const QString roots = qEnvironmentVariable("PORTAL_IMPORT_ROOTS");
    if (!roots.isEmpty())
        return roots.split(QDir::listSeparator(), Qt::SkipEmptyParts);
#endif
    return {};
}

int OnboardingImport::candidateCount() const
{
    int n = 0;
    for (const ImportLauncherItem* l : m_launchers)
        n += static_cast<int>(l->items().size());
    return n;
}

int OnboardingImport::selectedCount() const
{
    int n = 0;
    for (const ImportLauncherItem* l : m_launchers)
        n += l->selectedCount();
    return n;
}

double OnboardingImport::selectedBytes() const
{
    double sum = 0;
    for (const ImportLauncherItem* l : m_launchers)
        sum += l->selectedBytes();
    return sum;
}

// What the chosen instances would take here: everything, less what linking
// stores only once.
double OnboardingImport::copyBytes() const
{
    double sum = 0;
    for (const ImportLauncherItem* l : m_launchers) {
        for (const ImportCandidateItem* item : l->items()) {
            if (!item->selected())
                continue;
            const auto& data = item->data();
            sum += static_cast<double>(data.bytes - (m_linkShared && data.sameDrive ? data.sharedBytes : 0));
        }
    }
    return sum;
}

bool OnboardingImport::linkAvailable() const
{
    for (const ImportLauncherItem* l : m_launchers) {
        for (const ImportCandidateItem* item : l->items()) {
            if (item->data().sameDrive && item->data().sharedBytes > 0)
                return true;
        }
    }
    return false;
}

void OnboardingImport::setLinkShared(bool on)
{
    if (m_linkShared == on || m_state == QLatin1String("running"))
        return;
    m_linkShared = on;
    emit selectionChanged();
}

OnboardingImport::Scanned OnboardingImport::scanNow(const QStringList& extras, const QStringList& own, const QString& instanceDir, bool defaults,
                                                    const QStringList& roots, const QString& lookedIn)
{
    Scanned out;
    QList<LauncherImport::FoundInstance> found;
    if (defaults)
        found = LauncherImport::scanDefaultLocations();
    for (const QString& path : roots + extras) {
        const QList<LauncherImport::FoundInstance> here = LauncherImport::scanPath(path);
        if (path == lookedIn)
            out.nothingThere = Onboarding::withoutInside(here, own).isEmpty();
        for (const auto& inst : here)
            LauncherImport::addUnique(found, inst);
    }
    found = Onboarding::withoutInside(found, own);

    out.groups = Onboarding::groupFound(found);
    for (Onboarding::ImportGroup& group : out.groups) {
        for (Onboarding::ImportCandidate& candidate : group.instances) {
            const auto& inst = candidate.found;
            const QString from = inst.isMultiMCFormat() ? inst.instanceDir : inst.gameDir;
            const Onboarding::TreeSize size = Onboarding::measureTree(from, LauncherImportTask::excludesFor(inst), inst.isMultiMCFormat());
            candidate.bytes = size.bytes;
            candidate.sharedBytes = size.shared;
            candidate.sameDrive = sameDrive(from, instanceDir);
        }
    }
    out.freeBytes = QStorageInfo(instanceDir).bytesAvailable();
    return out;
}

void OnboardingImport::scan()
{
    if (m_state == QLatin1String("running"))
        return;
    if (m_scanning) {
        m_rescan = true;
        return;
    }
    m_scanning = true;
    m_emptyFolder.clear();
    emit launchersChanged();

    const QStringList extras = APPLICATION->settings()->get("ImportLauncherPaths").toString().split(';', Qt::SkipEmptyParts);
    const QString instanceDir = APPLICATION->instances()->primaryDir();
    QStringList own = APPLICATION->instances()->instanceDirs();
    own << APPLICATION->dataRoot();
    // A scripted run looks only where it is told to.
    const bool defaults = !scriptedScan();
    const QStringList roots = overrideRoots();
    const QString lookedIn = m_lookFolder;
    m_watcher.setFuture(QtConcurrent::run(QThreadPool::globalInstance(), [extras, own, instanceDir, defaults, roots, lookedIn] {
        return scanNow(extras, own, instanceDir, defaults, roots, lookedIn);
    }));
}

void OnboardingImport::adopt(const Scanned& scanned)
{
    // Everything is found again, also what was unticked or came in already: that is not to be done over.
    putBack();
    QList<Onboarding::ImportCandidate> before;
    for (const ImportLauncherItem* launcher : std::as_const(m_launchers)) {
        for (const ImportCandidateItem* item : launcher->items())
            before.append(item->remembered());
    }
    QList<Onboarding::ImportGroup> groups = scanned.groups;
    Onboarding::keepChoices(groups, before);

    qDeleteAll(m_launchers);
    m_launchers.clear();
    m_launcherList.clear();
    for (const Onboarding::ImportGroup& group : std::as_const(groups)) {
        auto* launcher = new ImportLauncherItem(group, this);
        connect(launcher, &ImportLauncherItem::changed, this, &OnboardingImport::selectionChanged);
        m_launchers.append(launcher);
        m_launcherList.append(QVariant::fromValue<QObject*>(launcher));
    }
    m_notFound = Onboarding::launchersNotFound(scanned.groups);
    m_freeBytes = scanned.freeBytes;
    // Another folder was asked for meanwhile: the look for that one is still to come.
    if (!m_rescan) {
        if (scanned.nothingThere)
            m_emptyFolder = Onboarding::shortPlace(m_lookFolder, Onboarding::Places::ofThisPc());
        m_lookFolder.clear();
    }
    m_state = QStringLiteral("idle");
    m_progress = 0;
    m_current.clear();
    m_result = jsNull();
}

void OnboardingImport::putBack()
{
    for (ImportLauncherItem* launcher : std::as_const(m_launchers)) {
        for (ImportCandidateItem* item : launcher->items()) {
            if (item->status() == QLatin1String("failed")) {
                item->setState(QString());
            } else if (item->status() == QLatin1String("done")) {
                // Neither counted nor copied again.
                item->setSelected(false);
                // Deleted from the library since: it can be brought in once more.
                const QString id = item->data().madeId;
                if (!id.isEmpty() && !APPLICATION->instances()->getInstanceById(id))
                    item->setState(QString());
            }
        }
    }
}

void OnboardingImport::reset()
{
    if (m_state == QLatin1String("running"))
        return;
    putBack();
    m_state = QStringLiteral("idle");
    m_progress = 0;
    m_current.clear();
    m_result = jsNull();
    emit stateChanged();
    emit progressChanged();
}

void OnboardingImport::lookElsewhere()
{
    // A scripted run has nobody to answer a folder picker.
    if (scriptedScan())
        return;
    const QString folder = QFileDialog::getExistingDirectory(nullptr, tr("Where is the other launcher?"), QDir::homePath());
    lookIn(folder);
}

void OnboardingImport::lookIn(const QString& folder)
{
    if (folder.isEmpty())
        return;
    QStringList paths = APPLICATION->settings()->get("ImportLauncherPaths").toString().split(';', Qt::SkipEmptyParts);
    if (!paths.contains(folder)) {
        paths << folder;
        APPLICATION->settings()->set("ImportLauncherPaths", paths.join(';'));
    }
    m_lookFolder = folder;
    scan();
}

void OnboardingImport::setLauncherSelected(QObject* launcher, bool on)
{
    auto* item = qobject_cast<ImportLauncherItem*>(launcher);
    if (!item || m_state == QLatin1String("running"))
        return;
    for (ImportCandidateItem* candidate : item->items()) {
        if (candidate->status().isEmpty())
            candidate->setSelected(on);
    }
}

ImportCandidateItem* OnboardingImport::itemAt(int index) const
{
    return index >= 0 && index < m_queue.size() ? m_queue.at(index) : nullptr;
}

void OnboardingImport::importSelected()
{
    // A look still under way replaces every item when it lands, so the run waits for it.
    if (m_state == QLatin1String("running") || m_scanning)
        return;
    m_queue.clear();
    m_totalBytes = 0;
    for (ImportLauncherItem* launcher : m_launchers) {
        for (ImportCandidateItem* item : launcher->items()) {
            if (item->selected() && item->status() != QLatin1String("done")) {
                item->setState(QStringLiteral("waiting"));
                m_queue.append(item);
                m_totalBytes += item->bytes();
            }
        }
    }
    if (m_queue.isEmpty())
        return;
    m_startedAt = QDateTime::currentMSecsSinceEpoch();
    m_at = 0;
    m_doneBytes = 0;
    m_stored = 0;
    m_linked = 0;
    m_cancelling = false;
    m_result = jsNull();
    m_progress = 0;
    m_state = QStringLiteral("running");
    emit stateChanged();
    emit progressChanged();
    next();
}

void OnboardingImport::next()
{
    if (m_cancelling || m_at >= m_queue.size()) {
        finishRun();
        return;
    }
    ImportCandidateItem* item = itemAt(m_at);
    const LauncherImport::FoundInstance& found = item->data().found;
    item->setState(QStringLiteral("copying"), 0);
    m_current = item->name();
    emit stateChanged();

    auto* import = new LauncherImportTask(found);
    // The name the player gave it, as it was: the version is shown beside it everywhere already.
    import->setOriginalName(found.name, found.mcVersion);
    import->setName(found.name);
    QString icon = QStringLiteral("default");
    if (!found.iconPath.isEmpty() && QFileInfo::exists(found.iconPath)) {
        const QString key = Onboarding::iconKeyFor(found);
        APPLICATION->icons()->installIcon(found.iconPath, key + QLatin1Char('.') + QFileInfo(found.iconPath).suffix());
        icon = key;
    }
    import->setIcon(icon);
    import->setLinkShared(m_linkShared && item->data().sameDrive);

    Task* staged = APPLICATION->instances()->wrapInstanceTask(import);
    m_task = staged;
    m_importTask = import;

    connect(staged, &Task::progress, this, [this, item](qint64 current, qint64 total) {
        const double fraction = total > 0 ? std::clamp(static_cast<double>(current) / static_cast<double>(total), 0.0, 1.0) : 0.0;
        item->setState(QStringLiteral("copying"), fraction);
        m_progress = m_totalBytes > 0 ? std::min(1.0, (m_doneBytes + item->bytes() * fraction) / m_totalBytes) : 0.0;
        emit progressChanged();
    });
    // The instance list names what it made as it commits it, right before the task says it succeeded.
    auto made = std::make_shared<QString>();
    connect(APPLICATION->instances(), &InstanceList::instanceSelectRequest, staged, [made](const QString& id) { *made = id; });
    connect(staged, &Task::succeeded, this, [this, item, made] {
        if (m_importTask) {
            m_stored += m_importTask->storedBytes();
            m_linked += m_importTask->linkedBytes();
        }
        item->setMadeId(*made);
        item->setState(QStringLiteral("done"), 1);
        m_doneBytes += item->bytes();
        m_at++;
        next();
    });
    connect(staged, &Task::failed, this, [this, item](const QString& reason) {
        item->setState(QStringLiteral("failed"), 0, reason);
        PortalAccount::PlayLedger::failed(QStringLiteral("import"));
        m_doneBytes += item->bytes();
        m_at++;
        next();
    });
    connect(staged, &Task::aborted, this, [this, item] {
        // Stopped by the person: this one never came in, and neither will the rest.
        item->setState(QString());
        m_cancelling = true;
        next();
    });
    connect(staged, &Task::finished, staged, &QObject::deleteLater);
    if (Activity* activity = Activity::current())
        activity->track(staged, QStringLiteral("create"), tr("Importing %1").arg(item->name()));
    staged->start();
}

void OnboardingImport::cancelImport()
{
    if (m_state != QLatin1String("running") || m_cancelling)
        return;
    m_cancelling = true;
    for (int i = m_at + 1; i < m_queue.size(); i++)
        m_queue.at(i)->setState(QString());
    if (m_task)
        m_task->abort();
    else
        finishRun();
}

void OnboardingImport::finishRun()
{
    for (ImportCandidateItem* item : std::as_const(m_queue)) {
        if (item->status() == QLatin1String("waiting"))
            item->setState(QString());
    }
    int imported = 0;
    QVariantList failed;
    for (const ImportCandidateItem* item : std::as_const(m_queue)) {
        if (item->status() == QLatin1String("done"))
            imported++;
        else if (item->status() == QLatin1String("failed"))
            failed.append(QVariantMap{ { "name", item->name() }, { "reason", item->error() } });
    }
    m_current.clear();
    m_task.clear();
    m_importTask.clear();
    if (m_cancelling && imported == 0 && failed.isEmpty()) {
        // Stopped before anything came in: back where it started.
        m_state = QStringLiteral("idle");
        m_progress = 0;
    } else {
        m_state = QStringLiteral("done");
        m_progress = 1;
        m_result = QVariantMap{ { "imported", imported },
                                { "bytes", static_cast<double>(m_stored) },
                                { "linked", static_cast<double>(m_linked) },
                                { "stopped", m_cancelling },
                                { "failed", failed } };
    }
    m_cancelling = false;
    emit stateChanged();
    emit progressChanged();
    if (imported > 0) {
        PortalAccount::PlayLedger::count(QStringLiteral("import.done"));
        emit this->imported(imported);
    }
}

}  // namespace Portal
