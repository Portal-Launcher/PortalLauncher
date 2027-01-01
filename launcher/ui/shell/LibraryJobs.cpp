// SPDX-License-Identifier: GPL-3.0-only
#include "LibraryJobs.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "DesktopServices.h"
#include "ExportSecrets.h"
#include "FileSystem.h"
#include "InstanceExportFiles.h"
#include "InstanceItem.h"
#include "InstanceTransfer.h"
#include "PlayMods.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "ShellNotice.h"
#include "archive/ExportToZipTask.h"
#include "discover/DiscoverFetch.h"
#include "minecraft/FolderSwap.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/VersionFile.h"
#include "modplatform/flame/FlamePackExportTask.h"
#include "modplatform/modrinth/ModrinthPackExportTask.h"
#include "minecraft/InstanceReady.h"
#include "palette/ExportRules.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

// Copies a custom icon next to the instance so an exported zip carries it (ExportInstanceDialog.cpp).
void SaveIcon(BaseInstance* m_instance);

namespace Portal {

namespace {

bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

BaseInstance* instanceOf(QObject* object)
{
    auto* item = qobject_cast<InstanceItem*>(object);
    return item ? item->instance() : nullptr;
}

Export::Rules rulesOf(const QVariantMap& spec)
{
    Export::Rules rules;
    rules.format = spec.value(QStringLiteral("format"), QStringLiteral("zip")).toString();
    // A whole instance has everything; a pack is for other people.
    const bool whole = rules.format == QLatin1String("zip");
    rules.worlds = spec.value(QStringLiteral("worlds"), whole).toBool();
    rules.screenshots = spec.value(QStringLiteral("screenshots"), whole).toBool();
    rules.backups = spec.value(QStringLiteral("backups"), whole).toBool();
    rules.settings = spec.value(QStringLiteral("settings"), whole).toBool();
    return rules;
}

// The check the export tasks ask for every file: true leaves it out.
MMCZip::FilterFileFunction filterFor(const BaseInstance* instance, const Export::Rules& rules, const QSet<QString>& unticked)
{
    const QDir root(instance->instanceRoot());
    const QString game = root.relativeFilePath(instance->gameRoot());
    return [root, game, rules, unticked](const QFileInfo& file) {
        const QString path = root.relativeFilePath(file.absoluteFilePath());
        return Export::excluded(path, game, rules) || ExportTree::covers(unticked, path);
    };
}

QString filesKey(const BaseInstance* instance, const QString& format)
{
    return format + QLatin1Char('/') + instance->id();
}

}  // namespace

LibraryJobs::LibraryJobs(Library* library, App* app, QObject* parent)
    : QObject(parent), m_files(new InstanceExportFiles(this)), m_copier(new InstanceTransfer(this)), m_secrets(new ExportSecrets(this)), m_library(library), m_app(app)
{}

QObject* LibraryJobs::files() const
{
    return m_files;
}

QObject* LibraryJobs::copier() const
{
    return m_copier;
}

QObject* LibraryJobs::secrets() const
{
    return m_secrets;
}

QVariantMap LibraryJobs::serverMods() const
{
    QStringList left;
    QStringList unsure;
    for (const ModSides::Mod& mod : m_mods) {
        if (mod.side == Runtime::Side::Players)
            left.append(mod.name);
        else if (mod.side == Runtime::Side::Unknown)
            unsure.append(mod.name);
    }
    return { { "state", m_modsState }, { "left", left }, { "unsure", unsure } };
}

void LibraryJobs::lookAtMods(QObject* object)
{
    auto* instance = dynamic_cast<MinecraftInstance*>(instanceOf(object));
    if (!instance || m_modsFor == instance->id())
        return;
    m_modsFor = instance->id();
    m_modsState = QStringLiteral("reading");
    m_mods.clear();
    emit serverModsChanged();
    Discovery::offThread<QList<ModSides::Mod>>(
        this, [folder = instance->modsRoot(), loader = Runtime::loaderId(gameFactsOf(qobject_cast<InstanceItem*>(object)).loader)] { return ModSides::of(folder, loader); },
        [this, id = m_modsFor](const QList<ModSides::Mod>& mods) {
            if (m_modsFor != id)
                return;
            m_mods = mods;
            m_modsState = QStringLiteral("done");
            QStringList files;
            for (const ModSides::Mod& mod : mods) {
                if (mod.side == Runtime::Side::Players)
                    files.append(mod.fileName);
            }
            m_files->setPlayerMods(files);
            emit serverModsChanged();
        });
}

void LibraryJobs::forgetFiles()
{
    if (!m_modsFor.isEmpty()) {
        m_modsFor.clear();
        m_modsState.clear();
        m_mods.clear();
        m_files->setPlayerMods({});
        emit serverModsChanged();
    }
    m_secrets->forget();
    if (m_filesFor.isEmpty())
        return;
    m_filesFor.clear();
    m_files->forget();
}

void LibraryJobs::lookAtFiles(QObject* object, const QString& format)
{
    BaseInstance* instance = instanceOf(object);
    if (!instance || m_filesFor == filesKey(instance, format))
        return;
    m_filesFor = filesKey(instance, format);
    Export::Rules all;
    all.format = format;
    all.worlds = all.screenshots = all.backups = true;
    const QString game = QDir(instance->instanceRoot()).relativeFilePath(instance->gameRoot());
    if (format == QLatin1String("zip")) {
        m_files->look(instance->instanceRoot(), game, [game, all](const QString& path) { return Export::excluded(path, game, all); },
                      { QStringLiteral("instance.cfg"), QStringLiteral("mmc-pack.json") });
    } else {
        // A pack is made from the game folder alone.
        m_files->look(
            instance->gameRoot(), {},
            [game, all](const QString& path) { return Export::excluded(game + QLatin1Char('/') + path, game, all); }, {});
    }
}

QSet<QString> LibraryJobs::unticked(const BaseInstance* instance, const QString& format) const
{
    QSet<QString> out;
    if (!m_files->ready() || m_filesFor != filesKey(instance, format))
        return out;
    const QString prefix = format == QLatin1String("zip")
                               ? QString()
                               : QDir(instance->instanceRoot()).relativeFilePath(instance->gameRoot()) + QLatin1Char('/');
    for (const QString& path : m_files->leftOut())
        out.insert(prefix + path);
    return out;
}

ExportSift::Ask LibraryJobs::askFor(const BaseInstance* instance, const QVariantMap& spec) const
{
    const Export::Rules rules = rulesOf(spec);
    const bool zip = rules.format == QLatin1String("zip");
    ExportSift::Ask ask;
    ask.root = zip ? instance->instanceRoot() : instance->gameRoot();
    ask.excluded = filterFor(instance, rules, unticked(instance, rules.format));
    // Written anew for the export, with only the settings that travel.
    if (zip)
        ask.made = { QStringLiteral("instance.cfg") };
    ask.included = m_secrets->included();
    return ask;
}

void LibraryJobs::lookForSecrets(QObject* object, const QVariantMap& spec)
{
    if (BaseInstance* instance = instanceOf(object); instance && !m_exporting)
        m_secrets->look(askFor(instance, spec));
}

void LibraryJobs::sift(const ExportSift::Ask& ask, BaseInstance* instance, const QString& name, std::function<void(const ExportSift::Answer& answer)> then)
{
    auto* task = new ExportSift::SiftTask(ask, m_secrets->memory());
    task->setParent(this);
    m_task = task;
    setStage(tr("Looking for private files"), -1);
    // Its library can lose the instance meanwhile.
    connect(task, &Task::finished, this, [this, task, name, id = instance->id(), instance, then = std::move(then)] {
        const bool ok = task->wasSuccessful();
        const ExportSift::Answer answer = task->takeAnswer();
        task->deleteLater();
        m_task = nullptr;
        if (ok && answer.listed && m_library->itemFor(id) && m_library->itemFor(id)->instance() == instance && m_secrets->agrees(answer)) {
            then(answer);
            return;
        }
        finish();
        if (!ok)
            // Stopped by the person: there is nothing to say.
            emit exportFailed(name, QString());
        else if (!answer.listed || !m_library->itemFor(id))
            emit exportFailed(name, tr("The instance's files could not be read."));
        else
            emit exportUndecided();
    });
    task->start();
}

QVariantMap LibraryJobs::exportDefaults(QObject* object) const
{
    BaseInstance* instance = instanceOf(object);
    if (!instance)
        return {};
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    SettingsObject* settings = instance->settings();

    // CurseForge takes no packs for snapshots, and only a Minecraft instance can become a pack at all.
    bool snapshot = false;
    PackProfile* profile = minecraft ? minecraft->loadedPackProfile() : nullptr;
    if (profile) {
        const auto component = profile->getComponent("net.minecraft");
        snapshot = component && component->getVersionFile() && component->getVersionFile()->type == "snapshot";
    }
    // A pack without its game version and loader would install as nothing in particular.
    const QString packWhy = !minecraft ? tr("Only a Minecraft instance can be made into a pack.")
                            : !profile ? tr("Its mmc-pack.json cannot be read, so the game version is not known.")
                                       : QString();
    QVariantList formats;
    formats.append(QVariantMap{ { "key", "zip" }, { "label", tr("Whole instance") }, { "available", true }, { "why", QString() } });
    formats.append(QVariantMap{ { "key", "mrpack" }, { "label", tr("Modrinth pack") }, { "available", packWhy.isEmpty() },
                                { "why", packWhy } });
    formats.append(QVariantMap{ { "key", "curseforge" },
                                { "label", tr("CurseForge pack") },
                                { "available", packWhy.isEmpty() && !snapshot },
                                { "why", !packWhy.isEmpty() ? packWhy : snapshot ? tr("CurseForge does not take packs for snapshots.")
                                  : QString() } });

    QVariantMap out{ { "name", instance->name() }, { "version", QStringLiteral("1.0.0") }, { "summary", QString() },
                     { "author", QString() },      { "optionalFiles", true },              { "formats", formats } };
    if (minecraft) {
        const QString name = settings->get("ExportName").toString();
        if (!name.isEmpty())
            out["name"] = name;
        out["version"] = settings->get("ExportVersion").toString();
        out["summary"] = settings->get("ExportSummary").toString();
        out["author"] = settings->get("ExportAuthor").toString();
        out["optionalFiles"] = settings->get("ExportOptionalFiles").toBool();
    }
    return out;
}

QString LibraryJobs::chooseExportFile(QObject* object, const QString& format, const QString& name)
{
    BaseInstance* instance = instanceOf(object);
    if (!instance)
        return {};
    const QString file = Export::fileName(name.isEmpty() ? instance->name() : name, format);
    if (scripted()) {
        // Nothing may open outside the window; a script names the folder instead.
        const QString dir = qEnvironmentVariable("PORTAL_UI_SAVE_DIR");
        return dir.isEmpty() ? QString() : QDir(dir).filePath(file);
    }
    const QString filter = format == QLatin1String("mrpack") ? tr("Modrinth pack") + QStringLiteral(" (*.mrpack *.zip)")
                           : format == QLatin1String("curseforge") ? tr("CurseForge pack") + QStringLiteral(" (*.zip)")
                                                                   : tr("Zip") + QStringLiteral(" (*.zip)");
    const QString chosen =
        QFileDialog::getSaveFileName(nullptr, tr("Export %1").arg(instance->name()), FS::PathCombine(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), file), filter);
    return Export::withExtension(chosen, format);
}

