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

#include "SkinGpu.h"

#include <QFile>

#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace {

// Mirrors the uniform block in the shaders (std140, only mat4 and vec4).
struct Uniforms {
    float projection[16];
    float view[16];
    float part[SkinKit::PartCount][16];
    float key[4];
    float fill[4];
    float ambient[4];
    float rim[4];
    float sheet[2][4];
    float fade[4];
    float cursor[2][4];
    float highlight[4];
    float floorTop[4];
    float floorSide[4];
    float floorLine[4];
    float shadow[4];
    float feet[4];
    float planted[4];
    float ground[4];
};
static_assert(sizeof(Uniforms) == 11 * 64 + 17 * 16, "uniform block layout drifted from the shaders");

constexpr int GroundSegments = 72;

QShader loadShader(const QString& name)
{
    QFile file(QStringLiteral(":/portal/skin/shaders/") + name);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning("SkinView: missing shader %s", qPrintable(name));
        return {};
    }
    return QShader::fromSerialized(file.readAll());
}

void put(float out[16], const QMatrix4x4& m)
{
    std::memcpy(out, m.constData(), 16 * sizeof(float));
}

void put(float out[4], const QColor& c)
{
    out[0] = c.redF();
    out[1] = c.greenF();
    out[2] = c.blueF();
    out[3] = c.alphaF();
}

void put(float out[4], const QRectF& r)
{
    out[0] = float(r.left());
    out[1] = float(r.top());
    out[2] = float(r.right());
    out[3] = float(r.bottom());
}

// A unit disc, the wall under its rim, and a square for the shadow alone.
std::vector<float> groundMesh(int& discCount, int& wallCount)
{
    std::vector<float> v;
    auto add = [&v](float x, float y, float z, float kind) { v.insert(v.end(), { x, y, z, kind }); };
    const float step = 6.2831853f / GroundSegments;
    for (int i = 0; i < GroundSegments; i++) {
        const float a = i * step;
        const float b = (i + 1) * step;
        add(0, 0, 0, 0);
        add(std::cos(b), 0, std::sin(b), 0);
        add(std::cos(a), 0, std::sin(a), 0);
    }
    discCount = GroundSegments * 3;
    for (int i = 0; i < GroundSegments; i++) {
        const float a = i * step;
        const float b = (i + 1) * step;
        add(std::cos(a), 0, std::sin(a), 1);
        add(std::cos(b), 0, std::sin(b), 1);
        add(std::cos(b), -1, std::sin(b), 1);
        add(std::cos(a), 0, std::sin(a), 1);
        add(std::cos(b), -1, std::sin(b), 1);
        add(std::cos(a), -1, std::sin(a), 1);
    }
    wallCount = GroundSegments * 6;
    const float reach = 1.5f;
    add(-reach, 0, -reach, 2);
    add(-reach, 0, reach, 2);
    add(reach, 0, reach, 2);
    add(-reach, 0, -reach, 2);
    add(reach, 0, reach, 2);
    add(reach, 0, -reach, 2);
    return v;
}

QRhiGraphicsPipeline::TargetBlend premultiplied()
{
    QRhiGraphicsPipeline::TargetBlend blend;
    blend.enable = true;
    blend.srcColor = QRhiGraphicsPipeline::One;
    blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    blend.srcAlpha = QRhiGraphicsPipeline::One;
    blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    return blend;
}

// One SkinGpu per device. The map only watches: a SkinGpu lives as long as a painter holds it.
std::mutex gpuLock;
std::unordered_map<QRhi*, std::weak_ptr<SkinGpu>>& gpuTable()
{
    static std::unordered_map<QRhi*, std::weak_ptr<SkinGpu>> table;
    return table;
}

}  // namespace

