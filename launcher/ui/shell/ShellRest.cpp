// SPDX-License-Identifier: GPL-3.0-only
#include "ShellApp.h"

#include <QPixmapCache>
#include <QQmlEngine>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <malloc.h>
#include <windows.h>
#endif

namespace Portal {

// The launcher has been behind a running game for a while. What the window no longer
// uses is handed back to the system here, and the rest of what the process holds is left
// for the system to page out as the game needs the room: it comes back on its own the
// next time something touches it.
void App::rest()
{
    if (m_window) {
        if (QQmlEngine* engine = qmlEngine(m_window)) {
            engine->collectGarbage();
            // The compiled pages nothing uses any more.
            engine->trimComponentCache();
        }
    }
    QPixmapCache::clear();
#ifdef Q_OS_WIN
    _heapmin();
    HeapCompact(GetProcessHeap(), 0);
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
#endif
}

}  // namespace Portal
