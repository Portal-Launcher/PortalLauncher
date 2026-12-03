// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QImage>
#include <QList>
#include <QSize>
#include <QString>

namespace Portal {

// What an instance shows where it has no picture that can fill a card: a flat
// ground in a colour of its own icon, with the icon and the game version set on
// it. Everything here is plain values, so it can be tested without the launcher.
namespace Poster {

// The few colours a small picture is made of, the most used first. Pixels that
// are see-through do not count, and shades that sit close together are one colour.
QList<QColor> swatches(const QImage& picture, int most = 5);

struct Colors {
    // The surface. Always dark enough for white text, in both themes.
    QColor ground;
    // The same hue a step lighter, for the large numerals that sit tone on tone.
    QColor accent;
    // A step darker, for the plate under the icon.
    QColor plate;
    bool operator==(const Colors&) const = default;
};

// The colours for one instance. The name picks which of the swatches becomes
// the ground, so two instances with the same icon do not have to look alike.
Colors colors(const QList<QColor>& swatches, const QString& name);

// A picture either fills the box (cropped) or is placed on the ground at a
// size it can bear. Small pictures and square logos are placed.
enum class Fit { Fill, Place };
Fit fit(const QSize& picture);

// How many times a pixel-art icon of `native` pixels goes into `room` pixels:
// a whole number, so its pixels stay square. 0 means the icon is as large as
// the room or larger and is simply scaled down.
int pixelScale(int native, int room);

// Whether a screenshot is of a menu and not of the game: an inventory, the pause
// screen, a quest book. People press F2 with one open as often as not, and a
// menu makes a poor cover. Menus are drawn in flat neutral greys, which a lit
// world has next to none of, so those are what is counted.
bool looksLikeMenu(const QImage& shot);

// Swatches as they are kept between runs: "#rrggbb,#rrggbb".
QString encode(const QList<QColor>& swatches);
QList<QColor> decode(const QString& text);

}  // namespace Poster

}  // namespace Portal
