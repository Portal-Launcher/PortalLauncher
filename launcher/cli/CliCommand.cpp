// SPDX-License-Identifier: GPL-3.0-only
#include "CliCommand.h"

#include <QCommandLineParser>
#include <QDateTime>
#include <QDir>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <algorithm>

namespace Cli {

namespace {

const char* kindName(Command::Kind kind)
{
    switch (kind) {
        case Command::Kind::List:
            return "list";
        case Command::Kind::Info:
            return "info";
        case Command::Kind::Launch:
            return "launch";
        case Command::Kind::Import:
            return "import";
        case Command::Kind::Export:
            return "export";
        case Command::Kind::None:
            break;
    }
    return "";
}

Command::Kind kindOf(const QString& name)
{
    for (const Command::Kind kind :
         { Command::Kind::List, Command::Kind::Info, Command::Kind::Launch, Command::Kind::Import, Command::Kind::Export }) {
        if (name == QLatin1String(kindName(kind)))
            return kind;
    }
    return Command::Kind::None;
}

QStringList strings(const QJsonValue& value)
{
    QStringList out;
    for (const QJsonValue& entry : value.toArray())
        out.append(entry.toString());
    return out;
}

// What a file was held back for, by the names SecretScan gives.
QString kindWords(const QString& kind)
{
    static const QHash<QString, QString> words = {
        { QStringLiteral("environment"), QStringLiteral("passwords and keys of a program") },
        { QStringLiteral("privateKey"), QStringLiteral("a private key") },
        { QStringLiteral("keyStore"), QStringLiteral("a store of keys") },
        { QStringLiteral("accounts"), QStringLiteral("signed-in accounts") },
        { QStringLiteral("savedSignIn"), QStringLiteral("saved sign-ins") },
        { QStringLiteral("token"), QStringLiteral("a sign-in token or key") },
        { QStringLiteral("webhook"), QStringLiteral("a Discord webhook") },
        { QStringLiteral("password"), QStringLiteral("a password") },
        { QStringLiteral("addressPassword"), QStringLiteral("an address with a password in it") },
    };
    return words.value(kind, QStringLiteral("something private"));
}

// The files of an export that may hold something private, one on each line, and what else stayed out.
QString privateWords(const QJsonObject& data)
{
    const auto rows = [](const QJsonArray& files) {
        QString out;
        for (const QJsonValue& value : files) {
            const QJsonObject file = value.toObject();
            const int line = file.value(QLatin1String("line")).toInt();
            const int more = file.value(QLatin1String("more")).toInt();
            out += QStringLiteral("  ") + file.value(QLatin1String("file")).toString();
            if (line > 0)
                out += QStringLiteral(", line %1").arg(line);
            out += QStringLiteral(": ") + kindWords(file.value(QLatin1String("kind")).toString());
            if (more > 0)
                out += QStringLiteral(" (and %1 more)").arg(more);
            if (file.value(QLatin1String("mayBeNeeded")).toBool())
                out += QStringLiteral(". The pack may need it");
            out += QLatin1Char('\n');
        }
        return out;
    };
    QString out;
    const QJsonArray held = data.value(QLatin1String("heldBack")).toArray();
    const QJsonArray taken = data.value(QLatin1String("includedPrivate")).toArray();
    const QStringList tooBig = strings(data.value(QLatin1String("notLookedInto")));
    if (!held.isEmpty())
        out += QStringLiteral("Left out, as they may hold something private (--include-private takes them too):\n") + rows(held);
    if (!taken.isEmpty())
        out += QStringLiteral("Taken along, though they may hold something private:\n") + rows(taken);
    if (!tooBig.isEmpty())
        out += QStringLiteral("Could not be looked through for passwords and keys:\n  ") + tooBig.join(QStringLiteral("\n  ")) + QLatin1Char('\n');
    if (data.value(QLatin1String("privateServersLeftOut")).toBool())
        out += QStringLiteral("The servers you keep private were left out.\n");
    return out;
}

// Columns as wide as their longest entry, two spaces apart, nothing trailing.
QString table(const QList<QStringList>& rows)
{
    QList<qsizetype> widths;
    for (const QStringList& row : rows) {
        for (qsizetype column = 0; column < row.size(); column++) {
            if (widths.size() <= column)
                widths.append(0);
            widths[column] = std::max(widths.at(column), row.at(column).size());
        }
    }
    QString out;
    for (const QStringList& row : rows) {
        QString line;
        for (qsizetype column = 0; column < row.size(); column++) {
            line += row.at(column);
            if (column + 1 < row.size())
                line += QString(widths.at(column) - row.at(column).size() + 2, QLatin1Char(' '));
        }
        while (line.endsWith(QLatin1Char(' ')))
            line.chop(1);
        out += line + QLatin1Char('\n');
    }
    return out;
}

QString loaderWords(const QJsonObject& instance)
{
    const QString loader = instance.value(QLatin1String("loader")).toString();
    const QString version = instance.value(QLatin1String("loaderVersion")).toString();
    return loader.isEmpty() ? QStringLiteral("-") : version.isEmpty() ? loader : loader + QLatin1Char(' ') + version;
}

QString orDash(const QString& text)
{
    return text.isEmpty() ? QStringLiteral("-") : text;
}

QString when(const QJsonValue& value)
{
    const QDateTime time = QDateTime::fromString(value.toString(), Qt::ISODate);
    return time.isValid() ? QLocale::c().toString(time.toLocalTime(), QStringLiteral("yyyy-MM-dd HH:mm")) : QStringLiteral("never");
}

}  // namespace

QString duration(qint64 seconds)
{
    const qint64 minutes = std::max<qint64>(0, seconds) / 60;
    if (minutes < 60)
        return QStringLiteral("%1 min").arg(minutes);
    return minutes % 60 == 0 ? QStringLiteral("%1 h").arg(minutes / 60) : QStringLiteral("%1 h %2 min").arg(minutes / 60).arg(minutes % 60);
}

QString insidePath(const QString& typed)
{
    QString path = typed.trimmed();
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (path.endsWith(QLatin1Char('/')))
        path.chop(1);
    if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char(':')))
        return {};
    for (const QString& part : path.split(QLatin1Char('/'))) {
        if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String(".."))
            return {};
    }
    return path;
}

