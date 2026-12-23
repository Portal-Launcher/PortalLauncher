// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QSize>
#include <QString>

class QImageReader;

// Pictures that came from somebody else: with a pack, a mod or a world, or from a site. Only what is png, jpeg, gif, webp or
// bmp inside is opened, whatever its name says. Portal's own icons and the player's icons folder do not go through here, so
// an SVG, which is a document more than a picture, keeps working there.
namespace ForeignPicture {

// To ask before anything else is asked of the reader, its size included. It goes by the contents from then on.
bool accepts(QImageReader& reader);
bool accepts(const QString& path);
bool accepts(const QByteArray& bytes);

// Nothing when it is not one of those, or damaged.
QImage read(const QString& path);
QImage read(const QByteArray& bytes);
QPixmap pixmap(const QByteArray& bytes);
QIcon icon(const QString& path);
QSize size(const QString& path);

}  // namespace ForeignPicture
