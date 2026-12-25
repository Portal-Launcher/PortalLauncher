// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

// Whether the files a game is made of are on the disk and in one piece: the client jar, the
// libraries, the asset index and the assets themselves. Plain facts in, plain findings out, so it
// can run on a worker thread and be tested without an instance.
namespace GameFiles {

enum class Kind {
    Game,        // the client jar
    Library,     // a jar the game or its loader needs
    AssetIndex,  // the list of sounds, languages and icons
    Asset,       // one of them
};

struct Wanted {
    Kind kind = Kind::Library;
    QString path;
    // What a person is told it is called.
    QString name;
    // -1 when nobody says how big it should be; an empty file is wrong either way.
    qint64 size = -1;
    QString sha1;
    QString sha256;
    // The sum taken when it was downloaded, for files whose publisher gives none.
    QString md5;
    // Its place in the launcher's record of downloads, empty for files that came another way.
    QString record;
    // Where it can be fetched again, when that is known.
    QString url;
};

enum class Trouble {
    Missing,
    Damaged,
};

struct Finding {
    Wanted file;
    Trouble trouble = Trouble::Missing;
};

enum class Depth {
    Quick,  // it is there and has the right size
    Full,   // its contents are read and compared too
};

// Reading a gigabyte of files on every start would be felt, so it only happens when there is a reason
// to: the person asked, or the last run ended badly. A run that keeps ending badly although the
// files were found fine within the last day has another cause, and is not made to wait again.
Depth depthFor(bool asked, bool endedBadly, qint64 lastFullCheck, qint64 now);

// True when a run ended in a way that files could be to blame for.
bool endedBadly(bool crashed, int exitCode, qint64 ranForMs);

// Looks at every file. `step` is told how far it is and stops the check by returning false.
using Step = std::function<bool(qint64 done, qint64 total)>;
QList<Finding> check(const QList<Wanted>& files, Depth depth, const Step& step = {});

// Takes damaged files away so they are downloaded whole. Asking a server "has this changed?"
// about a file that broke on this side gets the answer no, and it would stay broken.
// Returns the ones that would not go.
QStringList removeDamaged(const QList<Finding>& findings);

// Without these the game does not come up. A few missing sounds it can live with; when a good part of
// them is gone the download never finished.
bool keepsFromStarting(const QList<Finding>& findings, qsizetype assetsInAll);

// How much has to come again, going by the sizes that are known; the others count as nothing.
qint64 bytesOf(const QList<Finding>& findings);

// "Minecraft 1.21.4, lwjgl-3.3.3.jar and 214 sounds and language files"
QString listed(const QList<Finding>& findings);

// Why a start without a connection stops here, naming what is not there.
QString offlineReason(const QList<Finding>& findings);

}  // namespace GameFiles