QJsonObject Command::toJson() const
{
    return { { QStringLiteral("kind"), QLatin1String(kindName(kind)) },
             { QStringLiteral("target"), target },
             { QStringLiteral("output"), output },
             { QStringLiteral("leaveOut"), QJsonArray::fromStringList(leaveOut) },
             { QStringLiteral("playtime"), playtime },
             { QStringLiteral("overwrite"), overwrite },
             { QStringLiteral("includePrivate"), includePrivate },
             { QStringLiteral("name"), name },
             { QStringLiteral("group"), group } };
}

Command Command::fromJson(const QJsonObject& object)
{
    Command out;
    out.kind = kindOf(object.value(QLatin1String("kind")).toString());
    out.target = object.value(QLatin1String("target")).toString();
    out.output = object.value(QLatin1String("output")).toString();
    // Checked again: the other side of a socket is not this code by necessity.
    for (const QString& path : strings(object.value(QLatin1String("leaveOut")))) {
        if (const QString inside = insidePath(path); !inside.isEmpty())
            out.leaveOut.append(inside);
    }
    out.playtime = object.value(QLatin1String("playtime")).toBool(true);
    out.overwrite = object.value(QLatin1String("overwrite")).toBool(false);
    out.includePrivate = object.value(QLatin1String("includePrivate")).toBool(false);
    out.name = object.value(QLatin1String("name")).toString();
    out.group = object.value(QLatin1String("group")).toString();
    return out;
}

Answer Answer::failed(int exit, const QString& problem)
{
    Answer out;
    out.exit = exit;
    out.problem = problem;
    return out;
}

QByteArray Answer::toWire() const
{
    return QJsonDocument(QJsonObject{ { QStringLiteral("exit"), exit },
                                      { QStringLiteral("problem"), problem },
                                      { QStringLiteral("busy"), busy },
                                      { QStringLiteral("data"), data } })
        .toJson(QJsonDocument::Compact);
}

