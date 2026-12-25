// SPDX-License-Identifier: GPL-3.0-only
#include "HomeShade.h"

#include <QImageReader>
#include <QUrlQuery>

#include <algorithm>

#include "discover/DiscoverParse.h"

namespace Portal::Home {

QColor colorBehindWords(const QImage& picture)
{
    if (picture.isNull())
        return QColor(Qt::transparent);
    // The words and the dark behind them take a little less than half of the banner.
    const QImage left = picture.copy(0, 0, std::max(1, picture.width() * 45 / 100), picture.height())
                            .scaled(24, 18, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                            .convertToFormat(QImage::Format_RGB32);
    qint64 r = 0, g = 0, b = 0, total = 0;
    for (int y = 0; y < left.height(); y++) {
        const QRgb* line = reinterpret_cast<const QRgb*>(left.constScanLine(y));
        for (int x = 0; x < left.width(); x++) {
            const auto [least, most] = std::minmax({ qRed(line[x]), qGreen(line[x]), qBlue(line[x]) });
            const int weight = 4 + most - least;
            r += qRed(line[x]) * weight;
            g += qGreen(line[x]) * weight;
            b += qBlue(line[x]) * weight;
            total += weight;
        }
    }
    return QColor(static_cast<int>(r / total), static_cast<int>(g / total), static_cast<int>(b / total));
}

QColor colorBehindWords(const QString& path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize full = reader.size();
    if (full.isValid())
        reader.setScaledSize(full.scaled(96, 54, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    return colorBehindWords(reader.read());
}

QString pictureFile(const QUrl& picture, const std::function<QString(const QString&)>& kept)
{
    if (picture.scheme() == QLatin1String("qrc"))
        return QLatin1Char(':') + picture.path();
    if (picture.scheme() != QLatin1String("image"))
        return picture.toLocalFile();
    if (picture.host() == QLatin1String("discover"))
        return kept(Discovery::remoteImageUrl(picture.path(QUrl::FullyEncoded).mid(1)));
    if (picture.path() == QLatin1String("/file"))
        return QUrlQuery(picture).queryItemValue(QStringLiteral("path"), QUrl::FullyDecoded);
    return {};
}

}  // namespace Portal::Home