std::shared_ptr<SkinGpu> SkinGpu::acquire(QRhi* rhi, QRhiCommandBuffer* cb)
{
    std::lock_guard<std::mutex> lock(gpuLock);
    auto& slot = gpuTable()[rhi];
    if (auto known = slot.lock())
        return known;
    std::shared_ptr<SkinGpu> made(new SkinGpu(rhi));
    made->create(cb);
    slot = made;
    return made;
}

SkinGpu::~SkinGpu() = default;

void SkinGpu::create(QRhiCommandBuffer* cb)
{
    m_skinVertex = loadShader(QStringLiteral("skin.vert.qsb"));
    m_skinFragment = loadShader(QStringLiteral("skin.frag.qsb"));
    m_groundVertex = loadShader(QStringLiteral("ground.vert.qsb"));
    m_groundFragment = loadShader(QStringLiteral("ground.frag.qsb"));

    const auto& mesh = SkinKit::vertices();
    m_vertices.reset(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, quint32(mesh.size() * sizeof(SkinKit::Vertex))));
    m_vertices->create();

    const std::vector<float> ground = groundMesh(m_groundDisc, m_groundWall);
    m_groundVertices.reset(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, quint32(ground.size() * sizeof(float))));
    m_groundVertices->create();

    // Linear on purpose: the shader snaps to texel centres and only blends across the last screen pixel of an edge.
    m_sampler.reset(m_rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, QRhiSampler::ClampToEdge,
                                      QRhiSampler::ClampToEdge));
    m_sampler->create();

    QRhiResourceUpdateBatch* batch = m_rhi->nextResourceUpdateBatch();
    batch->uploadStaticBuffer(m_vertices.get(), mesh.data());
    batch->uploadStaticBuffer(m_groundVertices.get(), ground.data());
    cb->resourceUpdate(batch);

    // Pipelines are made against these. Views bring their own buffer and textures with the same layout.
    m_layoutBuffer.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Uniforms)));
    m_layoutBuffer->create();
    m_layoutTexture.reset(m_rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1)));
    m_layoutTexture->create();

    const auto stages = QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;
    m_skinLayout.reset(m_rhi->newShaderResourceBindings());
    m_skinLayout->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, stages, m_layoutBuffer.get()),
        QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, m_layoutTexture.get(), m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(2, QRhiShaderResourceBinding::FragmentStage, m_layoutTexture.get(), m_sampler.get()),
    });
    m_skinLayout->create();
    m_groundLayout.reset(m_rhi->newShaderResourceBindings());
    m_groundLayout->setBindings({ QRhiShaderResourceBinding::uniformBuffer(0, stages, m_layoutBuffer.get()) });
    m_groundLayout->create();
}

