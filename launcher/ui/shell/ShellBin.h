// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

namespace Portal::Bin {

// Sends a file or folder to the recycle bin and says where it went. Everything the new window
// throws away goes through here, so a scripted run can never reach the real bin: there a
// folder inside the data folder stands in for it ("scripted-bin"). Safe from any thread.
bool toBin(const QString& path, QString* where = nullptr);

// Scripted runs only: makes the stand-in refuse, the way a bin on a drive without one does.
// Also set from the start by PORTAL_UI_BIN=refuse.
void setRefusing(bool refuse);
bool refusing();
// Tests only, before anything is deleted: this folder takes the place of the bin.
void setStandIn(const QString& folder);

}  // namespace Portal::Bin
