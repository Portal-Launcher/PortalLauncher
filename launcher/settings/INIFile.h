// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2023 flowln <flowlnlnln@gmail.com>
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
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#pragma once

#include <QIODevice>
#include <QString>
#include <QVariant>
#include <optional>

#include <QJsonArray>
#include <QJsonDocument>

// Sectionless INI parser (for instance config files)
class INIFile : public QMap<QString, QVariant> {
   public:
    // Where settings are put together before they go into their file: Portal's own data folder. There can be sign-ins and
    // passwords in them, and a Portal on a stick must leave none of them on the PC it was used on. To be said once, before
    // anything is read; until then it is the PC's temp folder. What a Portal that was killed left there goes.
    static void workIn(const QString& folder);

    explicit INIFile();

    enum class Load {
        Read,
        Missing,
        Unreadable,  // there, but another program has it, or the drive could not give it back
    };
    // `tries` more than one waits 50 ms between them for whoever has the file.
    Load load(const QString& fileName, int tries = 5);

    // True only for Load::Read.
    bool loadFile(const QString& fileName);
    bool loadFile(const QByteArray& data);
    bool saveFile(const QString& fileName, int tries = 5);

    QVariant get(const QString& key, QVariant def) const;
    void set(const QString& key, QVariant val);

    // Parts of it could not be read at load(): a copy is kept, and what is here is what could.
    bool wasDamaged() const { return m_damaged; }

   private:
    bool m_damaged = false;
    // Reads `path`, which is `fileName` itself or a copy with its unreadable lines left out.
    bool loadReadable(const QString& path, const QString& fileName);
    // The file as it would be saved.
    std::optional<QByteArray> written() const;
    bool isEmptyButForVersion() const;
};
