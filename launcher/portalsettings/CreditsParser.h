// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace PortalSettings {

struct CreditSection {
    QString title;
    QStringList names;
};

// Reads the credits document the About dialog shows: a heading per group and
// one paragraph per person. Only names are kept, never the links or addresses
// that follow them, and lines that are sentences instead of names are skipped.
QList<CreditSection> parseCredits(const QString& html);

}  // namespace PortalSettings
