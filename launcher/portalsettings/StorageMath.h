// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

namespace PortalSettings {

// One instance as the storage report sees it. Times are milliseconds since the
// epoch; lastPlayedMs is 0 for an instance nobody ever started.
struct InstanceUse {
    QString id;
    qint64 bytes = 0;
    qint64 lastPlayedMs = 0;
    qint64 createdMs = 0;
};

// Whole days since the instance was last started, or since it was added when it never was.
int idleDays(const InstanceUse& use, qint64 nowMs);

// An instance is stale when nothing has started it for `months` months. One with neither time
// known is never stale.
bool isStale(const InstanceUse& use, qint64 nowMs, int months);

// Biggest first; equal sizes keep their order so the list does not shuffle while sizes arrive.
void sortBiggestFirst(QList<InstanceUse>& uses);

struct Part {
    QString key;
    qint64 bytes = 0;
};

// Where the space goes, in the order the page draws it: instances, pool, caches,
// java, backups, then archives once there are any.
QList<Part> partsInOrder(qint64 instances, qint64 pool, qint64 caches, qint64 java, qint64 backups, qint64 archives);

qint64 totalOf(const QList<Part>& parts);

// What a plan to clear `count` of something would say: bytes of the instances that are stale.
qint64 staleBytes(const QList<InstanceUse>& uses, qint64 nowMs, int months);

}  // namespace PortalSettings
