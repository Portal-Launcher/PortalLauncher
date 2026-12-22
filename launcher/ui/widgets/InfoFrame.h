// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2023 Trial97 <alexandru.tripon97@gmail.com>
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

#include <QFrame>

#include "minecraft/mod/DataPack.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/ResourcePack.h"
#include "minecraft/mod/TexturePack.h"

namespace Ui {
class InfoFrame;
}

class InfoFrame : public QFrame {
    Q_OBJECT

   public:
    InfoFrame(QWidget* parent = nullptr);
    ~InfoFrame() override;

    /// Any words, from wherever: they are shown as they are.
    void setWords(const QString& name, const QString& description);

    void clear();

    void updateWithMod(Mod& m);
    void updateWithResource(Resource const& resource);
    void updateWithDataPack(DataPack& rp);
    void updateWithTexturePack(TexturePack& tp);

    // Everything shown here was written by strangers, and the labels show HTML: so these two are the only ways in.
    /// `input` as HTML with nothing in it but its own words, line breaks and Minecraft's colors and styles.
    static QString renderColorCodes(QString input);
    /// `html` as a link to `address`, or as it is when that is no web page.
    static QString linkTo(const QString& address, const QString& html);

   public slots:
    void descriptionEllipsisHandler(QString link);
    void licenseEllipsisHandler(QString link);
    void boxClosed(int result);

   private:
    // These take HTML, so only what went through renderColorCodes() and linkTo() may come here.
    void setName(QString text = {});
    void setDescription(QString text = {});
    void setImage(QPixmap img = {});
    void setLicense(QString text = {});
    void setIssueTracker(QString text = {});
    /// What fits, with a link to the rest at its end. `whole` keeps all of it for then.
    static QString shortened(const QString& html, QString& whole);
    void updateHiddenState();
    void resetScroll();

   private:
    Ui::InfoFrame* ui;
    QString m_description;
    QString m_license;
    class QMessageBox* m_current_box = nullptr;
};
