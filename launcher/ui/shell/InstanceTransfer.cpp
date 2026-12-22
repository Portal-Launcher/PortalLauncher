// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceTransfer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLocale>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrentRun>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "DesktopServices.h"
#include "ExportSecrets.h"
#include "FileSystem.h"
#include "InstanceCopyPrefs.h"
#include "InstanceCopyTask.h"
#include "InstanceExportFiles.h"
#include "InstanceGoodSets.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "ShellLibrary.h"
#include "ShellNotice.h"
#include "archive/ExportToZipTask.h"
#include "minecraft/Component.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/InstanceReady.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/VersionFile.h"
#include "modplatform/flame/FlamePackExportTask.h"
#include "modplatform/modrinth/ModrinthPackExportTask.h"
#include "palette/ExportRules.h"
#include "settings/SettingsObject.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

// A scripted run must not open a file dialog.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

bool flag(const QVariantMap& options, const char* name, bool fallback)
{
    const QVariant value = options.value(QLatin1String(name));
    return value.isValid() ? value.toBool() : fallback;
}

}  // namespace

InstanceTransfer::InstanceTransfer(QObject* parent)
    : QObject(parent), m_files(new InstanceExportFiles(this)), m_secrets(new ExportSecrets(this))
{}

QObject* InstanceTransfer::secrets() const
{
    return m_secrets;
}

QObject* InstanceTransfer::files() const
{
    return m_files;
}

QObject* InstanceTransfer::instance() const
{
    return m_item;
}

void InstanceTransfer::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    m_item = item;
    forgetFiles();
    emit instanceChanged();
}

