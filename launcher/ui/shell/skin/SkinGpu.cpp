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

#include "SkinCloth.h"

#include <QFile>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace {

constexpr int BodyParts = 6;

// Mirrors the uniform block in the shaders (std140, only mat4 and vec4).
struct Uniforms {
    float projection[16];
    float view[16];
    float part[SkinKit::PartCount][16];
    float partInv[BodyParts][16];
    float boxLo[BodyParts][4];
    float boxHi[BodyParts][4];
    float key[4];
    float fill[4];
    float back[4];
    float ambient[4];
    float rim[4];
    float keyWorld[4];
    float sheet[2][4];
    float fade[4];
    float glow[4];
    float cursor[2][4];
    float highlight[4];
    float floorTop[4];
    float floorStep[4];
    float floorSide[4];
    float floorLine[4];
    float shadow[4];
    float ground[4];
};
static_assert(sizeof(Uniforms) == 17 * 64 + 31 * 16, "uniform block layout drifted from the shaders");

constexpr int GroundSegments = 96;
// Every strip of the cape plus its top and bottom.
constexpr int ClothVertices = ((SkinKit::Cloth::Nodes - 1) * 4 + 2) * 6;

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

void put(float out[4], const QVector3D& v, float w)
{
    out[0] = v.x();
    out[1] = v.y();
    out[2] = v.z();
    out[3] = w;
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
    const float reach = 2.2f;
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

const SkinKit::Box* bodyBox(int part, bool slim)
{
    for (const SkinKit::Box& box : SkinKit::boxes()) {
        if (!box.overlay && box.sheet == SkinKit::SkinSheet && int(box.part) == part && box.usedWith(slim))
            return &box;
    }
    return nullptr;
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

    // Pipelines are made against these. Painters bring their own buffer and textures with the same layout.
    m_layoutBuffer.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Uniforms)));
    m_layoutBuffer->create();
    m_layoutTexture.reset(m_rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1)));
    m_layoutTexture->create();

    const auto stages = QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;
    const auto fragment = QRhiShaderResourceBinding::FragmentStage;
    m_skinLayout.reset(m_rhi->newShaderResourceBindings());
    m_skinLayout->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, stages, m_layoutBuffer.get()),
        QRhiShaderResourceBinding::sampledTexture(1, fragment, m_layoutTexture.get(), m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(2, fragment, m_layoutTexture.get(), m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(3, fragment, m_layoutTexture.get(), m_sampler.get()),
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

    // Every surface is closed and has its own back, so nothing is ever drawn from behind.
    auto skinPipeline = [&](bool blended) {
        QRhiGraphicsPipeline* p = m_rhi->newGraphicsPipeline();
        p->setShaderStages({ { QRhiShaderStage::Vertex, m_skinVertex }, { QRhiShaderStage::Fragment, m_skinFragment } });
        p->setVertexInputLayout(skinLayout);
        p->setShaderResourceBindings(m_skinLayout.get());
        p->setRenderPassDescriptor(pass);
        p->setSampleCount(samples);
        p->setDepthTest(true);
        p->setDepthWrite(true);
        p->setCullMode(QRhiGraphicsPipeline::Back);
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
    for (Dressed& look : m_looks)
        look = Dressed();
    for (auto& texture : m_capeTexture)
        texture.reset();
    m_cloth.reset();
    m_wings.reset();
    m_gpu.reset();
}

void SkinPainter::create(QRhi* rhi, QRhiCommandBuffer* cb)
{
    release();
    m_gpu = SkinGpu::acquire(rhi, cb);
    m_front = 0;
    m_capeFront = 0;
    m_capeSize = QSize(64, 32);

    QRhiResourceUpdateBatch* batch = rhi->nextResourceUpdateBatch();
    QImage blankSkin(64, 64, QImage::Format_RGBA8888_Premultiplied);
    blankSkin.fill(Qt::transparent);
    QImage blankCape(m_capeSize, QImage::Format_RGBA8888_Premultiplied);
    blankCape.fill(Qt::transparent);
    for (auto& texture : m_capeTexture) {
        texture.reset(rhi->newTexture(QRhiTexture::RGBA8, m_capeSize));
        texture->create();
        batch->uploadTexture(texture.get(), blankCape);
    }
    m_cloth.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, ClothVertices * sizeof(SkinKit::Vertex)));
    m_cloth->create();
    m_wings.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, 2 * SkinKit::WingVertices * sizeof(SkinKit::Vertex)));
    m_wings->create();

    const auto stages = QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;
    const auto fragment = QRhiShaderResourceBinding::FragmentStage;
    for (Dressed& look : m_looks) {
        look.uniforms.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Uniforms)));
        look.uniforms->create();
        look.skin.reset(rhi->newTexture(QRhiTexture::RGBA8, QSize(64, 64)));
        look.skin->create();
        batch->uploadTexture(look.skin.get(), blankSkin);
        look.shade.reset(rhi->newTexture(QRhiTexture::RGBA8, QSize(64, 64)));
        look.shade->create();
        batch->uploadTexture(look.shade.get(), blankSkin);

        auto bind = [&](QRhiTexture* from, QRhiTexture* to) {
            QRhiShaderResourceBindings* srb = rhi->newShaderResourceBindings();
            srb->setBindings({
                QRhiShaderResourceBinding::uniformBuffer(0, stages, look.uniforms.get()),
                QRhiShaderResourceBinding::sampledTexture(1, fragment, from, m_gpu->sampler()),
                QRhiShaderResourceBinding::sampledTexture(2, fragment, to, m_gpu->sampler()),
                QRhiShaderResourceBinding::sampledTexture(3, fragment, look.shade.get(), m_gpu->sampler()),
            });
            srb->create();
            return srb;
        };
        look.skinBindings.reset(bind(look.skin.get(), look.skin.get()));
        // Index is the cape texture being faded to.
        for (int i = 0; i < 2; i++)
            look.capeBindings[i].reset(bind(m_capeTexture[1 - i].get(), m_capeTexture[i].get()));
        look.groundBindings.reset(rhi->newShaderResourceBindings());
        look.groundBindings->setBindings({ QRhiShaderResourceBinding::uniformBuffer(0, stages, look.uniforms.get()) });
        look.groundBindings->create();
    }
    cb->resourceUpdate(batch);
}

