// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <QStringList>

#include <memory>

#include "Result.h"

class QLockFile;

namespace MMCZip {

// A folder of its own beside the place something is meant for: it is put together there, and goes in only once it is whole.
//
//   <folder>/.portal-unpack-1a2b3c/new/        what is being put together
//                                  old/        what was in its place, until the new is in
//                                  plan.json   what goes where, written before the first thing is moved
//                                  lock        held while somebody works on it
//
// Whatever cuts it off, what was there is still there: before the plan nothing outside this folder was touched, and
// from then on the new is complete, so settle() finishes the job. Two folders deep, so a world or an instance in the
// making is never taken for a finished one.
class Staging {
   public:
    // Settles what an earlier run left in `folder` first. On the same disk as the place, or moving in would be a copy.
    explicit Staging(const QString& folder);
    // Takes the work folder away, unless it holds the only copy of something.
    ~Staging();
    Staging(const Staging&) = delete;
    Staging& operator=(const Staging&) = delete;

    bool isValid() const { return !m_root.isEmpty(); }
    // Why it could not be made, for the person.
    static QString noFolder();

    // The empty folder to put things into.
    QString fresh() const;
    // The name of the folder in fresh() that is meant by `wanted`: that one, or the only one there is. Empty when there
    // is none.
    QString folderFor(const QString& wanted) const;

    // Puts everything in fresh() into `target`, which lies in the folder this was made in, or is that folder. Files that
    // are there already are replaced, everything else in it stays; it is all of them or none. Answers with the paths of
    // the files, within the target.
    Result<QStringList> moveInto(const QString& target);

    // Puts the folder fresh()/`from` in the place of the folder `name`, whole.
    Result<> swapFolder(const QString& from, const QString& name);

    // Where a target's work folder belongs: beside what the target really is, past any link to another disk.
    static QString folderOf(const QString& target);

    // What was cut off in `folder`, by a crash or a power cut, is finished when it was complete and dropped when it was
    // not. Work that is still going on is left alone. Quick when there is nothing to do.
    static void settle(const QString& folder);
    static bool hasLeftovers(const QString& folder);

   private:
    QString m_folder;
    QString m_root;
    std::unique_ptr<QLockFile> m_lock;
    bool m_keep = false;
};

}  // namespace MMCZip
