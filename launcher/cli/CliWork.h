// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFileInfoList>
#include <QHash>
#include <QSet>
#include <QString>
#include <functional>
#include <memory>

#include "CliCommand.h"
#include "CliLibrary.h"
#include "minecraft/FolderSwap.h"

class QObject;

// Doing what a command asks. The first part reads the disk only and may run anywhere; export
// and import run a task and need an event loop, import also the launcher's own instance list.
namespace Cli {

// The settings file and what it was called in the launchers this one comes from.
QStringList configNames();

Answer list(const Places& places, const QSet<QString>& running = {});
Answer info(const Places& places, const QString& target, const QSet<QString>& running = {});
// Whether a launch can be what was asked for: the instance, the world and the account are there.
// The data names the instance that is meant, by its id.
Answer checkLaunch(const Places& places, const Command& command);

struct ExportPlan {
    // Not Ok when there is nothing to do.
    Answer answer;
    QString root;
    QString output;
    QFileInfoList files;
    // Written into the zip in place of the files of the same name.
    QHash<QString, QByteArray> extra;
    // From the first look at the files until the zip is closed: no update exchanges them meanwhile.
    std::shared_ptr<FolderSwap::Reading> reading;
};
// Looks through the instance's folder, which takes a while for a big one: for a worker thread.
ExportPlan planExport(const Places& places, const Command& command);
// Writes the zip beside its final name and moves it there once it is whole. `done` is called on
// the thread of `context`, once.
void runExport(const ExportPlan& plan, QObject* context, const std::function<void(const Answer&)>& done);

// Needs the application with its instances loaded.
void runImport(const Command& command, QObject* context, const std::function<void(const Answer&)>& done);

// A running launcher answering one that asked: does the work without holding up the window
// and calls back on `replyName`.
void serve(const Command& command, const QString& replyName, QObject* context);

}  // namespace Cli
