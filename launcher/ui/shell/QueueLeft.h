// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QTimer>

#include "discover/InstallsLeft.h"

namespace Portal {

class Discover;
class Library;
class Window;

// Writes down what Discover's queue still has to put in, and offers it once in the bell after a start that found some
// left over. Nothing is ever installed without the player saying so: the instance may have changed since.
class QueueLeft : public QObject {
    Q_OBJECT
   public:
    ~QueueLeft() override;
    static QueueLeft* of(Window* window);
    // The queue has changed.
    static void touched(Discover* discover);

   private:
    explicit QueueLeft(Window* window);

    void look();
    void offer(int tries);
    void carryOn();
    void write();

    Window* m_window;
    Library* m_library;
    // From before this start, until the player has answered.
    QList<Discovery::InstallLeft> m_before;
    QList<Discovery::InstallLeft> m_now;
    QTimer m_soon;
    // Portal was told to stop everything and close: what that takes off the queue was not called off by the player.
    bool m_leaving = false;

    static QueueLeft* s_active;
};

}  // namespace Portal