void SkinPainter::useTarget(QRhiRenderTarget* target)
{
    m_pipelines = m_gpu ? m_gpu->pipelinesFor(target) : nullptr;
}

void SkinPainter::dress(QRhiResourceUpdateBatch* batch, Dressed& look, const SkinKit::LookPtr& from)
{
    batch->uploadTexture(look.skin.get(), from->skin);
    look.slim = from->slim;
    look.filled = true;
    if (look.mesh == from->shell)
        return;

    batch->uploadTexture(look.shade.get(), from->shade);
    look.mesh = from->shell;
    const quint32 bytes = quint32(from->shell->vertices.size() * sizeof(SkinKit::Vertex));
    if (bytes == 0)
        return;
    if (bytes > look.shellRoom) {
        // Room to grow, so painting a hat on texel by texel does not make a new buffer for each one.
        look.shellRoom = std::max<quint32>(bytes + bytes / 2, 4096 * sizeof(SkinKit::Vertex));
        look.shell.reset(m_gpu->rhi()->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, look.shellRoom));
        look.shell->create();
    }
    batch->updateDynamicBuffer(look.shell.get(), 0, bytes, from->shell->vertices.data());
}

bool SkinPainter::shown(const SkinKit::Box& box, const SkinFrame& frame, bool slim) const
{
    if (!box.usedWith(slim))
        return false;
    if (box.sheet == SkinKit::CapeSheet)
        return false;  // the cape and the wings are meshes of their own, made for each frame
    if (frame.hidden[box.part])
        return false;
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

void SkinPainter::writeUniforms(QRhiResourceUpdateBatch* batch, const SkinFrame& f, const Dressed& look, float role)
{
    QRhi* rhi = m_gpu->rhi();
    Uniforms u{};
    put(u.projection, rhi->clipSpaceCorrMatrix() * f.projection);
    put(u.view, f.view);
    for (int i = 0; i < SkinKit::PartCount; i++)
        put(u.part[i], f.parts[i]);
    for (int i = 0; i < BodyParts; i++) {
        put(u.partInv[i], f.parts[i].inverted());
        const SkinKit::Box* box = bodyBox(i, look.slim);
        const bool there = box && f.figure && !f.hidden[i];
        put(u.boxLo[i], box ? box->min : QVector3D(), there ? 1.0f : 0.0f);
        put(u.boxHi[i], box ? box->max : QVector3D(), SkinKit::joint(static_cast<SkinKit::Part>(i), look.slim).y());
    }

    // A studio set fixed to the camera: key from the upper left, weak fill from the right, a rim from behind.
    const QVector3D key = QVector3D(-0.52f, 0.66f, 0.54f).normalized();
    const QVector3D fill = QVector3D(0.8f, 0.05f, 0.45f).normalized();
    const QVector3D back = QVector3D(0.6f, 0.42f, -0.68f).normalized();
    put(u.key, key, 0.58f);
    put(u.fill, fill, 0.12f);
    put(u.back, back, 0);
    u.ambient[0] = 0.57f;
    u.ambient[1] = 0.565f;
    u.ambient[2] = 0.6f;
    u.ambient[3] = 0.7f;
    put(u.rim, f.rimColor);
    u.rim[3] = 0.42f;
    // The view only turns and moves, so its inverse takes a direction back to the figure.
    put(u.keyWorld, f.view.inverted().mapVector(key).normalized(), 0.62f);

    u.sheet[0][0] = 64;
    u.sheet[0][1] = 64;
    u.sheet[0][2] = 64;
    u.sheet[0][3] = 64;
    u.sheet[1][0] = float(m_capeSize.width());
    u.sheet[1][1] = float(m_capeSize.height());
    u.sheet[1][2] = 64;
    u.sheet[1][3] = 32;
    u.fade[0] = f.arrival;
    u.fade[1] = f.capeFade;
    u.fade[2] = f.grid;
    u.fade[3] = role;
    put(u.glow, f.glowColor);
    put(u.cursor[0], f.cursor);
    put(u.cursor[1], f.mirrorCursor);
    put(u.highlight, f.highlight);

    put(u.floorTop, f.floorTop);
    put(u.floorStep, f.floorStep);
    put(u.floorSide, f.floorSide);
    put(u.floorLine, f.floorLine);
    put(u.shadow, f.shadowColor);
    if (!f.shadow)
        u.shadow[3] = 0;
    u.ground[0] = f.floorRadius;
    u.ground[1] = f.floorThickness;
    u.ground[2] = SkinKit::FloorY;
    u.ground[3] = f.floorInner;

    batch->updateDynamicBuffer(look.uniforms.get(), 0, sizeof(Uniforms), &u);
}

void SkinPainter::draw(QRhiCommandBuffer* cb, QRhiRenderTarget* target, const SkinFrame& frame, SkinUploads& uploads,
                       QRhiResourceUpdateBatch* after)
{
    if (!m_pipelines)
        useTarget(target);
    QRhi* rhi = m_gpu->rhi();
    QRhiResourceUpdateBatch* batch = rhi->nextResourceUpdateBatch();

    if (uploads.look) {
        // A skin that replaces another goes into the spare look, and the two trade places.
        if (uploads.dissolve && m_looks[m_front].filled)
            m_front = 1 - m_front;
        dress(batch, m_looks[m_front], uploads.look);
        uploads.look.reset();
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

    Dressed& front = m_looks[m_front];
    Dressed& leaving = m_looks[1 - m_front];
    const bool changing = frame.arrival < 1.0f;
    const bool both = changing && leaving.filled;
    writeUniforms(batch, frame, front, changing ? 1.0f : 0.0f);
    if (both)
        writeUniforms(batch, frame, leaving, -1.0f);

    const bool cloth = frame.figure && frame.cape && int(frame.cloth.size()) == ClothVertices;
    if (cloth)
        batch->updateDynamicBuffer(m_cloth.get(), 0, quint32(frame.cloth.size() * sizeof(SkinKit::Vertex)), frame.cloth.data());

    const bool wings = frame.figure && frame.elytra && int(frame.wings.size()) == 2 * SkinKit::WingVertices;
    if (wings)
        batch->updateDynamicBuffer(m_wings.get(), 0, quint32(frame.wings.size() * sizeof(SkinKit::Vertex)), frame.wings.data());

    cb->beginPass(target, QColor(0, 0, 0, 0), { 1.0f, 0 }, batch);
    const QSize size = target->pixelSize();
    cb->setViewport(QRhiViewport(0, 0, float(size.width()), float(size.height())));

    if (frame.floor != SkinFrame::NoFloor || frame.shadow) {
        cb->setGraphicsPipeline(m_pipelines->ground.get());
        cb->setShaderResources(front.groundBindings.get());
        const QRhiCommandBuffer::VertexInput input(m_gpu->groundVertices(), 0);
        cb->setVertexInput(0, 1, &input);
        if (frame.floor != SkinFrame::NoFloor)
            cb->draw(m_gpu->groundVertexCount(), 1, 0);
        else
            cb->draw(6, 1, m_gpu->groundVertexCount());
    }

    if (!frame.figure || !front.filled) {
        cb->endPass(after);
        return;
    }

    const auto& table = SkinKit::boxes();
    const QRhiCommandBuffer::VertexInput body(m_gpu->vertices(), 0);

    // Solid things first: the body, then every block of the outer layer that is not glass.
    cb->setGraphicsPipeline(m_pipelines->solid.get());
    auto drawSolid = [&](Dressed& look) {
        cb->setShaderResources(look.skinBindings.get());
        cb->setVertexInput(0, 1, &body);
        for (int i = 0; i < int(table.size()); i++) {
            const SkinKit::Box& box = table[i];
            if (!box.overlay && box.sheet == SkinKit::SkinSheet && shown(box, frame, look.slim))
                cb->draw(SkinKit::VerticesPerBox, 1, i * SkinKit::VerticesPerBox);
        }
        if (!look.mesh || !look.shell)
            return;
        const QRhiCommandBuffer::VertexInput shell(look.shell.get(), 0);
        cb->setVertexInput(0, 1, &shell);
        for (int i = 0; i < int(table.size()); i++) {
            const SkinKit::ShellRange& range = look.mesh->ranges[i];
            if (range.solidCount > 0 && shown(table[i], frame, look.slim))
                cb->draw(range.solidCount, 1, range.solidFirst);
        }
    };
    if (both)
        drawSolid(leaving);
    drawSolid(front);

    // Everything that can be see-through goes last: cape or wings, then the glass of the outer layer.
    cb->setGraphicsPipeline(m_pipelines->blended.get());
    if (cloth || wings) {
        cb->setShaderResources(front.capeBindings[m_capeFront].get());
        const QRhiCommandBuffer::VertexInput input(wings ? m_wings.get() : m_cloth.get(), 0);
        cb->setVertexInput(0, 1, &input);
        cb->draw(wings ? 2 * SkinKit::WingVertices : ClothVertices, 1, 0);
    }
    auto drawGlass = [&](Dressed& look) {
        if (!look.mesh || !look.shell || look.mesh->glassTexels == 0)
            return;
        // Far boxes first. Each box is convex and drawn without its back, so its own panes never overlap.
        struct Pane {
            float depth;
            int box;
        };
        Pane panes[16];
        int count = 0;
        for (int i = 0; i < int(table.size()) && count < 16; i++) {
            const SkinKit::ShellRange& range = look.mesh->ranges[i];
            if (range.glassCount == 0 || !shown(table[i], frame, look.slim))
                continue;
            const QVector3D centre = (table[i].min + table[i].max) / 2;
            panes[count++] = { (frame.view * frame.parts[table[i].part]).map(centre).z(), i };
        }
        if (count == 0)
            return;
        std::sort(panes, panes + count, [](const Pane& a, const Pane& b) { return a.depth < b.depth; });
        cb->setShaderResources(look.skinBindings.get());
        const QRhiCommandBuffer::VertexInput shell(look.shell.get(), 0);
        cb->setVertexInput(0, 1, &shell);
        for (int i = 0; i < count; i++) {
            const SkinKit::ShellRange& range = look.mesh->ranges[panes[i].box];
            cb->draw(range.glassCount, 1, range.glassFirst);
        }
    };
    if (both)
        drawGlass(leaving);
    drawGlass(front);

    cb->endPass(after);
}