const SkinGpu::Pipelines* SkinGpu::pipelinesFor(QRhiRenderTarget* target)
{
    QRhiRenderPassDescriptor* pass = target->renderPassDescriptor();
    const int samples = target->sampleCount();
    const QList<quint32> format = pass->serializedFormat();
    for (const auto& entry : m_entries) {
        if (entry->samples == samples && entry->format == format)
            return &entry->pipelines;
    }

    auto entry = std::make_unique<Entry>();
    entry->samples = samples;
    entry->format = format;

    QRhiVertexInputLayout skinLayout;
    skinLayout.setBindings({ { sizeof(SkinKit::Vertex) } });
    skinLayout.setAttributes({
        { 0, 0, QRhiVertexInputAttribute::Float3, offsetof(SkinKit::Vertex, position) },
        { 0, 1, QRhiVertexInputAttribute::Float3, offsetof(SkinKit::Vertex, normal) },
        { 0, 2, QRhiVertexInputAttribute::Float2, offsetof(SkinKit::Vertex, uv) },
        { 0, 3, QRhiVertexInputAttribute::Float4, offsetof(SkinKit::Vertex, rect) },
        { 0, 4, QRhiVertexInputAttribute::Float3, offsetof(SkinKit::Vertex, info) },
    });

    auto skinPipeline = [&](bool blended) {
        QRhiGraphicsPipeline* p = m_rhi->newGraphicsPipeline();
        p->setShaderStages({ { QRhiShaderStage::Vertex, m_skinVertex }, { QRhiShaderStage::Fragment, m_skinFragment } });
        p->setVertexInputLayout(skinLayout);
        p->setShaderResourceBindings(m_skinLayout.get());
        p->setRenderPassDescriptor(pass);
        p->setSampleCount(samples);
        p->setDepthTest(true);
        p->setDepthWrite(true);
        // Overlay layers are drawn from both sides, the way the game shows the inside of a hat.
        p->setCullMode(blended ? QRhiGraphicsPipeline::None : QRhiGraphicsPipeline::Back);
        if (blended)
            p->setTargetBlends({ premultiplied() });
        p->create();
        return p;
    };
    entry->pipelines.solid.reset(skinPipeline(false));
    entry->pipelines.blended.reset(skinPipeline(true));

    QRhiVertexInputLayout groundLayout;
    groundLayout.setBindings({ { 4 * sizeof(float) } });
    groundLayout.setAttributes({ { 0, 0, QRhiVertexInputAttribute::Float4, 0 } });

    QRhiGraphicsPipeline* ground = m_rhi->newGraphicsPipeline();
    ground->setShaderStages({ { QRhiShaderStage::Vertex, m_groundVertex }, { QRhiShaderStage::Fragment, m_groundFragment } });
    ground->setVertexInputLayout(groundLayout);
    ground->setShaderResourceBindings(m_groundLayout.get());
    ground->setRenderPassDescriptor(pass);
    ground->setSampleCount(samples);
    ground->setDepthTest(true);
    ground->setDepthWrite(true);
    ground->setCullMode(QRhiGraphicsPipeline::None);
    ground->setTargetBlends({ premultiplied() });
    ground->create();
    entry->pipelines.ground.reset(ground);

    m_entries.push_back(std::move(entry));
    return &m_entries.back()->pipelines;
}

SkinPainter::~SkinPainter() = default;

void SkinPainter::release()
{
    m_pipelines = nullptr;
    m_groundBindings.reset();
    for (int i = 0; i < 2; i++) {
        m_skinBindings[i].reset();
        m_capeBindings[i].reset();
        m_skinTexture[i].reset();
        m_capeTexture[i].reset();
    }
    m_uniforms.reset();
    m_gpu.reset();
}

void SkinPainter::create(QRhi* rhi, QRhiCommandBuffer* cb)
{
    release();
    m_gpu = SkinGpu::acquire(rhi, cb);
    m_skinFront = 0;
    m_capeFront = 0;
    m_capeSize = QSize(64, 32);

    m_uniforms.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Uniforms)));
    m_uniforms->create();

    QRhiResourceUpdateBatch* batch = rhi->nextResourceUpdateBatch();
    QImage blankSkin(64, 64, QImage::Format_RGBA8888_Premultiplied);
    blankSkin.fill(Qt::transparent);
    QImage blankCape(m_capeSize, QImage::Format_RGBA8888_Premultiplied);
    blankCape.fill(Qt::transparent);
    for (int i = 0; i < 2; i++) {
        m_skinTexture[i].reset(rhi->newTexture(QRhiTexture::RGBA8, QSize(64, 64)));
        m_skinTexture[i]->create();
        batch->uploadTexture(m_skinTexture[i].get(), blankSkin);
        m_capeTexture[i].reset(rhi->newTexture(QRhiTexture::RGBA8, m_capeSize));
        m_capeTexture[i]->create();
        batch->uploadTexture(m_capeTexture[i].get(), blankCape);
    }
    cb->resourceUpdate(batch);

    const auto stages = QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;
    auto bind = [&](QRhiTexture* from, QRhiTexture* to) {
        QRhiShaderResourceBindings* srb = rhi->newShaderResourceBindings();
        srb->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, stages, m_uniforms.get()),
            QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, from, m_gpu->sampler()),
            QRhiShaderResourceBinding::sampledTexture(2, QRhiShaderResourceBinding::FragmentStage, to, m_gpu->sampler()),
        });
        srb->create();
        return srb;
    };
    // Index is the texture being faded to.
    for (int i = 0; i < 2; i++) {
        m_skinBindings[i].reset(bind(m_skinTexture[1 - i].get(), m_skinTexture[i].get()));
        m_capeBindings[i].reset(bind(m_capeTexture[1 - i].get(), m_capeTexture[i].get()));
    }
    m_groundBindings.reset(rhi->newShaderResourceBindings());
    m_groundBindings->setBindings({ QRhiShaderResourceBinding::uniformBuffer(0, stages, m_uniforms.get()) });
    m_groundBindings->create();
}

