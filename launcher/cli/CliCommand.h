// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QCommandLineOption>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

class QCommandLineParser;

// What the launcher does when it is asked from a terminal or a script and answers in text
// instead of with a window. Nothing here needs the application object.
namespace Cli {

// What the process ends with, so a script can tell what went wrong without reading the words.
enum Exit {
    Ok = 0,
    Failed = 1,
    // The options do not fit together.
    WrongUse = 2,
    // No such instance, world, account or file.
    NotFound = 3,
    // A launcher is running and did not answer.
    NoAnswer = 4,
};

struct Command {
    enum class Kind { None, List, Info, Launch, Import, Export };

    Kind kind = Kind::None;
    bool json = false;
    // The instance, by id or by name; for an import the file.
    QString target;

    // Launch
    QString server;
    QString world;
    QString account;
    bool offline = false;
    QString offlineName;

    // Export
    QString output;
    QStringList leaveOut;
    bool playtime = true;
    bool overwrite = false;

    // Import
    QString name;
    QString group;

    // Set when the options do not fit together; nothing is done then.
    QString problem;

    // Answered in words and then over: everything but starting a game.
    bool isQuery() const { return kind != Kind::None && kind != Kind::Launch; }

    QJsonObject toJson() const;
    static Command fromJson(const QJsonObject& object);
};

struct Answer {
    int exit = Ok;
    QString problem;
    QJsonObject data;
    // The launcher is there but not ready; asking again in a moment may do.
    bool busy = false;

    static Answer failed(int exit, const QString& problem);

    // Between a running launcher and the one that asks.
    QByteArray toWire() const;
    static Answer fromWire(const QByteArray& bytes);

    // What --json prints: the data, or { "error": { "code", "message" } }.
    QByteArray json() const;
    // What is printed otherwise. Empty for a failure: the problem goes to the error stream.
    QString text(Command::Kind kind) const;
};

// What a start is given again when Portal restarts itself: where its data is and how it looks, never what it was asked
// to do. The game a shortcut started, the server it joined and the pack it imported were for that one time.
QStringList argumentsForRestart(const QStringList& given);
// The options this adds to the launcher's own.
QList<QCommandLineOption> options();
// Reads them, together with the launcher's --launch, --server, --world, --profile and --offline.
// Paths are taken from `cwd`, where the person typed them.
Command read(const QCommandLineParser& parser, const QString& cwd);
QString help(const QString& program);

// "12 h 30 min"
QString duration(qint64 seconds);
// A path inside an instance as the export wants it: forward slashes, nothing leading out. Empty when it cannot be one.
QString insidePath(const QString& typed);

}  // namespace Cli