Answer Answer::fromWire(const QByteArray& bytes)
{
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject() || !document.object().contains(QLatin1String("exit")))
        return failed(NoAnswer, QStringLiteral("The running launcher closed before it answered."));
    const QJsonObject object = document.object();
    Answer out;
    out.exit = object.value(QLatin1String("exit")).toInt(Failed);
    if (out.exit < Ok || out.exit > NoAnswer)
        out.exit = Failed;
    out.problem = object.value(QLatin1String("problem")).toString();
    out.busy = object.value(QLatin1String("busy")).toBool();
    out.data = object.value(QLatin1String("data")).toObject();
    return out;
}

QByteArray Answer::json() const
{
    if (exit == Ok)
        return QJsonDocument(data).toJson(QJsonDocument::Indented);
    return QJsonDocument(QJsonObject{ { QStringLiteral("error"),
                                        QJsonObject{ { QStringLiteral("code"), exit }, { QStringLiteral("message"), problem } } } })
        .toJson(QJsonDocument::Indented);
}

QString Answer::text(Command::Kind kind) const
{
    if (exit != Ok)
        return {};
    const QJsonObject instance = data.value(QLatin1String("instance")).toObject();
    switch (kind) {
        case Command::Kind::List: {
            const QJsonArray instances = data.value(QLatin1String("instances")).toArray();
            if (instances.isEmpty())
                return QStringLiteral("There are no instances yet.\n");
            QList<QStringList> rows{ { QStringLiteral("ID"), QStringLiteral("NAME"), QStringLiteral("MINECRAFT"), QStringLiteral("LOADER"),
                                       QStringLiteral("PLAYED"), QString() } };
            for (const QJsonValue& value : instances) {
                const QJsonObject one = value.toObject();
                rows.append({ one.value(QLatin1String("id")).toString(), one.value(QLatin1String("name")).toString(),
                              orDash(one.value(QLatin1String("minecraft")).toString()), loaderWords(one),
                              duration(one.value(QLatin1String("playedSeconds")).toInteger()),
                              one.value(QLatin1String("running")).toBool() ? QStringLiteral("running") : QString() });
            }
            return table(rows);
        }
        case Command::Kind::Info: {
            QList<QStringList> rows{
                { QStringLiteral("Name"), instance.value(QLatin1String("name")).toString() },
                { QStringLiteral("ID"), instance.value(QLatin1String("id")).toString() },
                { QStringLiteral("Group"), orDash(instance.value(QLatin1String("group")).toString()) },
                { QStringLiteral("Minecraft"), orDash(instance.value(QLatin1String("minecraft")).toString()) },
                { QStringLiteral("Loader"), loaderWords(instance) },
                { QStringLiteral("Played"), duration(instance.value(QLatin1String("playedSeconds")).toInteger()) },
                { QStringLiteral("Last played"), when(instance.value(QLatin1String("lastPlayed"))) },
                { QStringLiteral("Running"), instance.value(QLatin1String("running")).toBool() ? QStringLiteral("yes")
                  : QStringLiteral("no") },
                { QStringLiteral("Folder"), QDir::toNativeSeparators(instance.value(QLatin1String("path")).toString()) },
                { QStringLiteral("Game folder"), QDir::toNativeSeparators(instance.value(QLatin1String("gamePath")).toString()) },
            };
            const QJsonObject mods = instance.value(QLatin1String("mods")).toObject();
            const int off = mods.value(QLatin1String("disabled")).toInt();
            const QString count = QString::number(mods.value(QLatin1String("total")).toInt());
            rows.append({ QStringLiteral("Mods"), off > 0 ? QStringLiteral("%1 (%2 off)").arg(count).arg(off) : count });
            rows.append({ QStringLiteral("Worlds"), orDash(strings(instance.value(QLatin1String("worlds"))).join(QStringLiteral(", "))) });
            return table(rows);
        }
        case Command::Kind::Launch:
            return QStringLiteral("Starting %1.\n").arg(instance.value(QLatin1String("name")).toString());
        case Command::Kind::Import:
            return QStringLiteral("Imported as %1 (ID %2).\n")
                .arg(instance.value(QLatin1String("name")).toString(), instance.value(QLatin1String("id")).toString());
        case Command::Kind::Export:
            return QStringLiteral("Exported %1 to %2 (%3).\n")
                .arg(instance.value(QLatin1String("name")).toString(),
                     QDir::toNativeSeparators(data.value(QLatin1String("file")).toString()),
                     QLocale::c().formattedDataSize(data.value(QLatin1String("bytes")).toInteger(), 1, QLocale::DataSizeTraditionalFormat)) +
                   privateWords(data);
        case Command::Kind::None:
            break;
    }
    return {};
}

