// SPDX-License-Identifier: GPL-3.0-only
/*
 *  PrismLauncher - Minecraft Launcher
 *  Copyright (C) 2022 Jan Drögehoff <sentrycraft123@gmail.com>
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

#include <QString>
#include <QStringList>

namespace LibraryUtils {

QString findMangoHud();

// A file's address with $LIB in it, as the system's loader reads it, with the folder it stands for on this system.
// Unchanged when there is no such file.
QString withLibFolder(const QString& path);

QString find(QString libName);
// The first of these the system can load, or that is a file; empty when none is.
QString findFirst(const QStringList& names);
QString firstFile(const QStringList& paths);
}  // namespace LibraryUtils
