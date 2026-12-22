// SPDX-License-Identifier: GPL-3.0-only
#include "ModrinthSharedTurn.h"

#include <QCoreApplication>
#include <QDir>

namespace ModrinthShared {

PackTurn* PackTurn::get()
{
    static PackTurn* instance = new PackTurn();
    if (!instance->parent() && qApp)
        instance->setParent(qApp);
    return instance;
}

bool PackTurn::take(const QString& instanceRoot, QObject* who, std::function<void()> go)
{
    const QString key = QDir::cleanPath(instanceRoot).toLower();
    // gone without a word, cancelled in the middle for one: its turn is over
    connect(who, &QObject::destroyed, this, &PackTurn::done, Qt::UniqueConnection);
    Line& line = m_lines[key];
    if (line.now) {
        line.next.append({ who, std::move(go) });
        return true;
    }
    line.now = who;
    go();
    return false;
}

void PackTurn::done(QObject* who)
{
    for (const QString& key : m_lines.keys()) {
        Line& line = m_lines[key];
        line.next.removeIf([who](const Waiting& one) { return !one.who || one.who == who; });
        if (line.now == who) {
            line.now = nullptr;
            // from the event loop: the one that is done is still saying so
            QMetaObject::invokeMethod(this, [this, key] { advance(key); }, Qt::QueuedConnection);
        }
    }
}

void PackTurn::advance(const QString& key)
{
    const auto at = m_lines.find(key);
    if (at == m_lines.end() || at->now)
        return;
    while (!at->next.isEmpty()) {
        const Waiting one = at->next.takeFirst();
        if (!one.who)
            continue;
        at->now = one.who;
        one.go();
        return;
    }
    m_lines.erase(at);
}

bool PackTurn::busy(const QString& instanceRoot) const
{
    const auto at = m_lines.constFind(QDir::cleanPath(instanceRoot).toLower());
    return at != m_lines.constEnd() && at->now;
}

}  // namespace ModrinthShared
