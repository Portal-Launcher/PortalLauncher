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

#include "SkinFrame.h"

#include <QList>
#include <QSize>

#include <rhi/qrhi.h>

#include <memory>
#include <vector>

// What every figure on one graphics device has in common: the mesh, the
// sampler, the shaders and the pipelines. Built once, by whichever view draws
// first, and shared by all of them for as long as one of them is alive.
class SkinGpu {
   public:
    struct Pipelines {
        std::unique_ptr<QRhiGraphicsPipeline> solid;
        std::unique_ptr<QRhiGraphicsPipeline> blended;
        std::unique_ptr<QRhiGraphicsPipeline> ground;
    };

    // Render thread only. Uploads the mesh through `cb` when it has to build it.
    static std::shared_ptr<SkinGpu> acquire(QRhi* rhi, QRhiCommandBuffer* cb);

    ~SkinGpu();

    QRhi* rhi() const { return m_rhi; }
    QRhiBuffer* vertices() const { return m_vertices.get(); }
    QRhiBuffer* groundVertices() const { return m_groundVertices.get(); }
    QRhiSampler* sampler() const { return m_sampler.get(); }
    QRhiSampler* mapSampler() const { return m_mapSampler.get(); }
    // What the key light's picture of a figure is kept in. Unknown when the device has nothing that will do,
    // and then the ground goes without a shadow.
    QRhiTexture::Format mapFormat() const { return m_mapFormat; }
    // Pipelines for targets laid out like this one. Made on first use, then kept.
    const Pipelines* pipelinesFor(QRhiRenderTarget* target);
    // The pipeline that draws the light's picture. Every painter makes its picture the same way.
    QRhiGraphicsPipeline* shadowPipeline(QRhiRenderPassDescriptor* pass);

   private:
    explicit SkinGpu(QRhi* rhi) : m_rhi(rhi) {}
    void create(QRhiCommandBuffer* cb);

    struct Entry {
        QList<quint32> format;
        int samples = 1;
        Pipelines pipelines;
    };

    QRhi* m_rhi;
    QShader m_skinVertex;
    QShader m_skinFragment;
    QShader m_groundVertex;
    QShader m_groundFragment;
    QShader m_shadowVertex;
    QShader m_shadowFragment;
    QRhiTexture::Format m_mapFormat = QRhiTexture::UnknownFormat;
    std::unique_ptr<QRhiBuffer> m_vertices;
    std::unique_ptr<QRhiBuffer> m_groundVertices;
    std::unique_ptr<QRhiBuffer> m_layoutBuffer;
    std::unique_ptr<QRhiTexture> m_layoutTexture;
    std::unique_ptr<QRhiSampler> m_sampler;
    std::unique_ptr<QRhiSampler> m_mapSampler;
    // Stand-ins that give the pipelines their binding layout.
    std::unique_ptr<QRhiShaderResourceBindings> m_skinLayout;
    std::unique_ptr<QRhiShaderResourceBindings> m_groundLayout;
    std::vector<std::unique_ptr<Entry>> m_entries;
    std::unique_ptr<QRhiRenderPassDescriptor> m_shadowPass;
    std::unique_ptr<QRhiGraphicsPipeline> m_shadowPipeline;
};

// One figure's own state on the device: its uniforms, its textures and its
// outer layer. Draws through the shared SkinGpu into any target it is handed.
//
// It holds two looks. While one skin is replacing another both are drawn, each
// leaving out the texels that belong to the other.
class SkinPainter {
   public:
    ~SkinPainter();

    bool ready(QRhi* rhi) const { return m_gpu && m_gpu->rhi() == rhi; }
    // Render thread only. Safe to call again after the device changed.
    void create(QRhi* rhi, QRhiCommandBuffer* cb);
    // Call when the target is made or remade, before drawing into it.
    void useTarget(QRhiRenderTarget* target);
    void release();

    // One pass for the light's picture when there is a shadow to cast, then one for the picture itself:
    // uploads what is new, writes the uniforms, draws the ground and the figure.
    // `after` rides along with the end of the pass (a read back, for one).
    void draw(QRhiCommandBuffer* cb, QRhiRenderTarget* target, const SkinFrame& frame, SkinUploads& uploads,
              QRhiResourceUpdateBatch* after = nullptr);

   private:
    struct Dressed {
        std::unique_ptr<QRhiTexture> skin;
        std::unique_ptr<QRhiTexture> shade;
        std::unique_ptr<QRhiBuffer> shell;
        std::unique_ptr<QRhiBuffer> uniforms;
        std::unique_ptr<QRhiShaderResourceBindings> skinBindings;
        std::unique_ptr<QRhiShaderResourceBindings> capeBindings[2];
        std::unique_ptr<QRhiShaderResourceBindings> groundBindings;
        std::shared_ptr<const SkinKit::Shell> mesh;  // what is in `shell` now
        quint32 shellRoom = 0;
        bool slim = false;
        bool filled = false;
    };

    void dress(QRhiResourceUpdateBatch* batch, Dressed& look, const SkinKit::LookPtr& from);
    bool shown(const SkinKit::Box& box, const SkinFrame& frame, bool slim) const;
    void writeUniforms(QRhiResourceUpdateBatch* batch, const SkinFrame& frame, const Dressed& look, float role, bool map);
    bool ensureMap(const QSize& target);
    void bindGround();

    std::shared_ptr<SkinGpu> m_gpu;
    const SkinGpu::Pipelines* m_pipelines = nullptr;

    Dressed m_looks[2];
    int m_front = 0;
    std::unique_ptr<QRhiTexture> m_capeTexture[2];
    std::unique_ptr<QRhiBuffer> m_capeMesh;
    std::unique_ptr<QRhiBuffer> m_wings;
    int m_capeFront = 0;
    QSize m_capeSize = QSize(64, 32);

    // The key light's picture of the figure, for the shadow on the ground.
    std::unique_ptr<QRhiTexture> m_map;
    std::unique_ptr<QRhiRenderBuffer> m_mapDepth;
    std::unique_ptr<QRhiTextureRenderTarget> m_mapTarget;
    std::unique_ptr<QRhiRenderPassDescriptor> m_mapPass;
    std::unique_ptr<QRhiTexture> m_blankMap;
    int m_mapSize = 0;
};
