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

#include "SkinShell.h"

#include <algorithm>
#include <cmath>

namespace SkinKit {

namespace {

// Where the outer layer lives in the sheet.
const QRect outerAreas[] = { { 32, 0, 32, 16 }, { 0, 32, 56, 16 }, { 0, 48, 16, 16 }, { 48, 48, 16, 16 } };

int alphaAt(const QImage& image, int x, int y)
{
    return image.constScanLine(y)[x * 4 + 3];
}

// 0 nothing, 1 glass, 2 solid.
int classAt(const QImage& image, int x, int y)
{
    const int alpha = alphaAt(image, x, y);
    return alpha >= SolidAlpha ? 2 : alpha > 4 ? 1 : 0;
}

// One face of a box as a grid of texels: where the grid sits in space and in the sheet.
struct FaceGrid {
    QVector3D corner[4];  // top left, top right, bottom right, bottom left
    QVector3D normal;     // out of the box
    QVector3D across;     // unit, along a row
    QVector3D down;       // unit, along a column
    QRect rect;

    // The grid point `s` texels along and `t` texels down. Exact at the edges, so
    // neighbouring faces meet without a crack.
    QVector3D at(int s, int t) const
    {
        const float u = float(s) / float(rect.width());
        const float v = float(t) / float(rect.height());
        const QVector3D top = corner[0] * (1.0f - u) + corner[1] * u;
        const QVector3D bottom = corner[3] * (1.0f - u) + corner[2] * u;
        return top * (1.0f - v) + bottom * v;
    }

