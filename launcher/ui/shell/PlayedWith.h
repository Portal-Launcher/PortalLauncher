// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>

#include "discover/PlayedRecord.h"

namespace Portal {

class Discover;
class Library;
class Window;

// Writes down, when a game ends, what was in it and for how long (portal-played.json). Stays on this PC; only the minutes
// go out, and only with an answer the player gives. There from the start, and does nothing until a game was played.
class PlayedWith : public QObject {
    Q_OBJECT

   public:
    explicit PlayedWith(Window* window);
    static PlayedWith* of(Window* window);

    const Discovery::PlayedRecord& record() const { return m_record; }
    // Once every instance has been read: what the time before this record says of each project. Asked for from bindings, by
    // every row that is shown, so it is tried once in a while and not at once.
    void beginSoon(Discover* discover);

   signals:
    void changed();

   private:
    void beginWith(Discover* discover);
    void look();
    void ended(const QString& instanceId, qint64 before);
    void write();

    Window* m_window;
    Library* m_library;
    Discovery::PlayedRecord m_record;
    bool m_beginning = false;
    QHash<QString, qint64> m_playing;  // instance, and the hours it had when its game began
};

}  // namespace Portal