QList<QCommandLineOption> options()
{
    return { { QStringLiteral("list"), QStringLiteral("List the instances") },
             { QStringLiteral("info"), QStringLiteral("Show one instance (by ID or name)"), QStringLiteral("instance") },
             { QStringLiteral("export"), QStringLiteral("Write an instance (by ID or name) into a zip file, see --output"),
               QStringLiteral("instance") },
             { QStringLiteral("output"), QStringLiteral("The file --export writes"), QStringLiteral("file") },
             { QStringLiteral("leave-out"), QStringLiteral("A file or folder --export leaves out, from the instance folder"),
               QStringLiteral("path") },
             { QStringLiteral("no-playtime"), QStringLiteral("Keep the play time out of the --export") },
             { QStringLiteral("overwrite"), QStringLiteral("Let --export replace a file that is there") },
             { QStringLiteral("include-private"), QStringLiteral("Let --export take files that may hold passwords or keys") },
             { QStringLiteral("import-instance"), QStringLiteral("Add an instance from a zip or pack file without opening a window"),
               QStringLiteral("file") },
             { QStringLiteral("name"), QStringLiteral("What --import-instance calls the instance"), QStringLiteral("name") },
             { QStringLiteral("group"), QStringLiteral("The group --import-instance puts the instance in"), QStringLiteral("group") },
             { QStringLiteral("json"), QStringLiteral("Print the answer as JSON") } };
}

Command read(const QCommandLineParser& parser, const QString& cwd)
{
    Command out;
    out.json = parser.isSet(QStringLiteral("json"));
    auto wrong = [&out](const QString& problem) {
        if (out.problem.isEmpty())
            out.problem = problem;
    };

    int asked = 0;
    auto take = [&](Command::Kind kind, const QString& option) {
        if (!parser.isSet(option))
            return;
        asked++;
        out.kind = kind;
        out.target = parser.value(option).trimmed();
        if (kind != Command::Kind::List && out.target.isEmpty())
            wrong(QStringLiteral("--%1 needs a value.").arg(option));
    };
    take(Command::Kind::List, QStringLiteral("list"));
    take(Command::Kind::Info, QStringLiteral("info"));
    take(Command::Kind::Export, QStringLiteral("export"));
    take(Command::Kind::Import, QStringLiteral("import-instance"));
    take(Command::Kind::Launch, QStringLiteral("launch"));
    if (asked > 1)
        wrong(QStringLiteral("Use one of --list, --info, --launch, --export and --import-instance at a time."));
    if (asked == 0 && out.json)
        wrong(QStringLiteral("--json goes with --list, --info, --launch, --export or --import-instance."));

    auto only = [&](const QString& option, Command::Kind kind, const char* with) {
        if (parser.isSet(option) && out.kind != kind)
            wrong(QStringLiteral("--%1 only goes with --%2.").arg(option, QLatin1String(with)));
    };
    for (const char* option : { "output", "leave-out", "no-playtime", "overwrite", "include-private" })
        only(QLatin1String(option), Command::Kind::Export, "export");
    for (const char* option : { "name", "group" })
        only(QLatin1String(option), Command::Kind::Import, "import-instance");

    const QDir from(cwd);
    if (out.kind == Command::Kind::Launch) {
        out.server = parser.value(QStringLiteral("server"));
        out.world = parser.value(QStringLiteral("world"));
        out.account = parser.value(QStringLiteral("profile"));
        out.offline = parser.isSet(QStringLiteral("offline"));
        out.offlineName = parser.value(QStringLiteral("offline"));
        if (!out.server.isEmpty() && !out.world.isEmpty())
            wrong(QStringLiteral("A game joins a server or opens a world, not both. Use --server or --world."));
    } else if (out.kind == Command::Kind::Export) {
        out.output = parser.value(QStringLiteral("output")).trimmed();
        if (out.output.isEmpty()) {
            wrong(QStringLiteral("--export needs --output with the file to write."));
        } else {
            out.output = QDir::cleanPath(from.absoluteFilePath(out.output));
            if (!out.output.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive))
                out.output += QStringLiteral(".zip");
        }
        for (const QString& typed : parser.values(QStringLiteral("leave-out"))) {
            const QString path = insidePath(typed);
            if (path.isEmpty())
                wrong(QStringLiteral("--leave-out takes a path inside the instance folder, like minecraft/saves. This is not one: %1")
                          .arg(typed));
            else if (!out.leaveOut.contains(path))
                out.leaveOut.append(path);
        }
        out.playtime = !parser.isSet(QStringLiteral("no-playtime"));
        out.overwrite = parser.isSet(QStringLiteral("overwrite"));
        out.includePrivate = parser.isSet(QStringLiteral("include-private"));
    } else if (out.kind == Command::Kind::Import) {
        out.target = QDir::cleanPath(from.absoluteFilePath(out.target));
        out.name = parser.value(QStringLiteral("name")).trimmed();
        out.group = parser.value(QStringLiteral("group")).trimmed();
        if (parser.isSet(QStringLiteral("name")) && out.name.isEmpty())
            wrong(QStringLiteral("--name needs a name."));
    }
    return out;
}

