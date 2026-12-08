// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QVariantMap>

#include <functional>

namespace Discovery {

// Browsing for an instance with what it already has left out: what one page of
// results comes to, and whether another page should be asked for so the page
// a person sees is not left half empty. Asking stops after a few pages in a row,
// so a search where nearly everything is installed never runs on without end.
struct Thinned {
    QList<QVariantMap> shown;
    int hidden = 0;
    bool askAgain = false;
};

constexpr int kMostRefills = 4;

Thinned thinPage(const QList<QVariantMap>& rows,
                 const std::function<bool(const QVariantMap&)>& installed,
                 bool hiding,
                 int shownThisPage,
                 int pageSize,
                 int refills,
                 bool more);

}  // namespace Discovery
