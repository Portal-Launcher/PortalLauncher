// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include <optional>

// What the sandbox decides with, apart from Windows: which files a start names, what the game is told about this PC, what
// a folder the game was kept out of is, and the notes about who was given what.
namespace Sandbox {

// A file or folder inside (or the same as) another, without looking at the disk.
bool isInside(const QString& path, const QString& folder);

// The files a command line names, in its paths, its class paths and behind -Dsomething= or -javaagent:. Only those that are there.
QStringList filesIn(const QStringList& arguments);

// What the game is told of this PC. The player's own environment may hold anything, a key for some service too, so only what
// programs need is passed on, what graphics drivers and Java listen to, and the names in `own`, which were set for the game.
QProcessEnvironment environmentFor(const QProcessEnvironment& whole, const QStringList& own, const QString& home, const QString& temp);

// The folders a start is about. Everything else on this PC is somebody else's business.
struct Places {
    QString data;
    QStringList instances;
    QString instance;
    QString game;
    QString home;
    // Of this PC: from the environment, and made up in the tests.
    QString profile;
    QString roaming;
    QString local;
    QString startup;
    QStringList system;

    static Places here();
};

enum class Place {
    // Belongs to the game: whatever kept it from this, it was not the sandbox's doing.
    Own,
    SignIn,
    Launcher,
    OtherInstance,
    Browser,
    Discord,
    Steam,
    Startup,
    System,
    // Anything else. The only kind that can be allowed.
    Elsewhere,
};
Place placeOf(const QString& path, const Places& places);

// The folder worth offering for something the game could not reach: where it is, or the folder itself. Empty when there is none
// that may be given away, like the whole of Documents or the drive.
QString folderToAllow(const QString& path, bool isFolder, const Places& places);
// Whether the player may give the game this folder. With why not.
bool mayAllow(const QString& folder, const Places& places, QString* why = nullptr);

// The folders an instance was given, as its settings keep them.
QStringList readFolders(const QString& kept);
QString keepFolders(const QStringList& folders);

// Who has which box and where its entries are. Written before anything is given away, so a launcher that is killed half way still
// knows what to take back.
class BoxBook {
   public:
    struct Box {
        QString name;
        QString instance;
        // Every path with an entry of this box, and the Windows time of the last whole walk over it (0: not finished).
        QMap<QString, qint64> given;
        // Links that were in the game folder before its first start in the sandbox: nobody but the player made those.
        QStringList links;
        bool known = false;
    };

    static BoxBook read(const QJsonObject& json);
    QJsonObject write() const;

    Box* find(const QString& instance);
    // Also when this folder had none: names it.
    Box& boxFor(const QString& instance);
    void drop(const QString& name);

    QList<Box> boxes;
    // Given to every box at once: libraries, assets, Java.
    QMap<QString, qint64> shared;
};

}  // namespace Sandbox
