// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QImage>
#include <QString>

// Working out what putting a skin on the account takes, before anything is sent.
// Minecraft has two separate requests, one for the skin (with its arm style) and
// one for the cape, and a request that changes nothing is a request not worth
// sending (the skin service limits how often it will answer).
namespace Wardrobe {

// What the account has now.
struct OnAccount {
    QImage skin;  // null when the account's skin picture is not known
    bool slim = false;
    QString capeId;  // empty for no cape
};

// What the person wants.
struct Wanted {
    QImage skin;
    bool slim = false;
    QString capeId;
    bool capeOwned = true;  // a cape the account does not have cannot be put on: the one on now stays
};

struct WearPlan {
    bool uploadSkin = false;
    bool changeCape = false;
    QString variant;  // "CLASSIC" or "SLIM", as the skin service says it
    QString capeId;   // the cape to equip, empty to take it off

    bool isEmpty() const { return !uploadSkin && !changeCape; }
};

WearPlan planWear(const OnAccount& now, const Wanted& wanted);

// Whether two skin pictures show the same figure. The colour of a pixel that
// cannot be seen does not count, because saving a picture may change it.
bool sameLook(const QImage& a, const QImage& b);

QString variantName(bool slim);

}  // namespace Wardrobe