void SkinPainter::useTarget(QRhiRenderTarget* target)
{
    m_pipelines = m_gpu ? m_gpu->pipelinesFor(target) : nullptr;
}

bool SkinPainter::shown(const SkinKit::Box& box, const SkinFrame& frame) const
{
    if (!box.usedWith(frame.slim))
        return false;
    if (box.sheet == SkinKit::CapeSheet)
        return box.part == SkinKit::Cape ? frame.cape : frame.elytra;
    if (!box.overlay)
        return true;
    switch (box.part) {
        case SkinKit::Head:
            return frame.hat;
        case SkinKit::Body:
            return frame.jacket;
        case SkinKit::RightArm:
        case SkinKit::LeftArm:
            return frame.sleeves;
        default:
            return frame.pants;
    }
}

void SkinPainter::writeUniforms(QRhiResourceUpdateBatch* batch, const SkinFrame& f)
{
    QRhi* rhi = m_gpu->rhi();
    Uniforms u{};
    put(u.projection, rhi->clipSpaceCorrMatrix() * f.projection);
    put(u.view, f.view);
    for (int i = 0; i < SkinKit::PartCount; i++)
        put(u.part[i], f.parts[i]);

    // A studio setup fixed to the camera: key from the upper left, weak fill from the right.
    const QVector3D key = QVector3D(-0.46f, 0.62f, 0.64f).normalized();
    const QVector3D fill = QVector3D(0.74f, 0.1f, 0.5f).normalized();
    u.key[0] = key.x();
    u.key[1] = key.y();
    u.key[2] = key.z();
    u.key[3] = 0.6f;
    u.fill[0] = fill.x();
    u.fill[1] = fill.y();
    u.fill[2] = fill.z();
    u.fill[3] = 0.14f;
    u.ambient[0] = 0.56f;
    u.ambient[1] = 0.555f;
    u.ambient[2] = 0.585f;
    u.ambient[3] = 0.22f;
    put(u.rim, f.rimColor);

    u.sheet[0][0] = 64;
    u.sheet[0][1] = 64;
    u.sheet[0][2] = 64;
    u.sheet[0][3] = 64;
    u.sheet[1][0] = float(m_capeSize.width());
    u.sheet[1][1] = float(m_capeSize.height());
    u.sheet[1][2] = 64;
    u.sheet[1][3] = 32;
    u.fade[0] = f.skinFade;
    u.fade[1] = f.capeFade;
    u.fade[2] = f.grid;
    put(u.cursor[0], f.cursor);
    put(u.cursor[1], f.mirrorCursor);
    put(u.highlight, f.highlight);

    put(u.floorTop, f.floorTop);
    put(u.floorSide, f.floorSide);
    put(u.floorLine, f.floorLine);
    put(u.shadow, f.shadowColor);
    if (!f.shadow)
        u.shadow[3] = 0;
    u.feet[0] = f.feet.x();
    u.feet[1] = f.feet.y();
    u.feet[2] = f.feet.z();
    u.feet[3] = f.feet.w();
    u.planted[0] = f.planted[0];
    u.planted[1] = f.planted[1];
    u.ground[0] = f.floorRadius;
    u.ground[1] = f.floorThickness;
    u.ground[2] = SkinKit::FloorY;

    batch->updateDynamicBuffer(m_uniforms.get(), 0, sizeof(Uniforms), &u);
}

