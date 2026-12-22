// SPDX-License-Identifier: GPL-3.0-only
#include "CliWork.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QPointer>
#include <QUrl>
#include <QtConcurrentRun>
#include <filesystem>
#include <memory>
#include <optional>
#include <system_error>

#include "Application.h"
#include "BuildConfig.h"
#include "CliTalk.h"
#include "ExportSift.h"
#include "InstanceCfgRules.h"
#include "InstanceImportTask.h"
#include "InstanceList.h"
#include "PlayStats.h"
#include "StringUtils.h"
#include "archive/ExportToZipTask.h"
#include "archive/ExportTree.h"
#include "icons/IconUtils.h"
#include "minecraft/MinecraftInstance.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#include "tasks/Task.h"
#include "ui/shell/InstanceTransfer.h"

namespace Cli {

QStringList configNames()
{
    return { BuildConfig.LAUNCHER_CONFIGFILE, QStringLiteral("prismlauncher.cfg"), QStringLiteral("polymc.cfg"),
             QStringLiteral("multimc.cfg") };
}

namespace {

QSet<QString> runningNow()
{
    QSet<QString> out;
    InstanceList* library = APPLICATION->instances();
    for (int i = 0; library && i < library->count(); i++) {
        if (library->at(i)->isRunning())
            out.insert(library->at(i)->id());
    }
    return out;
}

// Puts the finished zip where it belongs in one step. A file that is there already is replaced by it,
// and stays whole and as it was when that cannot be done.
bool putInPlace(const QString& part, const QString& output)
{
    std::error_code problem;
    std::filesystem::rename(std::filesystem::path(StringUtils::toStdString(part)), std::filesystem::path(StringUtils::toStdString(output)),
                            problem);
    return !problem;
}

}  // namespace

Answer list(const Places& places, const QSet<QString>& running)
{
    QJsonArray all;
    for (const Instance& instance : instances(places, running))
        all.append(instance.toJson(false));
    Answer out;
    out.data.insert(QStringLiteral("instances"), all);
    return out;
}

Answer info(const Places& places, const QString& target, const QSet<QString>& running)
{
    const QList<Instance> all = instances(places, running);
    const Found found = find(all, target);
    if (found.index < 0)
        return Answer::failed(NotFound, found.problem);
    Answer out;
    out.data.insert(QStringLiteral("instance"), all.at(found.index).toJson(true));
    return out;
}

Answer checkLaunch(const Places& places, const Command& command)
{
    const QList<Instance> all = instances(places);
    const Found found = find(all, command.target);
    if (found.index < 0)
        return Answer::failed(NotFound, found.problem);
    const Instance& instance = all.at(found.index);
    if (!command.world.isEmpty() && !instance.worlds().contains(command.world)) {
        const QStringList worlds = instance.worlds();
        return Answer::failed(NotFound, worlds.isEmpty() ? QStringLiteral("%1 has no worlds yet.").arg(instance.name)
                                                          : QStringLiteral("%1 has no world in a folder called %2. It has: %3")
                                                                .arg(instance.name, command.world, worlds.join(QStringLiteral(", "))));
    }
    if (!command.account.isEmpty() && !profiles(places.dataDir).contains(command.account))
        return Answer::failed(NotFound, QStringLiteral("No account plays as %1. Add it in the launcher first.").arg(command.account));
    if (command.offline && command.offlineName.trimmed().isEmpty())
        return Answer::failed(WrongUse, QStringLiteral("--offline needs the name to play under."));
    Answer out;
    out.data.insert(QStringLiteral("instance"), instance.toJson(false));
    return out;
}

ExportPlan planExport(const Places& places, const Command& command)
{
    ExportPlan plan;
    const QList<Instance> all = instances(places);
    const Found found = find(all, command.target);
    if (found.index < 0) {
        plan.answer = Answer::failed(NotFound, found.problem);
        return plan;
    }
    const Instance& instance = all.at(found.index);
    const QFileInfo output(command.output);
    if (output.exists() && !command.overwrite) {
        plan.answer = Answer::failed(Failed,
                QStringLiteral("%1 is there already. Add --overwrite to replace it.").arg(QDir::toNativeSeparators(command.output)));
        return plan;
    }
    if (output.isDir() || !output.dir().exists()) {
        plan.answer = Answer::failed(NotFound,
                                     QStringLiteral("There is no folder %1 to write into.").arg(QDir::toNativeSeparators(output.path())));
        return plan;
    }
    plan.root = instance.root;
    plan.output = command.output;
    const QDir root(instance.root);
    const QString game = root.relativeFilePath(instance.gameRoot);
    const QSet<QString> leaveOut(command.leaveOut.begin(), command.leaveOut.end());
    const QString partName = QFileInfo(command.output + QStringLiteral(".part")).absoluteFilePath();
    ExportSift::Ask ask;
    ask.root = instance.root;
    // The zip gets one of its own, see below.
    ask.made = { QStringLiteral("instance.cfg") };
    ask.excluded = [&](const QFileInfo& entry) {
        const QString path = root.relativeFilePath(entry.absoluteFilePath());
        // An export into the instance's own folder would otherwise pack an older one, or itself.
        if (entry.absoluteFilePath() == output.absoluteFilePath() || entry.absoluteFilePath() == partName)
            return true;
        return Portal::InstanceTransfer::leftOutOfZip(path, game, true, true, true) || ExportTree::covers(leaveOut, path);
    };
    ExportSift::Answer sifted = ExportSift::sift(ask);
    if (!sifted.listed) {
        plan.answer = Answer::failed(Failed, QStringLiteral("The folder of %1 could not be read.").arg(instance.name));
        return plan;
    }
    if (command.includePrivate) {
        const QStringList held = sifted.held.keys();
        sifted.include(QSet<QString>(held.begin(), held.end()));
    }
    plan.files = sifted.files;
    plan.extra = sifted.instead;

    // The zip never takes the instance.cfg that is on disk. It gets one with the keys that describe the game and
    // nothing of this PC or its person: no commands, environment, Java path, account or play time. Which keys
    // those are is said in InstanceCfgRules, for this and for the window. Without it there is no export.
    std::optional<QByteArray> travelling;
    QFile cfg(root.filePath(QStringLiteral("instance.cfg")));
    if (cfg.open(QIODevice::ReadOnly))
        travelling = InstanceCfgRules::forExport(cfg.readAll());
    if (!travelling.has_value()) {
        plan.answer = Answer::failed(
            Failed, QStringLiteral("The settings of %1 (instance.cfg) could not be read, so nothing was exported.").arg(instance.name));
        return plan;
    }
    plan.extra.insert(QStringLiteral("instance.cfg"), travelling.value());
    // Play time travels only when asked for, in a file of its own.
    if (command.playtime) {
        PlayStats stats;
        stats.totalSeconds = instance.playedSeconds;
        stats.lastSeconds = instance.lastSeconds;
        stats.lastLaunch = instance.lastLaunch;
        if (!stats.isEmpty())
            plan.extra.insert(PlayStats::FileName, stats.toJson());
    }
    // An icon of the person's own lives with the launcher; the zip takes a copy, as the window's export does.
    const QString icon = instance.iconKey.contains(QLatin1Char('/')) || instance.iconKey.contains(QLatin1Char('\\'))
                             ? QString()
                             : IconUtils::findBestIconIn(places.iconsDir, instance.iconKey);
    if (!icon.isEmpty() && !root.exists(QFileInfo(icon).fileName())) {
        QFile file(icon);
        if (file.size() <= 4 * 1024 * 1024 && file.open(QIODevice::ReadOnly))
            plan.extra.insert(QFileInfo(icon).fileName(), file.readAll());
    }
    plan.answer.data.insert(QStringLiteral("instance"), instance.toJson(false));
    // Which files, where in them and of what kind. Never what stands there.
    QJsonArray named;
    for (const SecretScan::Found& one : std::as_const(sifted.secrets.found))
        named.append(QJsonObject{ { QStringLiteral("file"), one.path },
                                  { QStringLiteral("kind"), SecretScan::id(one.kind) },
                                  { QStringLiteral("line"), one.line },
                                  { QStringLiteral("more"), one.more },
                                  { QStringLiteral("mayBeNeeded"), one.mayBeNeeded } });
    if (!named.isEmpty())
        plan.answer.data.insert(command.includePrivate ? QStringLiteral("includedPrivate") : QStringLiteral("heldBack"), named);
    if (!sifted.secrets.notLookedInto.isEmpty())
        plan.answer.data.insert(QStringLiteral("notLookedInto"), QJsonArray::fromStringList(sifted.secrets.notLookedInto));
    if (!sifted.serverFiles.isEmpty() || !sifted.instead.isEmpty())
        plan.answer.data.insert(QStringLiteral("privateServersLeftOut"), true);
    return plan;
}

void runExport(const ExportPlan& plan, QObject* context, const std::function<void(const Answer&)>& done)
{
    if (plan.answer.exit != Ok) {
        done(plan.answer);
        return;
    }
    const QString part = plan.output + QStringLiteral(".part");
    QFile::remove(part);
    auto* task = new MMCZip::ExportToZipTask(part, plan.root, plan.files, QString(), true);
    task->setParent(context);
    task->setExcludeFiles(plan.extra.keys());
    for (auto it = plan.extra.begin(); it != plan.extra.end(); ++it)
        task->addExtraFile(it.key(), it.value());
    const QString output = plan.output;
    Answer answer = plan.answer;
    QObject::connect(task, &Task::succeeded, context, [part, output, answer, done]() mutable {
        // Never "remove the old one, then rename": a rename that fails after that leaves neither.
        if (!putInPlace(part, output)) {
            const bool hadOne = QFileInfo::exists(output);
            QFile::remove(part);
            done(Answer::failed(Failed, hadOne ? QStringLiteral("%1 could not be replaced. The file that was there is untouched.")
                                                     .arg(QDir::toNativeSeparators(output))
                                               : QStringLiteral("%1 could not be written.").arg(QDir::toNativeSeparators(output))));
            return;
        }
        answer.data.insert(QStringLiteral("file"), output);
        answer.data.insert(QStringLiteral("bytes"), QFileInfo(output).size());
        done(answer);
    });
    QObject::connect(task, &Task::failed, context, [part, done](const QString& reason) {
        QFile::remove(part);
        done(Answer::failed(Failed, reason.isEmpty() ? QStringLiteral("The export did not work.") : reason));
    });
    QObject::connect(task, &Task::aborted, context, [part, done] {
        QFile::remove(part);
        done(Answer::failed(Failed, QStringLiteral("The export was stopped.")));
    });
    QObject::connect(task, &Task::finished, task, &QObject::deleteLater);
    task->start();
}

void runImport(const Command& command, QObject* context, const std::function<void(const Answer&)>& done)
{
    const QFileInfo file(command.target);
    if (!file.isFile()) {
        done(Answer::failed(NotFound, QStringLiteral("There is no file %1.").arg(QDir::toNativeSeparators(command.target))));
        return;
    }
    InstanceList* library = APPLICATION->instances();
    library->finishLoading();
    auto* adding = new InstanceImportTask(QUrl::fromLocalFile(file.absoluteFilePath()), false, nullptr, {});
    const QString name = command.name.isEmpty() ? file.completeBaseName() : command.name;
    adding->setName(name);
    adding->setIcon(QStringLiteral("default"));
    adding->setGroup(command.group);
    Task* task = library->wrapInstanceTask(adding);
    task->setParent(context);

    // The list names the new instance right before the task says it is done.
    auto id = std::make_shared<QString>();
    const auto named = QObject::connect(library, &InstanceList::instanceSelectRequest, task, [id](const QString& made) { *id = made; });
    QPointer<InstanceList> guard(library);
    QObject::connect(task, &Task::succeeded, context, [id, name, guard, done] {
        MinecraftInstance* made = guard ? guard->getInstanceById(*id) : nullptr;
        Answer answer;
        answer.data.insert(QStringLiteral("instance"), QJsonObject{ { QStringLiteral("id"), *id },
                                                                    { QStringLiteral("name"), made ? made->name() : name },
                                                                    { QStringLiteral("path"), made ? made->instanceRoot() : QString() } });
        // What the settings in the zip asked for and did not get, by name, so nobody finds out later by surprise.
        const QStringList leftOut =
            made ? InstanceCfgRules::removedNames(
                       made->settings()->getOrRegisterSetting(InstanceCfgRules::ImportRemoved, QString())->get().toString())
                 : QStringList();
        if (!leftOut.isEmpty()) {
            answer.data.insert(QStringLiteral("leftOut"), QJsonArray::fromStringList(leftOut));
            answer.data.insert(QStringLiteral("note"),
                               QStringLiteral("Not taken over from the zip: %1. Set them yourself in the instance's settings if you trust "
                                              "where the zip came from.")
                                   .arg(InstanceCfgRules::inWords(leftOut)));
        }
        done(answer);
    });
    QObject::connect(task, &Task::failed, context, [done](const QString& reason) {
        done(Answer::failed(Failed, reason.isEmpty() ? QStringLiteral("The import did not work.") : reason));
    });
    QObject::connect(task, &Task::aborted, context, [done] { done(Answer::failed(Failed, QStringLiteral("The import was stopped."))); });
    QObject::connect(task, &Task::finished, task, [named, task] {
        QObject::disconnect(named);
        task->deleteLater();
    });
    task->start();
}

void serve(const Command& command, const QString& replyName, QObject* context)
{
    // Nobody to answer means nobody of ours asked.
    if (!isReplyName(replyName))
        return;
    // Opened now, so the one that asks knows its question arrived, and answered when the work is done.
    auto* reply = new Reply(replyName, context);
    QPointer<Reply> line(reply);
    auto answer = [line](const Answer& result) {
        if (line)
            line->send(result);
    };
    const Places places = Places::fromDisk(QDir::currentPath(), configNames());
    const QSet<QString> running = runningNow();
    switch (command.kind) {
        case Command::Kind::List:
        case Command::Kind::Info: {
            QPointer<QObject> alive(context);
            (void)QtConcurrent::run([command, places, running, alive, answer] {
                const Answer result = command.kind == Command::Kind::List ? list(places, running) : info(places, command.target, running);
                QMetaObject::invokeMethod(
                    qApp,
                    [alive, answer, result] {
                        if (alive)
                            answer(result);
                    },
                    Qt::QueuedConnection);
            });
            return;
        }
        case Command::Kind::Export: {
            QPointer<QObject> alive(context);
            (void)QtConcurrent::run([command, places, alive, answer] {
                const ExportPlan plan = planExport(places, command);
                QMetaObject::invokeMethod(
                    qApp,
                    [alive, answer, plan] {
                        if (alive)
                            runExport(plan, alive, answer);
                    },
                    Qt::QueuedConnection);
            });
            return;
        }
        case Command::Kind::Import:
            runImport(command, context, answer);
            return;
        case Command::Kind::Launch:
        case Command::Kind::None:
            break;
    }
    answer(Answer::failed(WrongUse, QStringLiteral("The running launcher does not know this command.")));
}

}  // namespace Cli
