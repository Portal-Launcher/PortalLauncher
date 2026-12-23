// SPDX-License-Identifier: GPL-3.0-only
#include "WearPlan.h"

namespace Wardrobe {

QString variantName(bool slim)
{
    return slim ? QStringLiteral("SLIM") : QStringLiteral("CLASSIC");
}

bool sameLook(const QImage& a, const QImage& b)
{
    if (a.isNull() || b.isNull() || a.size() != b.size())
        return false;
    const QImage left = a.convertToFormat(QImage::Format_ARGB32);
    const QImage right = b.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < left.height(); y++) {
        const QRgb* one = reinterpret_cast<const QRgb*>(left.constScanLine(y));
        const QRgb* two = reinterpret_cast<const QRgb*>(right.constScanLine(y));
        for (int x = 0; x < left.width(); x++) {
            if (qAlpha(one[x]) == 0 && qAlpha(two[x]) == 0)
                continue;
            if (one[x] != two[x])
                return false;
        }
    }
    return true;
}

WearPlan planWear(const OnAccount& now, const Wanted& wanted)
{
    WearPlan plan;
    plan.variant = variantName(wanted.slim);
    plan.capeId = wanted.capeOwned ? wanted.capeId : now.capeId;
    // The picture on the account is only known when it was downloaded; without it the skin is sent again.
    const bool skinIsThere = !now.skin.isNull() && sameLook(now.skin, wanted.skin);
    plan.uploadSkin = !skinIsThere || now.slim != wanted.slim;
    plan.changeCape = now.capeId != plan.capeId;
    return plan;
}

}  // namespace Wardrobe