QString help(const QString& program)
{
    static const char* text = R"(Usage: %1 [options] [file or link ...]

Without options the launcher opens. A file or a link given on its own is imported.

Instances
  --list                      List the instances.
  --info <instance>           Show one instance: versions, play time, folders, mods and worlds.
  -l, --launch <instance>     Start an instance.
      -s, --server <address>    Join this server when the game is up.
      -w, --world <world>       Open this world, by the name of its folder in saves.
      -a, --profile <name>      Play with this account.
      -o, --offline <name>      Play offline under this name.
  --export <instance>         Write an instance into a zip file that this launcher, Prism and MultiMC can import.
      --output <file>           The file to write. Needed.
      --leave-out <path>        Leave a file or folder out, like minecraft/saves. Can be given more than once.
      --no-playtime             Keep the play time out of the file.
      --overwrite               Replace the file if it is there already.
      --include-private         Take files that may hold passwords or keys too. They are left out and named otherwise.
  --import-instance <file>    Add an instance from a zip or a pack file, without opening a window.
      --name <name>             What to call it. The name of the file when left out.
      --group <group>           The group to put it in.
  --json                      Print the answer as JSON, for scripts. Problems come as { "error": { "code", "message" } }.

  An instance is given by its ID, the name of its folder (see --list), or by its name when only one has that name.
  If the launcher is open already it does the work and the answer is printed here all the same.

Windows
  --show <instance>           Open the window of an instance.
  --show-window               Open the launcher's window as well, with --launch.
  -I, --import <file or link> Open the import of a file or link in the launcher's window.
  --classic                   Use the classic window for this run.

Other
  -d, --dir <folder>          Use this folder for the launcher's data. A dot is the current folder.
  --warm <instance>           Start an instance and hold the game back at its window, see --release.
  --release <instance>        Let a game started with --warm open its window. Needs a running launcher.
  --alive                     Write a small file once the launcher has started, for scripts that wait for it.
  -h, --help                  Show this.
  -v, --version               Show the version.

Exit codes
  0  Done.
  1  It did not work. What went wrong is printed.
  2  The options do not fit together.
  3  There is no such instance, world, account or file.
  4  A launcher is running and did not answer.

Examples
  %1 --list --json
  %1 --launch "My pack" --server play.example.org
  %1 --export my-pack --output backup.zip --leave-out minecraft/screenshots
  %1 --import-instance backup.zip --name "My pack again"
%2)";
#ifdef Q_OS_WIN
    static const char* note =
        "\nIn cmd the prompt comes back before the answer is printed. To wait for it, use: start /wait %1 --list\n"
        "PowerShell waits when the output goes somewhere: %1 --list | Out-Host\n";
#else
    static const char* note = "";
#endif
    return QString::fromLatin1(text).arg(program, QString::fromLatin1(note).arg(program));
}

}  // namespace Cli
