// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QGuiApplication>
#include <QRect>
#include <QScreen>
#include <QSize>
#include <QString>
#include <QStringList>

namespace Portal {

// Where the window opens, given the shape saved the last time and the part of
// the screen a window may use.
//
// A saved shape as large as the screen is not a size anybody chose: it is what
// a maximize used to leave behind, and opening with it gave a window that
// filled the screen without being maximized, edges hanging off the sides. Such
// a shape, one larger than the screen, and one smaller than the window may be
// are all replaced by the usual size in the middle of the screen. A shape that
// fits is kept, and moved only as far as it takes to be wholly on the screen.
inline QRect openingRect(const QRect& saved, const QRect& screen, const QSize& usual, const QSize& least)
{
    constexpr int nearly = 16;
    const QSize room = screen.size();
    const QSize had = saved.size();
    const bool fills = had.width() >= room.width() - nearly && had.height() >= room.height() - nearly;
    const bool over = had.width() > room.width() || had.height() > room.height();
    const bool under = had.width() < least.width() || had.height() < least.height();

    if (!saved.isValid() || fills || over || under) {
        const QSize size = usual.boundedTo(room);
        return QRect(screen.x() + (room.width() - size.width()) / 2, screen.y() + (room.height() - size.height()) / 2, size.width(), size.height());
    }

    const int x = qBound(screen.left(), saved.x(), screen.right() - had.width() + 1);
    const int y = qBound(screen.top(), saved.y(), screen.bottom() - had.height() + 1);
    return QRect(x, y, had.width(), had.height());
}

// The screen a saved shape is mostly on. Null when that screen is not there any more, or nothing was saved.
inline const QScreen* screenOf(const QRect& saved)
{
    const QScreen* home = nullptr;
    qint64 most = 0;
    for (const QScreen* screen : QGuiApplication::screens()) {
        const QRect shared = screen->availableGeometry().intersected(saved);
        const qint64 area = shared.isValid() ? qint64(shared.width()) * shared.height() : 0;
        if (area > most) {
            most = area;
            home = screen;
        }
    }
    return home;
}

// A window's shape and whether it was maximized, as one line in the settings: "x,y,width,height,1".
struct SavedPlace {
    QRect rect;
    bool maximized = false;

    static SavedPlace read(const QString& text)
    {
        const QStringList parts = text.split(QLatin1Char(','));
        if (parts.size() != 5)
            return {};
        return { QRect(parts[0].toInt(), parts[1].toInt(), parts[2].toInt(), parts[3].toInt()), parts[4] == QLatin1String("1") };
    }
    QString text() const
    {
        return QStringLiteral("%1,%2,%3,%4,%5").arg(rect.x()).arg(rect.y()).arg(rect.width()).arg(rect.height()).arg(maximized ? 1 : 0);
    }
};

}  // namespace Portal
