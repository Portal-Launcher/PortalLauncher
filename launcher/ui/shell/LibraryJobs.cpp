// SPDX-License-Identifier: GPL-3.0-only
#include "LibraryJobs.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include "ActivityLedger.h"
#include "Application.h"
#include "BaseInstance.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "MMCZip.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "archive/ExportToZipTask.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/VersionFile.h"
#include "modplatform/flame/FlamePackExportTask.h"
#include "modplatform/modrinth/ModrinthPackExportTask.h"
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
    rules.worlds = spec.value(QStringLiteral("worlds"), rules.format == QLatin1String("zip")).toBool();
    rules.screenshots = spec.value(QStringLiteral("screenshots"), false).toBool();
    rules.backups = spec.value(QStringLiteral("backups"), false).toBool();
    return rules;
}

// The check the export tasks ask for every file: true leaves it out.
MMCZip::FilterFileFunction filterFor(const BaseInstance* instance, const Export::Rules& rules)
{
    const QDir root(instance->instanceRoot());
    const QString game = root.relativeFilePath(instance->gameRoot());
    return [root, game, rules](const QFileInfo& file) { return Export::excluded(root.relativeFilePath(file.absoluteFilePath()), game, rules); };
}

}  // namespace

LibraryJobs::LibraryJobs(Library* library, App* app, QObject* parent) : QObject(parent), m_library(library), m_app(app) {}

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
    formats.append(QVariantMap{ { "key", "mrpack" }, { "label", tr("Modrinth pack") }, { "available", packWhy.isEmpty() }, { "why", packWhy } });
    formats.append(QVariantMap{ { "key", "curseforge" },
                                { "label", tr("CurseForge pack") },
                                { "available", packWhy.isEmpty() && !snapshot },
                                { "why", !packWhy.isEmpty() ? packWhy : snapshot ? tr("CurseForge does not take packs for snapshots.") : QString() } });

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
        QFileDialog::getSaveFileName(nullptr, tr("Export %1").arg(instance->name()), FS::PathCombine(QDir::homePath(), file), filter);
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

    m_exporting = true;
    m_cancelled = false;
    emit exportChanged();
    setStage(tr("Looking through the files"), -1);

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

        Task* task = nullptr;
        if (rules.format == QLatin1String("mrpack")) {
            const QString summary = spec.value(QStringLiteral("summary")).toString();
            settings->set("ExportSummary", summary);
            task = new ModrinthPackExportTask(name, version, summary, optional, minecraft, output, filterFor(instance, rules));
        } else {
            const QString author = spec.value(QStringLiteral("author")).toString();
            settings->set("ExportAuthor", author);
            FlamePackExportOptions options{};
            options.name = name;
            options.version = version;
            options.author = author;
            options.optionalFiles = optional;
            options.instance = minecraft;
            options.output = output;
            options.filter = filterFor(instance, rules);
            options.recommendedRAM = 0;
            task = new FlamePackExportTask(std::move(options));
        }
        run(task, name, output);
        return;
    }

    // The whole instance. Listing a big one takes a while, so that part is done off the main thread.
    SaveIcon(instance);
    const QString root = instance->instanceRoot();
    const MMCZip::FilterFileFunction filter = filterFor(instance, rules);
    QPointer<LibraryJobs> self(this);
    (void)QtConcurrent::run([self, root, filter, name, output] {
        QFileInfoList files;
        const bool ok = MMCZip::collectFileListRecursively(root, nullptr, &files, filter);
        QMetaObject::invokeMethod(
            qApp,
            [self, root, files, ok, name, output] {
                if (!self)
                    return;
                if (self->m_cancelled) {
                    self->finish();
                    emit self->exportFailed(name, QString());
                    return;
                }
                if (!ok) {
                    self->finish();
                    emit self->exportFailed(name, tr("The instance's files could not be read."));
                    return;
                }
                self->run(new MMCZip::ExportToZipTask(output, root, files, QString(), true), name, output);
            },
            Qt::QueuedConnection);
    });
}

void LibraryJobs::run(Task* task, const QString& name, const QString& output)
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
    connect(task, &Task::succeeded, this, [this, name, output] {
        finish();
        emit exported(name, QDir::toNativeSeparators(output));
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
    if (!m_exporting)
        return;
    m_cancelled = true;
    if (m_task)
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