QString LibraryJobs::choosePackFile()
{
    if (scripted())
        return qEnvironmentVariable("PORTAL_UI_OPEN_FILE");
    return QFileDialog::getOpenFileName(nullptr, tr("Choose a pack or an exported instance"),
                                        QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                        tr("Packs and instances") + QStringLiteral(" (*.zip *.mrpack)"));
}

void LibraryJobs::reveal(const QString& path)
{
    if (path.isEmpty() || scripted())
        return;
    DesktopServices::openPath(QFileInfo(path).absolutePath());
}

void LibraryJobs::setStage(const QString& stage, double progress)
{
    QString text = stage;
    while (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    if (text == m_stage && qFuzzyCompare(progress + 2, m_progress + 2))
        return;
    m_stage = text;
    m_progress = progress;
    emit exportProgressChanged();
}

void LibraryJobs::exportInstance(QObject* object, const QVariantMap& spec)
{
    BaseInstance* instance = instanceOf(object);
    if (!instance || m_exporting)
        return;
    const QString output = spec.value(QStringLiteral("output")).toString();
    const Export::Rules rules = rulesOf(spec);
    const QString name = spec.value(QStringLiteral("name")).toString().trimmed().isEmpty() ? instance->name()
                                                                                             : spec.value(QStringLiteral("name")).toString().trimmed();
    if (output.isEmpty()) {
        emit exportFailed(name, tr("No file was chosen."));
        return;
    }
    if (const QString held = InstanceReady::unsettled(instance); !held.isEmpty()) {
        emit exportFailed(name, held);
        return;
    }
    // Nothing exchanges the files of this instance from the first look at them until the file is made.
    const auto reading = std::make_shared<FolderSwap::Reading>(instance->instanceRoot());

    m_exporting = true;
    emit exportChanged();
    setStage(tr("Looking through the files"), -1);

    const ExportSift::Ask ask = askFor(instance, spec);
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    if (rules.format != QLatin1String("zip")) {
        if (!minecraft) {
            finish();
            emit exportFailed(name, tr("Only a Minecraft instance can be made into a pack."));
            return;
        }
        // Remembered with the instance, as the classic dialog does, so the next export starts from them.
        SettingsObject* settings = instance->settings();
        const QString version = spec.value(QStringLiteral("version")).toString().trimmed();
        const bool optional = spec.value(QStringLiteral("optionalFiles"), true).toBool();
        settings->set("ExportName", name == instance->name() ? QString() : name);
        settings->set("ExportVersion", version);
        settings->set("ExportOptionalFiles", optional);

        const bool modrinth = rules.format == QLatin1String("mrpack");
        const QString summary = spec.value(QStringLiteral("summary")).toString();
        const QString author = spec.value(QStringLiteral("author")).toString();
        if (modrinth)
            settings->set("ExportSummary", summary);
        else
            settings->set("ExportAuthor", author);
        sift(ask, instance, name, [this, reading, ask, modrinth, name, version, summary, author, optional, minecraft, output](const ExportSift::Answer& answer) {
            Task* task = nullptr;
            if (modrinth) {
                auto* pack = new ModrinthPackExportTask(name, version, summary, optional, minecraft, output, answer.filter(ask));
                pack->setInstead(answer.instead);
                task = pack;
            } else {
                FlamePackExportOptions options{};
                options.name = name;
                options.version = version;
                options.author = author;
                options.optionalFiles = optional;
                options.instance = minecraft;
                options.output = output;
                options.filter = answer.filter(ask);
                options.recommendedRAM = 0;
                options.instead = answer.instead;
                task = new FlamePackExportTask(std::move(options));
            }
            run(task, name, output, ExportSecrets::stayed(answer));
        });
        return;
    }

    // The whole instance.
    SaveIcon(instance);
    const QString root = instance->instanceRoot();
    const std::optional<QHash<QString, QByteArray>> made = InstanceExportFiles::statsFiles(instance, spec.value(QStringLiteral("playtime"), true).toBool());
    if (!made) {
        finish();
        emit exportFailed(name, tr("The settings of %1 (instance.cfg) could not be read, so nothing was exported.").arg(name));
        return;
    }
    sift(ask, instance, name, [this, reading, root, stats = *made, name, output](const ExportSift::Answer& answer) {
        auto* task = new MMCZip::ExportToZipTask(output, root, answer.files, QString(), true);
        task->keepUntilDone(reading);
        task->setExcludeFiles(stats.keys());
        for (auto it = stats.begin(); it != stats.end(); ++it)
            task->addExtraFile(it.key(), it.value());
        for (auto it = answer.instead.begin(); it != answer.instead.end(); ++it)
            task->addExtraFile(it.key(), it.value());
        run(task, name, output, ExportSecrets::stayed(answer));
    });
}

void LibraryJobs::run(Task* task, const QString& name, const QString& output, const QString& stayed)
{
    task->setParent(this);
    m_task = task;
    connect(task, &Task::progress, this, [this](qint64 current, qint64 total) {
        setStage(m_stage, total > 0 ? static_cast<double>(current) / static_cast<double>(total) : -1);
    });
    connect(task, &Task::status, this, [this](const QString& text) {
        if (!text.isEmpty())
            setStage(text, m_progress);
    });
    connect(task, &Task::succeeded, this, [this, name, output, stayed] {
        finish();
        emit exported(name, QDir::toNativeSeparators(output));
        if (!stayed.isEmpty())
            say(QStringLiteral("info"), tr("Left out of %1").arg(name), stayed);
    });
    connect(task, &Task::failed, this, [this, name](const QString& reason) {
        finish();
        emit exportFailed(name, reason);
    });
    // Stopped by the person: there is nothing to say, the dialog is already gone.
    connect(task, &Task::aborted, this, [this, name] {
        finish();
        emit exportFailed(name, QString());
    });
    connect(task, &Task::finished, task, &QObject::deleteLater);
    setStage(tr("Writing the file"), -1);
    if (Activity* activity = Activity::current()) {
        QPointer<LibraryJobs> self(this);
        Activity::Hooks hooks;
        hooks.cancel = [self] {
            if (self)
                self->cancelExport();
        };
        activity->track(task, QStringLiteral("export"), tr("Exporting %1").arg(name), {}, std::move(hooks));
    }
    task->start();
}

void LibraryJobs::cancelExport()
{
    if (m_exporting && m_task)
        m_task->abort();
}

void LibraryJobs::finish()
{
    m_task = nullptr;
    m_exporting = false;
    m_stage.clear();
    m_progress = -1;
    emit exportChanged();
    emit exportProgressChanged();
}

}  // namespace Portal
