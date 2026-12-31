// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QString>

namespace Notices {

// For things that can happen over and over: a friend's world that opens, closes and opens again. Within `forMs` it is still
// the same news, so the notice about it keeps its stamp and is not said a second time.
class OnceAWhile {
   public:
    explicit OnceAWhile(qint64 forMs) : m_forMs(forMs) {}

    // When the news about `what` began: `now` when there was none for long enough.
    qint64 since(const QString& what, qint64 now)
    {
        const auto known = m_since.constFind(what);
        // A clock that was set back must not keep somebody quiet for longer.
        if (known != m_since.constEnd() && now >= *known && now - *known < m_forMs)
            return *known;
        m_since.insert(what, now);
        return now;
    }

   private:
    qint64 m_forMs;
    QHash<QString, qint64> m_since;
};

}  // namespace Notices
