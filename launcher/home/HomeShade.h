// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QImage>
#include <QString>

// The colour the banner on Home is darkened in: that of the part of its picture the words stand on.
namespace Portal::Home {

// The colour of the left of a picture. Colourful parts count for more, so that a little grey does not make it muddy.
// Transparent when there is no picture.
QColor colorBehindWords(const QImage& picture);
// The same for a file or a resource, which is read small. Safe to call from a worker thread.
QColor colorBehindWords(const QString& path);

}  // namespace Portal::Home
