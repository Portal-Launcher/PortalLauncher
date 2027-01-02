// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

// Who may open what, for a game that runs in a Windows app container. Such a program has an identity of its own (a SID)
// beside the player's, and a file opens only when both may. So nothing has to be forbidden: what no entry names stays
// shut. An entry goes on each folder the game needs, and off again when the sandbox is turned off.
//
// How the container is set up (the capability for the pointer, the handle list, entries that do not spread to
// everything below) follows modrinth-sandbox by Modrinth (MIT or Apache 2.0, see COPYING.md).
namespace Sandbox::Rights {

enum class Right {
    Read,
    Change,
};

// The identity a box of this name has. The same name always gives the same one.
QByteArray sidOfBox(const QString& box);
// The one every boxed game holds beside its own: for the libraries, the assets and Java, so they need one entry and not one
// for each instance.
QByteArray sharedSid();
// What a boxed game may do besides files: the internet, the home network, the microphone.
QList<QByteArray> capabilities();
QString asText(const QByteArray& sid);

// Windows keeps a folder for each box, which is the only place the game finds its temporary files and its home. Made when it is
// not there yet. Empty on failure, with why.
QString makeBox(const QString& box, QString* why);
// The folder and everything Windows noted about the box go.
bool dropBox(const QString& box);

struct Tally {
    qint64 seen = 0;
    qint64 changed = 0;
    // Windows time when it was done, for the next time. 0 when it was not finished.
    qint64 when = 0;
    // The first one that could not be given the entry, and why. What Windows itself protects is not in here.
    QString failed;
    quint32 error = 0;
    // Links met on the way. They are never followed: a link made by a mod would lead the entry to anything.
    QStringList links;
};

// Gives `sid` the right on a file, or on a folder and everything in it. Only what changed after `since` (Tally::when of the last
// time) is opened again, so the second time takes a moment however much is in there. `strangers` lose theirs on the way:
// boxes this folder belonged to under another path.
//
// A file with a second name somewhere else is never given to one game to change: it would be changing the other one too. It
// gets to read it, and may put another file in its place.
// `except` are folders in there that have an entry of their own, and are not gone into.
Tally give(const QString& path, Right right, const QByteArray& sid, const QList<QByteArray>& strangers, qint64 since, const std::atomic_bool& stop,
           const QStringList& except = {});
// Takes every entry of these away again.
Tally take(const QString& path, const QList<QByteArray>& sids, const std::atomic_bool& stop);

// Tries the door from the inside: this thread becomes a program in the box for a moment.
class Visitor {
   public:
    explicit Visitor(const QString& box);
    ~Visitor();
    Visitor(const Visitor&) = delete;
    Visitor& operator=(const Visitor&) = delete;

    bool works() const { return m_token != nullptr; }
    bool canRead(const QString& path) const;
    // Into a folder.
    bool canWriteIn(const QString& folder) const;

   private:
    bool opens(const QString& path, quint32 access) const;
    void* m_token = nullptr;
};

// Whether the drive keeps files apart at all: one formatted for cameras and USB sticks lets everybody open everything.
bool driveKeepsRights(const QString& path);

// Lets boxed games hold the pointer, as every game does while you look around. Until the player signs out of Windows.
void allowPointer();

}  // namespace Sandbox::Rights
