// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>

#include "packsource/PackPieces.h"

namespace Recipes {

// Which files of a mod's jar say what it adds: its items, how they are made and what they look like. Mostly a small
// part of it, the rest is code, sounds and what is drawn in the world.
QList<PackPieces::Entry> aboutItems(const QList<PackPieces::Entry>& jar, const QString& language);

}  // namespace Recipes
