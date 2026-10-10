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

#include "SkinTypes.h"

#include "SkinBrush.h"
#include "SkinCanvas.h"
#include "SkinDocument.h"
#include "SkinStills.h"
#include "SkinView.h"

#include <QtQml>

static void initSkinResources()
{
    Q_INIT_RESOURCE(skin);
}

namespace SkinKit {

void registerTypes(const char* uri)
{
    // The shaders ride along as a resource; this keeps them when the code is linked from a static library.
    initSkinResources();
    qmlRegisterType<SkinView>(uri, 1, 0, "SkinView");
    qmlRegisterType<SkinDocument>(uri, 1, 0, "SkinDocument");
    qmlRegisterType<SkinCanvas>(uri, 1, 0, "SkinCanvas");
    qmlRegisterType<SkinBrush>(uri, 1, 0, "SkinBrush");
    qmlRegisterSingletonType<SkinStills>(uri, 1, 0, "SkinStills", [](QQmlEngine*, QJSEngine*) -> QObject* { return new SkinStills; });
}

void registerProviders(QQmlEngine* engine)
{
    engine->addImageProvider(QStringLiteral("skinstill"), new SkinStillProvider);
    engine->addImageProvider(QStringLiteral("capeface"), new SkinCapeProvider);
}

}  // namespace SkinKit