void InstanceTransfer::setBusy(const QString& busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

QVariantMap InstanceTransfer::exportDefaults() const
{
    BaseInstance* inst = m_item ? m_item->instance() : nullptr;
    if (!inst)
        return {};
    SettingsObject* settings = inst->settings();
    auto text = [settings](const char* key) { return settings->contains(QLatin1String(key)) ? settings->get(QLatin1String(key)).toString()
                                              : QString(); };
    QString name = text("ExportName");
    if (name.isEmpty())
        name = inst->name();
    QString version = text("ExportVersion");
    if (version.isEmpty())
        version = QStringLiteral("1.0.0");
    return QVariantMap{ { "name", name }, { "version", version }, { "summary", text("ExportSummary") },
                        { "author", text("ExportAuthor") } };
}

bool InstanceTransfer::curseForgeAllowed() const
{
    auto* inst = m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr;
    if (!inst)
        return false;
    PackProfile* profile = inst->loadedPackProfile();
    if (!profile)
        return false;
    const ComponentPtr game = profile->getComponent(QStringLiteral("net.minecraft"));
    return !(game && game->getVersionFile() && game->getVersionFile()->type == QLatin1String("snapshot"));
}

QString InstanceTransfer::freeCopyName(const QString& base, const QStringList& taken)
{
    const QSet<QString> used(taken.begin(), taken.end());
    QString name = tr("%1 (copy)").arg(base);
    for (int n = 2; used.contains(name); n++)
        name = tr("%1 (copy %2)").arg(base).arg(n);
    return name;
}

QString InstanceTransfer::copyName() const
{
    if (!m_item)
        return {};
    QStringList taken;
    if (Library* library = m_item->library()) {
        for (InstanceItem* item : library->instances())
            taken.append(item->name());
    }
    return freeCopyName(m_item->name(), taken);
}

void InstanceTransfer::run(const QString& what, Task* task, std::function<void(bool ok, const QString& reason)> then)
{
    m_task = task;
    m_progress = 0;
    m_stage.clear();
    emit progressChanged();
    setBusy(what);
    connect(task, &Task::progress, this, [this](qint64 current, qint64 total) {
        m_progress = total > 0 ? static_cast<double>(current) / static_cast<double>(total) : 0;
        emit progressChanged();
    });
    connect(task, &Task::status, this, [this](const QString& status) {
        m_stage = status;
        emit progressChanged();
    });
    connect(task, &Task::finished, this, [this, task, then = std::move(then)] {
        const bool ok = task->wasSuccessful();
        const QString reason = task->failReason();
        task->deleteLater();
        m_task.clear();
        setBusy(QString());
        then(ok, reason);
    });
    if (Activity* activity = Activity::current(); activity && m_item) {
        const QString name = m_item->name();
        activity->track(task, what, what == QLatin1String("copy") ? tr("Copying %1").arg(name) : tr("Exporting %1").arg(name),
                        m_item->instanceId());
    }
    task->start();
}

void sayWhatACopyShares(const QString& copyGameRoot, const QString& original)
{
    const QStringList shared = InstanceCopyTask::linkedFolders(copyGameRoot);
    if (!shared.isEmpty())
        say(QStringLiteral("warning"), QCoreApplication::translate("Portal::InstanceTransfer", "The copy shares folders with %1").arg(original),
            QCoreApplication::translate("Portal::InstanceTransfer", "Both use the same files there, because these folders are links: %1. A change in one changes the other.")
                .arg(QLocale().createSeparatedList(shared)));
}

void InstanceTransfer::duplicate(const QString& name, const QVariantMap& options)
{
    BaseInstance* inst = m_item ? m_item->instance() : nullptr;
    const QString clean = name.simplified();
    if (!inst || !m_busy.isEmpty() || clean.isEmpty())
        return;
    if (m_item->running() || m_item->launching()) {
        emit failed(tr("Close the game first. A copy made while Minecraft is writing its files can come out broken."));
        return;
    }

    InstanceCopyPrefs prefs;
    prefs.copySaves = flag(options, "worlds", true);
    prefs.keepPlaytime = flag(options, "playtime", true);
    prefs.copyGameOptions = flag(options, "settings", true);
    prefs.copyResourcePacks = flag(options, "resourcePacks", true);
    prefs.copyShaderPacks = flag(options, "shaderPacks", true);
    prefs.copyServers = flag(options, "servers", true);
    prefs.copyMods = flag(options, "mods", true);
    prefs.copyScreenshots = flag(options, "screenshots", true);

    auto* copy = new InstanceCopyTask(inst, prefs);
    copy->setName(clean);
    copy->setIcon(inst->iconKey());
    copy->setGroup(APPLICATION->instances()->getInstanceGroup(inst->id()));

    // The instance list names the copy as it commits it, right before the task says it succeeded.
    Task* staged = APPLICATION->instances()->wrapInstanceTask(copy);
    auto madeId = std::make_shared<QString>();
    connect(APPLICATION->instances(), &InstanceList::instanceSelectRequest, staged, [madeId](const QString& id) { *madeId = id; });
    QPointer<Library> guard(m_item->library());
    run(QStringLiteral("copy"), staged, [this, guard, madeId, original = inst->name()](bool ok, const QString& reason) {
        if (!ok) {
            emit failed(reason.isEmpty() ? tr("The copy was cancelled.") : reason);
            return;
        }
        if (madeId->isEmpty()) {
            emit copied(nullptr);
            return;
        }
        // The copy task takes the whole folder. The sets kept for "go back" are hard links in the
        // original and would be full files in the copy, which has not been played yet anyway.
        if (BaseInstance* made = APPLICATION->instances()->getInstanceById(*madeId)) {
            const QString sets = GoodSets::rootFor(made->instanceRoot());
            (void)QtConcurrent::run([sets] { QDir(sets).removeRecursively(); });
            sayWhatACopyShares(made->gameRoot(), original);
        }
        handOverCopy(guard, *madeId, 0);
    });
}

// The library hears about the new folder a moment after the task ends; the copy is waited for by its id.
void InstanceTransfer::handOverCopy(QPointer<Library> library, const QString& id, int tries)
{
    InstanceItem* made = library ? library->itemFor(id) : nullptr;
    if (made || !library || tries >= 30) {
        emit copied(made);
        return;
    }
    QTimer::singleShot(100, this, [this, library, id, tries] { handOverCopy(library, id, tries + 1); });
}

QString InstanceTransfer::suggestedFile(const QString& name, const QString& version, const QString& format)
{
    QString base = name.trimmed();
    // Characters a file name cannot hold.
    for (const QChar bad : QStringLiteral("\\/:*?\"<>|"))
        base.replace(bad, QLatin1Char('_'));
    if (base.isEmpty())
        base = QStringLiteral("instance");
    if (format != QLatin1String("zip") && !version.trimmed().isEmpty())
        base += QLatin1Char(' ') + version.trimmed();
    return withEnding(base, format);
}

QString InstanceTransfer::withEnding(const QString& file, const QString& format)
{
    const QString ending = format == QLatin1String("mrpack") ? QStringLiteral(".mrpack") : QStringLiteral(".zip");
    // Modrinth also reads a pack that is called .zip.
    if (file.endsWith(ending, Qt::CaseInsensitive) || (format == QLatin1String("mrpack") && file.endsWith(QLatin1String(".zip"),
                                                                                                          Qt::CaseInsensitive)))
        return file;
    return file + ending;
}

bool InstanceTransfer::isSettings(const QString& relativePath)
{
    const QString file = relativePath.toLower();
    return !file.contains(QLatin1Char('/')) && (file.startsWith(QLatin1String("options.txt")) || file == QLatin1String("optionsof.txt") ||
                                                file.startsWith(QLatin1String("servers.dat")));
}

bool InstanceTransfer::leftOut(const QString& relativePath, bool worlds, bool screenshots, bool settings)
{
    const QString path = relativePath.toLower();
    auto under = [&path](const char* folder) {
        const QLatin1String name(folder);
        return path == name || (path.startsWith(name) && path.size() > name.size() && path.at(name.size()) == QLatin1Char('/'));
    };
    for (const char* always : { "logs", "crash-reports", ".cache", ".fabric", ".quilt" }) {
        if (under(always))
            return true;
    }
    const QString file = path.mid(path.lastIndexOf(QLatin1Char('/')) + 1);
    if (file == QLatin1String(".ds_store") || file == QLatin1String("thumbs.db"))
        return true;
    if (!worlds && (under("saves") || under("backups")))
        return true;
    if (!screenshots && under("screenshots"))
        return true;
    if (!settings && isSettings(path))
        return true;
    return false;
}

bool InstanceTransfer::leftOutOfZip(const QString& relative, const QString& game, bool worlds, bool screenshots, bool settings)
{
    // Everything but what another PC has no use for.
    if (Export::staysHere(relative))
        return true;
    const QString half = game + QStringLiteral("/.portal-swap");
    if (relative == half || relative.startsWith(half + QLatin1Char('/')))
        return true;
    // The launcher's backups sit next to the game folder. The old mod files and options it keeps for undo
    // are no use on another PC; the world backups go along with the worlds.
    for (const char* undo : { "backups/good-sets", "backups/mod-updates", "backups/options", "backups/servers" }) {
        if (relative.startsWith(QLatin1String(undo)))
            return true;
    }
    if (!worlds && (relative == QLatin1String("backups") || relative.startsWith(QLatin1String("backups/"))))
        return true;
    if (relative == game || !relative.startsWith(game + QLatin1Char('/')))
        return false;
    return leftOut(relative.mid(game.size() + 1), worlds, screenshots, settings);
}

bool InstanceTransfer::leftOutOfPack(const QString& relative, bool worlds, bool screenshots, bool settings)
{
    // The pack formats describe mods by where they come from; the launcher's own notes about them stay behind.
    if (relative.endsWith(QLatin1String(".pw.toml")) || relative.contains(QLatin1String("/.index/")) || relative.endsWith(QLatin1String("/.index")))
        return true;
    return leftOut(relative, worlds, screenshots, settings);
}

void InstanceTransfer::forgetFiles()
{
    m_secrets->forget();
    if (m_filesFormat.isEmpty())
        return;
    m_filesFormat.clear();
    m_files->forget();
}

void InstanceTransfer::lookAtFiles(const QString& format)
{
    auto* inst = m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr;
    if (!inst || format == m_filesFormat)
        return;
    m_filesFormat = format;
    if (format == QLatin1String("zip")) {
        const QString game = QDir(inst->instanceRoot()).relativeFilePath(inst->gameRoot());
        m_files->look(inst->instanceRoot(), game, [game](const QString& path) { return leftOutOfZip(path, game, true, true, true); },
                      { QStringLiteral("instance.cfg"), QStringLiteral("mmc-pack.json") });
    } else {
        m_files->look(inst->gameRoot(), {}, [](const QString& path) { return leftOutOfPack(path, true, true, true); }, {});
    }
}

ExportSift::Ask InstanceTransfer::askFor(MinecraftInstance* inst, const QString& format, const QVariantMap& options) const
{
    const bool zip = format == QLatin1String("zip");
    const bool worlds = flag(options, "worlds", zip);
    const bool screenshots = flag(options, "screenshots", zip);
    const bool settings = flag(options, "settings", zip);
    // Only what was ticked for this very format counts: the two kinds of export start from different folders.
    const QStringList leaves = m_files->ready() && m_filesFormat == format ? m_files->leftOut() : QStringList();
    const QSet<QString> unticked(leaves.begin(), leaves.end());

    ExportSift::Ask ask;
    ask.included = m_secrets->included();
    if (zip) {
        const QDir root(inst->instanceRoot());
        const QString game = root.relativeFilePath(inst->gameRoot());
        ask.root = inst->instanceRoot();
        // Written anew for the export, with only the settings that travel.
        ask.made = { QStringLiteral("instance.cfg") };
        ask.excluded = [root, game, worlds, screenshots, settings, unticked](const QFileInfo& info) {
            const QString relative = root.relativeFilePath(info.absoluteFilePath());
            return leftOutOfZip(relative, game, worlds, screenshots, settings) || ExportTree::covers(unticked, relative);
        };
    } else {
        const QDir root(inst->gameRoot());
        ask.root = inst->gameRoot();
        ask.excluded = [root, worlds, screenshots, settings, unticked](const QFileInfo& info) {
            const QString relative = root.relativeFilePath(info.absoluteFilePath());
            return leftOutOfPack(relative, worlds, screenshots, settings) || ExportTree::covers(unticked, relative);
        };
    }
    return ask;
}

void InstanceTransfer::lookForSecrets(const QString& format, const QVariantMap& options)
{
    auto* inst = m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr;
    if (inst && m_busy.isEmpty())
        m_secrets->look(askFor(inst, format, options));
}

void InstanceTransfer::sift(const ExportSift::Ask& ask, std::function<void(const ExportSift::Answer& answer)> then)
{
    auto* task = new ExportSift::SiftTask(ask, m_secrets->memory());
    task->setParent(this);
    m_task = task;
    m_progress = 0;
    m_stage = tr("Looking for private files");
    emit progressChanged();
    setBusy(QStringLiteral("export"));
    const QPointer<InstanceItem> item(m_item);
    connect(task, &Task::finished, this, [this, task, item, inst = m_item->instance(), then = std::move(then)] {
        const bool ok = task->wasSuccessful();
        const ExportSift::Answer answer = task->takeAnswer();
        task->deleteLater();
        m_task.clear();
        setBusy(QString());
        // The instance went, or the page is on another one.
        if (!item || item != m_item || item->instance() != inst)
            return;
        if (!ok)
            emit failed(tr("The export was cancelled."));
        else if (!answer.listed)
            emit failed(tr("The instance folder could not be read."));
        else if (!m_secrets->agrees(answer))
            emit undecided();
        else
            then(answer);
    });
    task->start();
}

void InstanceTransfer::chooseFile(const QString& format)
{
    if (!m_item || scripted())
        return;
    const QVariantMap defaults = exportDefaults();
    const QString start = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                              .filePath(suggestedFile(defaults.value(QStringLiteral("name")).toString(),
                                                      defaults.value(QStringLiteral("version")).toString(), format));
    const QString filter = format == QLatin1String("mrpack") ? tr("Modrinth pack (*.mrpack *.zip)") : tr("Zip file (*.zip)");
    const QString instanceId = m_item->instanceId();
    const QString file = QFileDialog::getSaveFileName(nullptr, tr("Export %1").arg(m_item->name()), start, filter);
    // The dialog runs its own loop; the page may be on another instance by now.
    if (file.isEmpty() || !m_item || m_item->instanceId() != instanceId)
        return;
    emit fileChosen(format, withEnding(file, format));
}

void InstanceTransfer::exportTo(const QString& format, const QString& file, const QVariantMap& options)
{
    auto* inst = m_item ? dynamic_cast<MinecraftInstance*>(m_item->instance()) : nullptr;
    if (!inst || !m_busy.isEmpty() || file.isEmpty())
        return;
    const QString output = withEnding(file, format);
    const QString name = options.value(QStringLiteral("name")).toString().trimmed();
    const QString version = options.value(QStringLiteral("version")).toString().trimmed();
    const QString summary = options.value(QStringLiteral("summary")).toString().trimmed();
    const QString author = options.value(QStringLiteral("author")).toString().trimmed();
    const bool optionalFiles = flag(options, "optionalFiles", true);

    if (const QString held = InstanceReady::unsettled(inst); !held.isEmpty()) {
        emit failed(held);
        return;
    }
    // Nothing exchanges the files of this instance from the first look at them until the file is made.
    const auto reading = std::make_shared<FolderSwap::Reading>(inst->instanceRoot());
    const ExportSift::Ask ask = askFor(inst, format, options);
    auto finish = [this, output](const ExportSift::Answer& answer) {
        return [this, output, stayed = ExportSecrets::stayed(answer)](bool ok, const QString& reason) {
            if (ok)
                emit exported(output, stayed);
            else
                emit failed(reason.isEmpty() ? tr("The export was cancelled.") : reason);
        };
    };

    if (format == QLatin1String("zip")) {
        const std::optional<QHash<QString, QByteArray>> made = InstanceExportFiles::statsFiles(inst, flag(options, "playtime", true));
        if (!made) {
            emit failed(tr("The settings of %1 (instance.cfg) could not be read, so nothing was exported.").arg(inst->name()));
            return;
        }
        sift(ask, [this, output, finish, reading, stats = *made, root = inst->instanceRoot()](const ExportSift::Answer& answer) {
            auto* task = new MMCZip::ExportToZipTask(output, root, answer.files, QString(), true);
            task->keepUntilDone(reading);
            task->setExcludeFiles(stats.keys());
            for (auto it = stats.begin(); it != stats.end(); ++it)
                task->addExtraFile(it.key(), it.value());
            for (auto it = answer.instead.begin(); it != answer.instead.end(); ++it)
                task->addExtraFile(it.key(), it.value());
            run(QStringLiteral("export"), task, finish(answer));
        });
        return;
    }

    if (name.isEmpty() || version.isEmpty()) {
        emit failed(tr("A pack needs a name and a version."));
        return;
    }
    SettingsObject* remembered = inst->settings();
    remembered->set(QStringLiteral("ExportName"), name);
    remembered->set(QStringLiteral("ExportVersion"), version);
    remembered->set(QStringLiteral("ExportOptionalFiles"), optionalFiles);

    if (format == QLatin1String("mrpack")) {
        remembered->set(QStringLiteral("ExportSummary"), summary);
        sift(ask, [this, reading, name, version, summary, optionalFiles, inst, output, ask, finish](const ExportSift::Answer& answer) {
            auto* task = new ModrinthPackExportTask(name, version, summary, optionalFiles, inst, output, answer.filter(ask));
            task->setInstead(answer.instead);
            run(QStringLiteral("export"), task, finish(answer));
        });
        return;
    }
    if (format == QLatin1String("curseforge")) {
        if (!curseForgeAllowed()) {
            emit failed(tr("CurseForge packs cannot be made from a snapshot."));
            return;
        }
        remembered->set(QStringLiteral("ExportAuthor"), author);
        sift(ask, [this, reading, name, version, author, optionalFiles, inst, output, ask, finish](const ExportSift::Answer& answer) {
            FlamePackExportOptions pack;
            pack.name = name;
            pack.version = version;
            pack.author = author;
            pack.optionalFiles = optionalFiles;
            pack.instance = inst;
            pack.output = output;
            pack.filter = answer.filter(ask);
            pack.recommendedRAM = 0;
            pack.instead = answer.instead;
            run(QStringLiteral("export"), new FlamePackExportTask(std::move(pack)), finish(answer));
        });
        return;
    }
    emit failed(tr("Unknown export format."));
}

void InstanceTransfer::cancel()
{
    if (m_task)
        m_task->abort();
}

void InstanceTransfer::reveal(const QString& file)
{
    if (!scripted() && !file.isEmpty())
        DesktopServices::openPath(QFileInfo(file).absolutePath());
}

}  // namespace Portal
