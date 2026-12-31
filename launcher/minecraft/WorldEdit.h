// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDateTime>
#include <QImage>
#include <QString>

// Small changes to a world on disk that leave it whole whatever goes wrong. Each answers an empty text when it worked,
// else why not. Any thread; the caller sees to it that nothing else works on the same world.
namespace WorldEdit {

// Whether a game has the world open, this launcher's or any other, or Portal itself is packing it. The game holds
// session.lock for as long as it does (since 1.16.2; an older game cannot be seen this way).
bool inUse(const QString& worldDir);

// A look at a world before a copy of it is made. Afterwards `touched` says whether the game has been in it meanwhile:
// then the copy is part old and part new, and no use.
class Before {
   public:
    explicit Before(const QString& worldDir);
    bool touched() const;

   private:
    struct Look {
        QDateTime level;
        qint64 size = 0;
        QDateTime lock;
        bool operator==(const Look&) const = default;
    };
    static Look look(const QString& worldDir);
    QString m_world;
    Look m_look;
};

// Whether a part of the world is a link to somewhere else. A copy would share that part with it, or lack it.
bool linked(const QString& worldDir);

// The name the game shows. The folder keeps its own: backups, shortcuts and statistics go by it. Everything else in
// level.dat stays as it was, and the file is replaced in one step.
QString setName(const QString& worldDir, const QString& name);

// Copies a world in among the worlds of `savesDir`, of this instance or of another. It is made in a folder beside them that
// the game passes over and only gets its own when it is complete. `folder` is what that should be called, `made` says what
// it became. With a `name` the game shows that one, else the name the world has. Not while a game has the world open.
QString copyTo(const QString& worldDir, const QString& savesDir, const QString& folder, const QString& name = {}, QString* made = nullptr);

// A second world with everything of the first, called `name`, beside it.
QString duplicate(const QString& savesDir, const QString& folder, const QString& name, QString* made = nullptr);

// Deletes a world for good, or leaves every file of it: it is taken from among the worlds in one step first, which a file
// that another program holds open refuses. What cannot be deleted after that goes with the next clearUnfinished.
bool deleteWhole(const QString& worldDir);

// Throws away copies a crash or a power cut left half made.
void clearUnfinished(const QString& savesDir);

// The picture in the game's list of worlds, cut to a square. `before` gets the one it had, empty when it had none.
QString setPicture(const QString& worldDir, const QImage& picture, QByteArray* before = nullptr);
// Puts such a picture back; empty takes the picture away.
QString putPictureBack(const QString& worldDir, const QByteArray& before);

}  // namespace WorldEdit
