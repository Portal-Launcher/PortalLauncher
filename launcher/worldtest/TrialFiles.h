// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

// The copy a world is tried in: what goes into it, putting it there, and taking it away again. The player's own files are
// only ever read here. Nothing in the copy is a link, so whatever the game does to it stays in it.
namespace WorldTest {

struct CopyPlan {
    struct Item {
        QString from;
        QString to;
        qint64 size = 0;
    };
    QList<Item> items;
    QStringList folders;
    qint64 bytes = 0;
    // The first link found. What is behind one may be anywhere and as big as it likes, so there is no copy then.
    QString link;
    bool whole = false;
};

// All of a world but what a mod draws again by itself, and the note that somebody has it open.
CopyPlan planWorld(const QString& world, const QString& to, const std::atomic_bool* stop = nullptr);
// What the game needs besides: the mods and their settings, but no other world, picture, log or backup.
CopyPlan planGame(const QString& gameFolder, const QString& to, const std::atomic_bool* stop = nullptr);
// What the instance is made of.
CopyPlan planInstance(const QString& root, const QString& to, const std::atomic_bool* stop = nullptr);
void operator+=(CopyPlan& to, const CopyPlan& more);

// Copies for real. `error` says what went wrong. `told` hears the bytes done.
bool copy(const CopyPlan& plan, const std::atomic_bool* stop, const std::function<void(qint64)>& told, QString* error);

// The options of the copy: no sound, no welcome screens, and it goes on when its window is not in front.
QByteArray quietOptions(const QByteArray& options);

// Takes the copy away. `below` is the folder it has to be directly in. A link in it is removed, never followed.
bool removeCopy(const QString& folder, const QString& below);

// The chunks of a world and when each was saved, by dimension and region file.
using Heads = QHash<QString, QList<quint32>>;
Heads headsOf(const QString& world);
struct Changed {
    int saved = 0;     // written since
    int vanished = 0;  // there before and not now
};
Changed changedSince(const Heads& before, const Heads& after);

}  // namespace WorldTest
