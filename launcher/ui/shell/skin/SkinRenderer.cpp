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

#include "SkinRenderer.h"

#include "SkinView.h"

void SkinRenderer::initialize(QRhiCommandBuffer* cb)
{
    if (!m_painter.ready(rhi()))
        m_painter.create(rhi(), cb);
    // Called again whenever the target is remade, which can change what the pipelines must match.
    m_painter.useTarget(renderTarget());
}

void SkinRenderer::synchronize(QQuickRhiItem* item)
{
    static_cast<SkinView*>(item)->takeFrame(m_frame, m_uploads);
}

void SkinRenderer::render(QRhiCommandBuffer* cb)
{
    m_painter.draw(cb, renderTarget(), m_frame, m_uploads);
}
