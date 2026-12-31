// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "java/JavaMetadata.h"
#include "java/JavaVersion.h"

// What the launcher knows about the Java it looks after: where it can be downloaded, in which order to
// try, where half a download waits, and which builds are better not used. Nothing here starts a Java or
// needs the application, so it can be tested on folders made for the purpose.
namespace JavaCare {

// ---- what is on the disk

// The "release" file every Java carries in its folder, read without starting it.
struct Release {
    JavaVersion version;
    // Who built it: "Eclipse Adoptium", "Microsoft", "Azul Systems, Inc.", "Oracle Corporation".
    QString vendor;
    bool valid() const { return version.major() > 0; }
};
Release parseRelease(const QByteArray& contents);
Release releaseIn(const QString& home);

// The folder of the Java a program belongs to: what is above "bin".
QString homeOf(const QString& program);
// Whether this program is known to be a version that is not among `majors`. No for one nobody can tell the version of
// without starting it, and while the game does not say what it needs.
bool isWrongFor(const QString& program, const QList<int>& majors);
// The program a finished folder starts the game with, "" when it has none.
QString programIn(const QString& home);
// The folder right under `root` that holds this program, "" when it lies elsewhere and is not the launcher's own.
QString managedFolder(const QString& program, const QString& root);
// A Java under `root` with one of these versions, in the order they are given. "" when there is none.
QString findFitting(const QString& root, const QList<int>& majors);

// ---- builds to stay away from

// Java 25's G1 collector could move objects that native code was still using (JDK-8377811), which corrupts
// memory or ends the game. Fixed in OpenJDK 25.0.3, and in Oracle's own JDK in 25.0.5 (JDK-8383558). Java 24
// and older never had it and 26 was released without it.
bool hasHeapBug(const JavaVersion& version, const QString& vendor);
// Whether the Java arguments pick a collector other than G1, which the bug is in.
bool avoidsG1(const QString& jvmArgs);
// The first release of this builder without it: "25.0.3".
QString heapBugFixedIn(const QString& vendor);

// ---- where to get one

// The lists of builds, the game's own publisher first.
QStringList sources();
// The same with the publisher of a build that is already here first, so replacing it changes as little as possible.
QStringList sourcesFor(const QString& vendor);

struct Attempt {
    QString source;
    int major = 0;
    bool operator==(const Attempt& other) const = default;
};
// What to try, in order: the publisher's own build for any version the game accepts, then the other
// publishers version by version.
QList<Attempt> attempts(const QList<int>& majors);

// The newest build for this kind of PC. A JRE is all the game needs; a JDK is only taken when there is no JRE.
Java::MetadataPtr newestFor(const QList<Java::MetadataPtr>& all, const QString& system);
// The same among the builds without the bug above: the one to download. Nothing when every build for this kind
// of PC has it. `passedOver`, when given, is set once a build for this kind of PC was left out for the bug, and
// is not touched otherwise, so one flag can be handed to several calls.
Java::MetadataPtr newestGoodFor(const QList<Java::MetadataPtr>& all, const QString& system, bool* passedOver = nullptr);

// One plain folder name, or "" for anything that could reach outside the Java folder.
QString safeFolder(const QString& name);

// ---- putting it there

// Where a Java is put together before it gets its place. Apart from the finished ones, so half of one is
// never found and started, and kept when a download is cut off, so the next try goes on from there.
QString stagingFor(const QString& finalPath);
// Moves a finished folder to its place. A folder with no Java program in it is not moved at all, so what is in
// place is never given up for one that cannot start a game. One that was there goes aside first and comes back
// when the new one will not go in (a game may be running on it). Returns what went wrong, "" when it worked.
// Can take a moment: not for the interface thread.
QString putInPlace(const QString& staged, const QString& finalPath);
// Takes away what was set aside, and halves nobody came back for within two weeks.
void tidyStaging(const QString& root);

}  // namespace JavaCare