void SkinPainter::draw(QRhiCommandBuffer* cb, QRhiRenderTarget* target, const SkinFrame& frame, SkinUploads& uploads,
                       QRhiResourceUpdateBatch* after)
{
    if (!m_pipelines)
        useTarget(target);
    QRhi* rhi = m_gpu->rhi();
    QRhiResourceUpdateBatch* batch = rhi->nextResourceUpdateBatch();

    if (!uploads.skin.isNull()) {
        if (uploads.skinCrossFade)
            m_skinFront = 1 - m_skinFront;
        batch->uploadTexture(m_skinTexture[m_skinFront].get(), uploads.skin);
        uploads.skin = {};
    }
    if (!uploads.cape.isNull()) {
        if (uploads.cape.size() != m_capeSize) {
            // A cape at another resolution: both textures change size, so there is nothing to fade from.
            m_capeSize = uploads.cape.size();
            for (auto& texture : m_capeTexture) {
                texture->setPixelSize(m_capeSize);
                texture->create();
                batch->uploadTexture(texture.get(), uploads.cape);
            }
        } else {
            if (uploads.capeCrossFade)
                m_capeFront = 1 - m_capeFront;
            batch->uploadTexture(m_capeTexture[m_capeFront].get(), uploads.cape);
        }
        uploads.cape = {};
    }
    writeUniforms(batch, frame);

    cb->beginPass(target, QColor(0, 0, 0, 0), { 1.0f, 0 }, batch);
    const QSize size = target->pixelSize();
    cb->setViewport(QRhiViewport(0, 0, float(size.width()), float(size.height())));

    if (frame.floor || frame.shadow) {
        cb->setGraphicsPipeline(m_pipelines->ground.get());
        cb->setShaderResources(m_groundBindings.get());
        const QRhiCommandBuffer::VertexInput input(m_gpu->groundVertices(), 0);
        cb->setVertexInput(0, 1, &input);
        if (frame.floor)
            cb->draw(m_gpu->groundVertexCount(), 1, 0);
        else
            cb->draw(6, 1, m_gpu->groundVertexCount());
    }

    const auto& table = SkinKit::boxes();
    const QRhiCommandBuffer::VertexInput input(m_gpu->vertices(), 0);
    auto drawBoxes = [&](bool overlay, SkinKit::Sheet sheet) {
        for (int i = 0; i < int(table.size()); i++) {
            const SkinKit::Box& box = table[i];
            if (box.overlay == overlay && box.sheet == sheet && shown(box, frame))
                cb->draw(SkinKit::VerticesPerBox, 1, i * SkinKit::VerticesPerBox);
        }
    };

    if (!frame.figure) {
        cb->endPass(after);
        return;
    }

    cb->setGraphicsPipeline(m_pipelines->solid.get());
    cb->setShaderResources(m_skinBindings[m_skinFront].get());
    cb->setVertexInput(0, 1, &input);
    drawBoxes(false, SkinKit::SkinSheet);

    // Everything that can be see-through goes last: cape or wings, then the overlay layers.
    cb->setGraphicsPipeline(m_pipelines->blended.get());
    if (frame.cape || frame.elytra) {
        cb->setShaderResources(m_capeBindings[m_capeFront].get());
        cb->setVertexInput(0, 1, &input);
        drawBoxes(true, SkinKit::CapeSheet);
    }
    cb->setShaderResources(m_skinBindings[m_skinFront].get());
    cb->setVertexInput(0, 1, &input);
    drawBoxes(true, SkinKit::SkinSheet);

    cb->endPass(after);
}
