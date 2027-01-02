// SPDX-License-Identifier: GPL-3.0-only
#include "ShellApp.h"

#include <QPixmapCache>
#include <QQmlEngine>
#include <QQuickWindow>

#include "skin/SkinStills.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Portal {

// The launcher has been out of sight for a while. What the window no longer uses is handed
// back to the system here. Beside a running game (`page`) the rest of what the process holds
// is left for the system to page out as the game needs the room: it comes back on its own
// the next time something touches it.
void App::rest(bool page)
{
    if (m_window) {
        if (QQmlEngine* engine = qmlEngine(m_window)) {
            engine->collectGarbage();
            // The compiled pages nothing uses any more.
            engine->trimComponentCache();
        }
        // Glyph caches and the graphics resources nothing on screen uses; made again when drawn.
        if (auto* quick = qobject_cast<QQuickWindow*>(m_window))
            quick->releaseResources();
    }
    SkinKit::releaseStills();
    QPixmapCache::clear();
#ifndef Q_OS_WIN
    Q_UNUSED(page)
#endif
#ifdef Q_OS_WIN
    // Every heap gives back the blocks nothing is in.
    HEAP_OPTIMIZE_RESOURCES_INFORMATION all{};
    all.Version = HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION;
    HeapSetInformation(nullptr, HeapOptimizeResources, &all, sizeof(all));
    if (page)
        SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
#endif
}

// Qt keeps every page it has read, also one that failed, and hands out the same failure again without
// looking at the file. Only what nothing uses is dropped, so pages that are open or being built stay.
void App::forgetFailedPages()
{
    if (QQmlEngine* engine = m_window ? qmlEngine(m_window) : nullptr)
        engine->trimComponentCache();
}

}  // namespace Portal
