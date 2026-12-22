// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

namespace ModrinthShared {

// One piece of work at a time on each shared pack. Pressing Play while the Friends page is updating the pack
// waits for that update and then finds nothing left to do, instead of two of them moving the same files.
// A whole new version of a published pack going into the instance (FolderSwap) is waited for as well.
// Lives on the GUI thread, like the tasks that ask it.
class PackTurn : public QObject {
    Q_OBJECT

   public:
    static PackTurn* get();

    // Calls `go` when `who` is the only one working on this instance: now, or once the one before is done.
    // The turn ends with done(), or when `who` is gone. True when it has to wait.
    bool take(const QString& instanceRoot, QObject* who, std::function<void()> go);
    void done(QObject* who);
    bool busy(const QString& instanceRoot) const;

   private:
    struct Waiting {
        QPointer<QObject> who;
        std::function<void()> go;
    };
    struct Line {
        QString root;
        QObject* now = nullptr;
        bool looking = false;
        QList<Waiting> next;
    };
    void advance(const QString& key);
    // Somebody else has the files for a moment.
    void lookAgain(const QString& key);

    QHash<QString, Line> m_lines;
};

}  // namespace ModrinthShared
