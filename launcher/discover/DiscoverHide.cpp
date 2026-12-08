// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverHide.h"

namespace Discovery {

Thinned thinPage(const QList<QVariantMap>& rows,
                 const std::function<bool(const QVariantMap&)>& installed,
                 bool hiding,
                 int shownThisPage,
                 int pageSize,
                 int refills,
                 bool more)
{
    Thinned out;
    for (const QVariantMap& row : rows) {
        if (hiding && installed && installed(row)) {
            out.hidden++;
            continue;
        }
        out.shown.append(row);
    }
    const int shown = shownThisPage + static_cast<int>(out.shown.size());
    out.askAgain = hiding && more && shown < pageSize && refills < kMostRefills;
    return out;
}

}  // namespace Discovery
