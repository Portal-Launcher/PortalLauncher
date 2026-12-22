// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  The server list hook of the sync engine, on top of the launcher's own
 *  servers.dat helper. It only ever appends servers an instance does not have;
 *  nothing already in an instance's list is moved or removed.
 */
#pragma once

#include "minecraft/sync/SyncTypes.h"

namespace PrivateServers {
class Store;
}

namespace Sync {

class ServersDatMerger : public WholeFileMerger {
   public:
    // Servers that are kept private stay with the instance they are in.
    std::optional<QByteArray> toShare(const QByteArray& file) override;
    static std::optional<QByteArray> toShare(const QByteArray& file, const PrivateServers::Store& kept);
    int missingCount(const QString& from, const QString& into) override;
    bool readable(const QString& path) override;
    bool merge(const QString& from, const QString& into, QString* error) override;
};

}  // namespace Sync
