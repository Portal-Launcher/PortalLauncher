// SPDX-License-Identifier: GPL-3.0-only
#include "InstancePoster.h"

#include <QHash>
#include <QStringList>

#include <algorithm>

namespace Portal::Poster {

namespace {

// FNV-1a with a final mix, so names that differ in one letter land apart.
quint32 spread(const QString& text)
{
    quint32 h = 2166136261u;
    for (const QChar c : text) {
        h ^= c.unicode();
        h *= 16777619u;
    }
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return h;
}

int distance(const QColor& a, const QColor& b)
{
    return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue());
}

QColor shaped(const QColor& from, double lightness)
{
    float h = 0, s = 0, l = 0;
    from.getHslF(&h, &s, &l);
    // A grey stays grey: giving it a hue it never had would be inventing a colour.
    const double saturation = s < 0.08 ? s : std::clamp<double>(s, 0.2, 0.44);
    return QColor::fromHslF(h < 0 ? 0 : h, static_cast<float>(saturation), static_cast<float>(lightness));
}

}  // namespace

QList<QColor> swatches(const QImage& picture, int most)
{
    if (picture.isNull() || most <= 0)
        return {};
    // Nearest neighbour on purpose: averaging would make colours the picture does not have.
    QImage small = picture.width() > 48 || picture.height() > 48 ? picture.scaled(48, 48, Qt::KeepAspectRatio, Qt::FastTransformation) : picture;
    small = small.convertToFormat(QImage::Format_ARGB32);

    struct Bucket {
        quint64 r = 0, g = 0, b = 0, n = 0;
    };
    QHash<int, Bucket> buckets;
    for (int y = 0; y < small.height(); y++) {
        const QRgb* line = reinterpret_cast<const QRgb*>(small.constScanLine(y));
        for (int x = 0; x < small.width(); x++) {
            const QRgb pixel = line[x];
            if (qAlpha(pixel) < 128)
                continue;
            Bucket& bucket = buckets[((qRed(pixel) >> 4) << 8) | ((qGreen(pixel) >> 4) << 4) | (qBlue(pixel) >> 4)];
            bucket.r += static_cast<quint64>(qRed(pixel));
            bucket.g += static_cast<quint64>(qGreen(pixel));
            bucket.b += static_cast<quint64>(qBlue(pixel));
            bucket.n++;
        }
    }

    struct Found {
        QColor color;
        quint64 n = 0;
        int key = 0;
    };
    QList<Found> found;
    found.reserve(buckets.size());
    for (auto it = buckets.cbegin(); it != buckets.cend(); ++it) {
        const Bucket& b = it.value();
        found.append({ QColor(static_cast<int>(b.r / b.n), static_cast<int>(b.g / b.n), static_cast<int>(b.b / b.n)), b.n, it.key() });
    }
    // The key breaks ties, so the answer does not depend on the order a hash walks in.
    std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.n != b.n ? a.n > b.n : a.key < b.key; });

    QList<QColor> out;
    for (const Found& candidate : std::as_const(found)) {
        const bool close = std::any_of(out.cbegin(), out.cend(), [&](const QColor& kept) { return distance(kept, candidate.color) < 72; });
        if (close)
            continue;
        out.append(candidate.color);
        if (out.size() >= most)
            break;
    }
    return out;
}

Colors colors(const QList<QColor>& swatches, const QString& name)
{
    // No picture to read: a neutral that belongs to neither theme.
    QColor base(58, 58, 66);
    if (!swatches.isEmpty()) {
        // Among the three most used. A colour that is nearly black or white says
        // little about the icon, so it only wins when nothing else is on offer.
        QList<QColor> telling;
        for (const QColor& colour : swatches.mid(0, 3)) {
            if (colour.lightnessF() > 0.1f && colour.lightnessF() < 0.92f)
                telling.append(colour);
        }
        if (telling.isEmpty())
            telling = swatches.mid(0, 1);
        base = telling.at(static_cast<int>(spread(name) % static_cast<quint32>(telling.size())));
    }
    Colors out;
    // Around a quarter: white text reads on it and it still has a colour.
    const double lightness = std::clamp<double>(base.lightnessF() * 0.58, 0.18, 0.27);
    out.ground = shaped(base, lightness);
    out.accent = shaped(base, lightness + 0.1);
    out.plate = shaped(base, lightness - 0.07);
    return out;
}

Fit fit(const QSize& picture)
{
    if (!picture.isValid() || picture.isEmpty())
        return Fit::Place;
    // A card is about 300 pixels wide and the page header five times that. Under
    // these sizes a picture would be blown up; a square one would lose half of itself.
    if (picture.width() < 480 || picture.height() < 270)
        return Fit::Place;
    const double aspect = static_cast<double>(picture.width()) / picture.height();
    return aspect < 1.25 ? Fit::Place : Fit::Fill;
}

int pixelScale(int native, int room)
{
    if (native <= 0 || room <= 0 || native * 2 > room)
        return 0;
    return room / native;
}

bool looksLikeMenu(const QImage& shot)
{
    // Read on a coarse grid without blending, so a flat panel stays exactly flat.
    constexpr int cols = 192;
    constexpr int rows = 108;
    if (shot.isNull() || shot.width() < cols || shot.height() < rows)
        return false;
    int flat = 0;
    for (int row = 0; row < rows; row++) {
        const int y = (2 * row + 1) * shot.height() / (2 * rows);
        QRgb before = 0;
        bool beforeGrey = false;
        for (int col = 0; col < cols; col++) {
            const int x = (2 * col + 1) * shot.width() / (2 * cols);
            const QRgb here = shot.pixel(x, y) | 0xff000000;
            const int value = qRed(here);
            // Neither the dark of a night sky nor the white of a cloud: the grey of a panel or a button.
            const bool grey = value == qGreen(here) && value == qBlue(here) && value >= 90 && value <= 230;
            if (grey && beforeGrey && here == before)
                flat++;
            before = here;
            beforeGrey = grey;
        }
    }
    // Game views measured 0 to 0.1 percent, the pause screen and books 0.6 to 1.2, inventories 5 and up.
    return flat * 250 >= cols * rows;
}

QString encode(const QList<QColor>& swatches)
{
    QStringList names;
    for (const QColor& colour : swatches)
        names.append(colour.name());
    return names.join(QLatin1Char(','));
}

QList<QColor> decode(const QString& text)
{
    QList<QColor> out;
    for (const QString& name : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QColor colour(name);
        if (colour.isValid())
            out.append(colour);
    }
    return out;
}

}  // namespace Portal::Poster
