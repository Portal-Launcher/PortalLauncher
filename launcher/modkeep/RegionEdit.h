// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>

namespace ModKeep {

// Puts other chunks into a region file, by their place in it (0 to 1023), each unpacked. All others stay byte for byte what
// they are. The new file is written beside the old one, read back and compared, and then takes its place in one step. False
// leaves the region as it was. Hold the world meanwhile, see WorldSpace::WorldHold.
bool putChunks(const QString& region, const QHash<int, QByteArray>& chunks);

}  // namespace ModKeep
