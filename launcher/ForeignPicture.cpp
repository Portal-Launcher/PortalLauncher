// SPDX-License-Identifier: GPL-3.0-only
#include "ForeignPicture.h"

#include <QBuffer>
#include <QImageReader>
#include <QList>

namespace ForeignPicture {

bool accepts(QImageReader& reader)
{
    static const QList<QByteArray> kinds{ "png", "jpeg", "jpg", "gif", "webp", "bmp" };
    reader.setDecideFormatFromContent(true);
    return kinds.contains(reader.format());
}

bool accepts(const QString& path)
{
    QImageReader reader(path);
    return accepts(reader);
}

bool accepts(const QByteArray& bytes)
{
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    return accepts(reader);
}

QImage read(const QString& path)
{
    QImageReader reader(path);
    return accepts(reader) ? reader.read() : QImage();
}

QImage read(const QByteArray& bytes)
{
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    return accepts(reader) ? reader.read() : QImage();
}

QPixmap pixmap(const QByteArray& bytes)
{
    return QPixmap::fromImage(read(bytes));
}

QIcon icon(const QString& path)
{
    return QIcon(QPixmap::fromImage(read(path)));
}

QSize size(const QString& path)
{
    QImageReader reader(path);
    return accepts(reader) ? reader.size() : QSize();
}

}  // namespace ForeignPicture