    // The texel a point on this face's plane falls in, or false when it is off the face.
    bool texelAt(const QVector3D& p, QPoint& texel) const
    {
        if (std::abs(QVector3D::dotProduct(p - corner[0], normal)) > 0.01f)
            return false;
        const QVector3D wide = corner[1] - corner[0];
        const QVector3D tall = corner[3] - corner[0];
        const float s = QVector3D::dotProduct(p - corner[0], wide) / wide.lengthSquared() * float(rect.width());
        const float t = QVector3D::dotProduct(p - corner[0], tall) / tall.lengthSquared() * float(rect.height());
        if (s < 0 || t < 0 || s >= float(rect.width()) || t >= float(rect.height()))
            return false;
        texel = { rect.left() + int(s), rect.top() + int(t) };
        return true;
    }
};

FaceGrid gridOf(const Box& box, Face face)
{
    FaceGrid grid;
    box.corners(face, grid.corner);
    grid.rect = box.faceRect(face);
    grid.across = (grid.corner[1] - grid.corner[0]).normalized();
    grid.down = (grid.corner[3] - grid.corner[0]).normalized();
    grid.normal = QVector3D::crossProduct(grid.corner[3] - grid.corner[0], grid.corner[1] - grid.corner[0]).normalized();
    const QVector3D centre = (box.min + box.max) / 2;
    const QVector3D middle = (grid.corner[0] + grid.corner[1] + grid.corner[2] + grid.corner[3]) / 4;
    if (QVector3D::dotProduct(grid.normal, middle - centre) < 0)
        grid.normal = -grid.normal;
    return grid;
}

struct Corner {
    QVector3D position;
    float u;
    float v;
};

// Two triangles, wound so they face along `normal`.
void addQuad(std::vector<Vertex>& out, const Corner c[4], const QVector3D& normal, const QRect& texel, Part part, Kind kind)
{
    const QVector3D lie = QVector3D::crossProduct(c[1].position - c[0].position, c[3].position - c[0].position);
    static const int same[6] = { 0, 1, 2, 0, 2, 3 };
    static const int turned[6] = { 0, 3, 2, 0, 2, 1 };
    const int* order = QVector3D::dotProduct(lie, normal) > 0 ? same : turned;
    for (int i = 0; i < 6; i++) {
        const Corner& k = c[order[i]];
        Vertex v;
        v.position[0] = k.position.x();
        v.position[1] = k.position.y();
        v.position[2] = k.position.z();
        v.normal[0] = normal.x();
        v.normal[1] = normal.y();
        v.normal[2] = normal.z();
        v.uv[0] = k.u;
        v.uv[1] = k.v;
        v.rect[0] = float(texel.left());
        v.rect[1] = float(texel.top());
        v.rect[2] = float(texel.left() + 1);
        v.rect[3] = float(texel.top() + 1);
        v.info[0] = float(part);
        v.info[1] = float(kind);
        v.info[2] = 0.0f;
        out.push_back(v);
    }
}

const Box* outerTwin(const Box& base, bool slim)
{
    for (const Box& other : boxes()) {
        if (other.overlay && other.sheet == SkinSheet && other.part == base.part && other.usedWith(slim))
            return &other;
    }
    return nullptr;
}

}  // namespace

Shell buildShell(const QImage& skin, bool slim)
{
    Shell shell;
    const auto& table = boxes();
    shell.ranges.resize(table.size());
    if (skin.width() != 64 || skin.height() != 64 || skin.depth() != 32)
        return shell;

    std::vector<Vertex> glass;
    for (int b = 0; b < int(table.size()); b++) {
        const Box& box = table[b];
        if (!box.overlay || box.sheet != SkinSheet || !box.usedWith(slim))
            continue;

        FaceGrid grids[FaceCount];
        for (int f = 0; f < FaceCount; f++)
            grids[f] = gridOf(box, static_cast<Face>(f));

        // Is the texel on the other side of a face's border solid? The wall there is only needed when it is not.
        auto solidAcrossBorder = [&](int from, const QVector3D& point) {
            for (int f = 0; f < FaceCount; f++) {
                QPoint texel;
                if (f != from && grids[f].texelAt(point, texel))
                    return classAt(skin, texel.x(), texel.y()) == 2;
            }
            return false;
        };

        ShellRange& range = shell.ranges[b];
        range.solidFirst = int(shell.vertices.size());
        range.glassFirst = int(glass.size());
        const float depth = box.inflate;

        for (int f = 0; f < FaceCount; f++) {
            const FaceGrid& g = grids[f];
            const QRect r = g.rect;
            const QVector3D inward = -g.normal * depth;

            for (int j = 0; j < r.height(); j++) {
                for (int i = 0; i < r.width(); i++) {
                    const int kind = classAt(skin, r.left() + i, r.top() + j);
                    if (kind == 0)
                        continue;
                    const QRect texel(r.left() + i, r.top() + j, 1, 1);
                    const QVector3D p00 = g.at(i, j);
                    const QVector3D p10 = g.at(i + 1, j);
                    const QVector3D p11 = g.at(i + 1, j + 1);
                    const QVector3D p01 = g.at(i, j + 1);
                    const float u = float(texel.left());
                    const float v = float(texel.top());

                    const Corner cap[4] = { { p00, u, v }, { p10, u + 1, v }, { p11, u + 1, v + 1 }, { p01, u, v + 1 } };
                    if (kind == 1) {
                        addQuad(glass, cap, g.normal, texel, box.part, ShellCapKind);
                        shell.glassTexels++;
                        continue;
                    }
                    addQuad(shell.vertices, cap, g.normal, texel, box.part, ShellCapKind);
                    shell.solidTexels++;

                    const struct {
                        int di;
                        int dj;
                        QVector3D a;
                        QVector3D b;
                        QVector3D out;
                    } sides[4] = {
                        { -1, 0, p00, p01, -g.across },
                        { 1, 0, p10, p11, g.across },
                        { 0, -1, p00, p10, -g.down },
                        { 0, 1, p01, p11, g.down },
                    };
                    for (const auto& side : sides) {
                        const int ni = i + side.di;
                        const int nj = j + side.dj;
                        bool covered;
                        if (ni >= 0 && nj >= 0 && ni < r.width() && nj < r.height())
                            covered = classAt(skin, r.left() + ni, r.top() + nj) == 2;
                        else
                            covered = solidAcrossBorder(f, (side.a + side.b) / 2 + inward / 2);
                        if (covered)
                            continue;
                        // A wall shows the color of its own texel along its whole height.
                        const Corner wall[4] = {
                            { side.a, u + 0.5f, v + 0.5f },
                            { side.b, u + 0.5f, v + 0.5f },
                            { side.b + inward, u + 0.5f, v + 0.5f },
                            { side.a + inward, u + 0.5f, v + 0.5f },
                        };
                        addQuad(shell.vertices, wall, side.out, texel, box.part, ShellWallKind);
                    }
                }
            }
        }
        range.solidCount = int(shell.vertices.size()) - range.solidFirst;
        range.glassCount = int(glass.size()) - range.glassFirst;
    }

    const int offset = int(shell.vertices.size());
    for (ShellRange& range : shell.ranges)
        range.glassFirst += offset;
    shell.vertices.insert(shell.vertices.end(), glass.begin(), glass.end());
    return shell;
}

QImage bakeShade(const QImage& skin, bool slim)
{
    QImage shade(64, 64, QImage::Format_RGBA8888);
    shade.fill(Qt::transparent);
    if (skin.width() != 64 || skin.height() != 64 || skin.depth() != 32)
        return shade;

    for (const Box& box : boxes()) {
        if (box.overlay || box.sheet != SkinSheet || !box.usedWith(slim))
            continue;
        const Box* outer = outerTwin(box, slim);
        if (!outer)
            continue;
        for (int f = 0; f < FaceCount; f++) {
            const QRect inner = box.faceRect(static_cast<Face>(f));
            const QRect over = outer->faceRect(static_cast<Face>(f));
            auto covered = [&](int i, int j) {
                if (i < 0 || j < 0 || i >= over.width() || j >= over.height())
                    return false;
                return classAt(skin, over.left() + i, over.top() + j) == 2;
            };
            for (int j = 0; j < inner.height(); j++) {
                uchar* line = shade.scanLine(inner.top() + j);
                for (int i = 0; i < inner.width(); i++) {
                    float value = 1.0f;
                    if (!covered(i, j)) {
                        const int beside = covered(i - 1, j) + covered(i + 1, j) + covered(i, j - 1) + covered(i, j + 1);
                        const int corner = covered(i - 1, j - 1) + covered(i + 1, j - 1) + covered(i - 1, j + 1) + covered(i + 1, j + 1);
                        value = std::min(0.6f, 0.2f * float(beside) + 0.07f * float(corner));
                    }
                    uchar* pixel = line + (inner.left() + i) * 4;
                    pixel[0] = uchar(std::lround(value * 255.0f));
                    pixel[3] = 255;
                }
            }
        }
    }
    return shade;
}

bool sameOuterLayer(const QImage& a, const QImage& b)
{
    if (a.size() != b.size() || a.width() != 64 || a.height() != 64 || a.depth() != 32 || b.depth() != 32)
        return false;
    for (const QRect& area : outerAreas) {
        for (int y = area.top(); y <= area.bottom(); y++) {
            for (int x = area.left(); x <= area.right(); x++) {
                if (classAt(a, x, y) != classAt(b, x, y))
                    return false;
            }
        }
    }
    return true;
}

LookPtr makeLook(const QImage& display, bool slim)
{
    auto look = std::make_shared<Look>();
    look->skin = display;
    look->slim = slim;
    look->shell = std::make_shared<const Shell>(buildShell(display, slim));
    look->shade = bakeShade(display, slim);
    return look;
}

LookPtr remakeLook(const LookPtr& before, const QImage& display, bool slim)
{
    if (!before || before->slim != slim || !sameOuterLayer(before->skin, display))
        return makeLook(display, slim);
    auto look = std::make_shared<Look>();
    look->skin = display;
    look->slim = slim;
    look->shell = before->shell;
    look->shade = before->shade;
    return look;
}

}  // namespace SkinKit
