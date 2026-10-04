// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - Minecraft Launcher
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

class QQmlEngine;

namespace SkinKit {

// Makes SkinView, SkinDocument, SkinCanvas and the SkinStills helper available to QML as
// `import Portal.Skin`. Call once before the engine loads anything.
void registerTypes(const char* uri = "Portal.Skin");

// Gives an engine the `image://skinstill/` pictures that SkinStills.url() makes.
// Call once for each engine, after it is created.
void registerProviders(QQmlEngine* engine);

}  // namespace SkinKit
