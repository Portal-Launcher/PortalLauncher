// SPDX-License-Identifier: GPL-3.0-only
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

#include "ui/shell/skin/SkinBrush.h"
#include "ui/shell/skin/SkinCloth.h"
#include "ui/shell/skin/SkinDocument.h"
#include "wardrobe/CapeTray.h"
#include "wardrobe/SkinImports.h"
#include "wardrobe/SkinNotes.h"
#include "ui/shell/skin/SkinFrame.h"
#include "ui/shell/skin/SkinGeometry.h"
#include "ui/shell/skin/SkinImage.h"
#include "ui/shell/skin/SkinPhoto.h"
#include "ui/shell/skin/SkinPose.h"
#include "ui/shell/skin/SkinShell.h"

using namespace SkinKit;

namespace {

QImage blankSkin()
{
    QImage image(64, 64, QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    return image;
}

void fill(QImage& image, const QRect& area, QRgb color)
{
    for (int y = area.top(); y <= area.bottom(); y++) {
        for (int x = area.left(); x <= area.right(); x++)
            image.setPixel(x, y, color);
    }
}

const Box& outerBox(Part part, bool slim)
{
    for (const Box& box : boxes()) {
        if (box.overlay && box.sheet == SkinSheet && box.part == part && box.usedWith(slim))
            return box;
    }
    Q_UNREACHABLE();
}

int indexOf(const Box& box)
{
    return int(&box - boxes().data());
}

QVector3D at(const Vertex& v)
{
    return { v.position[0], v.position[1], v.position[2] };
}

QVector3D normalOf(const Vertex& v)
{
    return { v.normal[0], v.normal[1], v.normal[2] };
}

// Every triangle faces the way its normal says, so nothing is culled that should show.
bool woundOutward(const std::vector<Vertex>& mesh)
{
    for (size_t i = 0; i + 2 < mesh.size(); i += 3) {
        const QVector3D lie = QVector3D::crossProduct(at(mesh[i + 1]) - at(mesh[i]), at(mesh[i + 2]) - at(mesh[i]));
        if (QVector3D::dotProduct(lie, normalOf(mesh[i]) + normalOf(mesh[i + 1]) + normalOf(mesh[i + 2])) <= 0)
            return false;
    }
    return true;
}

int count(const Shell& shell, Kind kind)
{
    int n = 0;
    for (const Vertex& v : shell.vertices)
        n += int(v.info[1]) == int(kind);
    return n / 6;
}

// A figure standing still with the air still around it.
Cloth::Input standing()
{
    Cloth::Input input;
    input.rig = buildRig(RigInput());
    input.wind = 0;
    return input;
}

}  // namespace

class SkinKitTest : public QObject {
    Q_OBJECT

   private slots:
    // ---- the outer layer as blocks

    void emptySkinHasNoShell()
    {
        const Shell shell = buildShell(blankSkin(), false);
        QVERIFY(shell.vertices.empty());
        QCOMPARE(shell.ranges.size(), boxes().size());
    }

    void oneTexelIsOneBlock()
    {
        QImage skin = blankSkin();
        const Box& hat = outerBox(Head, false);
        const QRect front = hat.faceRect(Front);
        skin.setPixel(front.left() + 3, front.top() + 3, qRgba(200, 30, 30, 255));

        const Shell shell = buildShell(skin, false);
        QCOMPARE(count(shell, ShellCapKind), 1);
        QCOMPARE(count(shell, ShellWallKind), 4);
        QCOMPARE(shell.ranges[indexOf(hat)].solidCount, 30);
        QVERIFY(woundOutward(shell.vertices));

        // The block reaches from where the game draws the hat down to the head itself.
        float nearest = 100;
        float farthest = -100;
        for (const Vertex& v : shell.vertices) {
            nearest = std::min(nearest, v.position[2]);
            farthest = std::max(farthest, v.position[2]);
        }
        QCOMPARE(farthest, hat.max.z() + hat.inflate);
        QCOMPARE(nearest, hat.max.z());
    }

    void neighboursShareNoWall()
    {
        QImage skin = blankSkin();
        const QRect front = outerBox(Head, false).faceRect(Front);
        skin.setPixel(front.left() + 3, front.top() + 3, qRgba(200, 30, 30, 255));
        skin.setPixel(front.left() + 4, front.top() + 3, qRgba(30, 200, 30, 255));
        const Shell shell = buildShell(skin, false);
        QCOMPARE(count(shell, ShellCapKind), 2);
        QCOMPARE(count(shell, ShellWallKind), 6);
    }

    void fullLayerIsClosed()
    {
        // Every texel of the hat painted: a closed box, so not one wall is needed, around corners included.
        QImage skin = blankSkin();
        fill(skin, QRect(32, 0, 32, 16), qRgba(90, 90, 90, 255));
        const Shell shell = buildShell(skin, false);
        QCOMPARE(count(shell, ShellCapKind), 6 * 64);
        QCOMPARE(count(shell, ShellWallKind), 0);
        QVERIFY(woundOutward(shell.vertices));
    }

    void faceEdgeGetsWallsWhereTheNextFaceIsEmpty()
    {
        QImage skin = blankSkin();
        const Box& hat = outerBox(Head, false);
        fill(skin, hat.faceRect(Top), qRgba(90, 90, 90, 255));
        Shell shell = buildShell(skin, false);
        QCOMPARE(count(shell, ShellCapKind), 64);
        QCOMPARE(count(shell, ShellWallKind), 32);

        // Paint the top row of the front face too: the wall along that edge is no longer needed.
        const QRect front = hat.faceRect(Front);
        fill(skin, QRect(front.left(), front.top(), 8, 1), qRgba(90, 90, 90, 255));
        shell = buildShell(skin, false);
        // 8 walls go from the top face. The new row has its own: 8 below, and one at each end.
        QCOMPARE(count(shell, ShellWallKind), 32 - 8 + 8 + 2);
        QVERIFY(woundOutward(shell.vertices));
    }

    void glassHasNoWalls()
    {
        QImage skin = blankSkin();
        const Box& hat = outerBox(Head, false);
        const QRect front = hat.faceRect(Front);
        skin.setPixel(front.left() + 3, front.top() + 3, qRgba(120, 160, 255, 96));
        skin.setPixel(front.left() + 4, front.top() + 3, qRgba(30, 30, 30, 255));
        const Shell shell = buildShell(skin, false);
        QCOMPARE(shell.glassTexels, 1);
        QCOMPARE(shell.solidTexels, 1);
        // The solid one keeps all four walls: glass beside it does not hide its side.
        QCOMPARE(count(shell, ShellWallKind), 4);
        const ShellRange range = shell.ranges[indexOf(hat)];
        QCOMPARE(range.glassCount, 6);
        QCOMPARE(range.solidCount, 30);
        QCOMPARE(range.glassFirst, 30);
    }

    void bothArmWidths()
    {
        QImage skin = blankSkin();
        // The right sleeve's whole 16 by 16 area. A slim arm only uses 14 columns of it.
        fill(skin, QRect(40, 32, 16, 16), qRgba(20, 60, 160, 255));
        const Shell wide = buildShell(skin, false);
        const Shell slim = buildShell(skin, true);
        QCOMPARE(count(wide, ShellCapKind), 2 * 16 + 4 * 48);
        QCOMPARE(count(slim, ShellCapKind), 2 * 12 + 2 * 48 + 2 * 36);
        QCOMPARE(count(wide, ShellWallKind), 0);
        QCOMPARE(count(slim, ShellWallKind), 0);

        // And the blocks stay inside the sleeve they belong to.
        const Box& sleeve = outerBox(RightArm, true);
        for (const Vertex& v : slim.vertices) {
            QVERIFY(v.position[0] >= sleeve.min.x() - sleeve.inflate - 0.001f);
            QVERIFY(v.position[0] <= sleeve.max.x() + sleeve.inflate + 0.001f);
        }
    }

    void legacySkinKeepsItsHat()
    {
        // A 64x32 skin from before 1.8 with a brim painted in the hat area.
        QImage old(64, 32, QImage::Format_ARGB32);
        old.fill(Qt::transparent);
        fill(old, QRect(0, 0, 32, 16), qRgba(180, 140, 110, 255));
        fill(old, QRect(0, 16, 56, 16), qRgba(60, 80, 160, 255));
        fill(old, QRect(40, 8, 8, 2), qRgba(40, 40, 40, 255));
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        QVERIFY(old.save(&buffer, "PNG"));

        const QImage skin = decode(png);
        QCOMPARE(skin.size(), QSize(64, 64));
        const Shell shell = buildShell(forDisplay(skin), false);
        QCOMPARE(shell.solidTexels, 16);
        // Nothing on the limbs: old skins have no second layer there.
        QCOMPARE(shell.ranges[indexOf(outerBox(Body, false))].solidCount, 0);
    }

    void shadeUnderTheLayer()
    {
        QImage skin = blankSkin();
        const Box& hat = outerBox(Head, false);
        const QRect over = hat.faceRect(Front);
        fill(skin, QRect(over.left(), over.top(), 8, 2), qRgba(40, 40, 40, 255));
        const QImage shade = bakeShade(skin, false);

        // The head's own front face is at 8, 8.
        QCOMPARE(qRed(shade.pixel(8 + 3, 8 + 0)), 255);
        QCOMPARE(qRed(shade.pixel(8 + 3, 8 + 1)), 255);
        const int beside = qRed(shade.pixel(8 + 3, 8 + 2));
        QVERIFY(beside > 30 && beside < 160);
        QCOMPARE(qRed(shade.pixel(8 + 3, 8 + 5)), 0);
    }

    void repaintingKeepsTheShell()
    {
        QImage skin = blankSkin();
        fill(skin, QRect(40, 8, 8, 2), qRgba(40, 40, 40, 255));
        const LookPtr first = makeLook(forDisplay(skin), false);

        // Another color on the same texels, and paint on the body: the blocks are the same blocks.
        fill(skin, QRect(40, 8, 8, 2), qRgba(200, 40, 40, 255));
        fill(skin, QRect(8, 8, 8, 8), qRgba(10, 200, 10, 255));
        const LookPtr second = remakeLook(first, forDisplay(skin), false);
        QVERIFY(second->shell == first->shell);

        skin.setPixel(41, 10, qRgba(1, 2, 3, 255));
        const LookPtr third = remakeLook(second, forDisplay(skin), false);
        QVERIFY(third->shell != second->shell);
        QCOMPARE(third->shell->solidTexels, 17);

        const LookPtr slim = remakeLook(third, forDisplay(skin), true);
        QVERIFY(slim->shell != third->shell);
    }

    // ---- the cape as cloth

    void capeHangsAtRest()
    {
        Cloth cloth;
        cloth.reset(standing());
        const auto& nodes = cloth.nodes();
        QCOMPARE(nodes[0], QVector3D(0, 24, -2));
        for (int i = 1; i < Cloth::Nodes; i++) {
            QVERIFY(std::abs((nodes[i] - nodes[i - 1]).length() - Cloth::Segment) < 0.001f);
            QVERIFY(nodes[i].y() < nodes[i - 1].y());
            QVERIFY(nodes[i].z() < -2.0f);
        }
        // A few degrees off the back, the way the game hangs it, and no more.
        QVERIFY(cloth.angle() >= 5.0f && cloth.angle() <= 9.0f);
        // Standing still: it says so at once and costs nothing.
        QVERIFY(!cloth.step(standing(), 1.0f / 60));
    }

    void capeSwingsOnATurnAndSettlesWithoutBouncing()
    {
        Cloth cloth;
        cloth.reset(standing());
        Cloth::Input turning = standing();
        turning.turnRate = 300;
        float peak = 0;
        for (int i = 0; i < 120; i++) {
            QVERIFY(cloth.step(turning, 1.0f / 120));
            peak = std::max(peak, cloth.angle());
        }
        QVERIFY(peak > 12.0f);
        QVERIFY(std::abs(cloth.sway()) > 4.0f);

        // The turn ends. The cape comes back down and stops: it never dips under where it rests and climbs back.
        const float rest = 6.5f;
        float lowest = 100;
        float before = cloth.angle();
        int rises = 0;
        int frames = 0;
        while (cloth.step(standing(), 1.0f / 120) && frames < 120 * 5) {
            lowest = std::min(lowest, cloth.angle());
            if (cloth.angle() > before + 0.001f)
                rises++;
            before = cloth.angle();
            frames++;
        }
        QVERIFY2(frames < 120 * 2, "the cape took more than two seconds to come to rest");
        QVERIFY(lowest > rest - 1.5f);
        QVERIFY2(rises < 40, "the cape bounced on the way down");
        QCOMPARE(cloth.sway(), 0.0f);
    }

    void capeLiftsWhenThePoseSaysSo()
    {
        Cloth still;
        Cloth running;
        still.reset(standing());
        Cloth::Input run = standing();
        run.lift = 40;
        run.wind = 1;
        running.reset(run);
        QVERIFY(running.nodes()[Cloth::Nodes - 1].z() < still.nodes()[Cloth::Nodes - 1].z() - 4.0f);
        QVERIFY(running.nodes()[Cloth::Nodes - 1].y() > still.nodes()[Cloth::Nodes - 1].y());
        // And it never rests while the wind is in it.
        QVERIFY(running.step(run, 1.0f / 60));
        run.wind = 0;
        run.lift = 0;
        int frames = 0;
        while (running.step(run, 1.0f / 60) && frames < 600)
            frames++;
        QVERIFY(frames < 180);
    }

    void capeMovesTheSameAtAnyFrameRate()
    {
        // One second of a run with a turn in it, drawn at 60 frames a second, at 240, and with frames running free.
        Cloth::Input input = standing();
        input.wind = 1;
        input.lift = 30;
        input.turnRate = 180;
        std::array<QVector3D, Cloth::Nodes> ends[3];
        float angles[3];
        const int rates[3] = { 60, 240, 2000 };
        for (int r = 0; r < 3; r++) {
            Cloth cloth;
            cloth.reset(standing());
            for (int frame = 0; frame < rates[r]; frame++)
                cloth.step(input, 1.0f / float(rates[r]));
            ends[r] = cloth.nodes();
            angles[r] = cloth.angle();
        }
        for (int r = 1; r < 3; r++) {
            QVERIFY(std::abs(angles[r] - angles[0]) < 0.25f);
            for (int i = 0; i < Cloth::Nodes; i++)
                QVERIFY((ends[r][i] - ends[0][i]).length() < 0.08f);
        }
        // And it did move: this is not three capes agreeing to hang still.
        QVERIFY(angles[0] > 25.0f);
    }

    void capeIsASheetNotARibbon()
    {
        // Held out by a run, it sags a little toward the hem and no more: no link turns far from the one before it.
        Cloth::Input run = standing();
        run.wind = 1;
        run.lift = 40;
        Cloth cloth;
        cloth.reset(run);
        for (int frame = 0; frame < 480; frame++) {
            run.turnRate = frame % 120 < 30 ? 300.0f : 0.0f;
            cloth.step(run, 1.0f / 240);
            const auto& nodes = cloth.nodes();
            for (int i = 2; i < Cloth::Nodes; i++) {
                const QVector3D a = (nodes[i - 1] - nodes[i - 2]).normalized();
                const QVector3D b = (nodes[i] - nodes[i - 1]).normalized();
                QVERIFY(QVector3D::dotProduct(a, b) > std::cos(qDegreesToRadians(6.0f)));
            }
        }
    }

    void capeStaysOutOfTheBodyInEveryPose()
    {
        for (const QString& name : poseNames()) {
            const Pose pose = poseFromName(name);
            Cloth cloth;
            for (int frame = 0; frame < 240; frame++) {
                RigInput rigged;
                rigged.joints = evaluate(pose, float(frame) / 60);
                Cloth::Input input;
                input.rig = buildRig(rigged);
                input.lift = rigged.joints.capeLift;
                input.turnRate = frame % 80 < 20 ? 250.0f : 0.0f;
                cloth.step(input, 1.0f / 60);

                for (const QVector3D& node : cloth.nodes()) {
                    QVERIFY2(std::isfinite(node.x()) && std::isfinite(node.y()) && std::isfinite(node.z()), qPrintable(name));
                    // On or above the ground.
                    QVERIFY2(node.y() >= FloorY - 0.001f, qPrintable(name));
                    // Outside both legs and the torso.
                    for (const Part part : { RightLeg, LeftLeg, Body }) {
                        const QVector3D p = input.rig.parts[part].inverted().map(node);
                        const bool inside = std::abs(p.x()) < 1.9f && p.y() > -11.9f && p.y() < -0.1f && std::abs(p.z()) < 1.9f;
                        QVERIFY2(!inside, qPrintable(name + QStringLiteral(" frame %1").arg(frame)));
                    }
                }
            }
        }
    }
    void capeMeshIsWhole()
    {
        Cloth cloth;
        cloth.reset(standing());
        std::vector<Vertex> mesh;
        buildCape(cloth.nodes(), QVector3D(1, 0, 0), mesh);
        QCOMPARE(int(mesh.size()), ((Cloth::Nodes - 1) * 4 + 2) * 6);
        QVERIFY(woundOutward(mesh));
        for (const Vertex& v : mesh) {
            QVERIFY(std::abs(v.position[0]) <= 5.001f);
            // Every vertex reads from inside the unwrapped cape on the sheet.
            QVERIFY(v.uv[0] >= 0 && v.uv[0] <= 22 && v.uv[1] >= 0 && v.uv[1] <= 17);
        }
    }

    // ---- poses

    void poseNamesRoundTrip()
    {
        for (const QString& name : poseNames())
            QCOMPARE(poseName(poseFromName(name)), name);
        QCOMPARE(poseFromName(QStringLiteral("no such pose")), Pose::Stand);
        QVERIFY(!poseMoves(Pose::Stand));
        QVERIFY(poseMoves(Pose::Fly));
    }

    void blendStartsAndEndsWhereItShould()
    {
        const Joints a = evaluate(Pose::Run, 0.37f);
        const Joints b = evaluate(Pose::Sit, 1.9f);
        const Joints start = Joints::mix(a, b, 0);
        const Joints end = Joints::mix(a, b, 1);
        const Joints half = Joints::mix(a, b, 0.5f);
        QCOMPARE(start.rightLeg, a.rightLeg);
        QCOMPARE(start.lean, a.lean);
        QCOMPARE(end.rightLeg, b.rightLeg);
        QCOMPARE(end.rise, b.rise);
        QCOMPARE(end.mid, b.mid);
        QCOMPARE(half.rise, (a.rise + b.rise) / 2);
        QCOMPARE(half.rightArm, (a.rightArm + b.rightArm) / 2);
        QCOMPARE(half.wide, (a.wide + b.wide) / 2);
    }

    void posesMoveWithoutJumps()
    {
        for (const QString& name : poseNames()) {
            const Pose pose = poseFromName(name);
            Joints before = evaluate(pose, 0);
            for (int i = 1; i < 600; i++) {
                const Joints now = evaluate(pose, float(i) / 120);
                const float moved = std::max({ (now.head - before.head).length(), (now.rightArm - before.rightArm).length(),
                                               (now.leftLeg - before.leftLeg).length(), std::abs(now.rise - before.rise) * 10 });
                QVERIFY2(moved < 9.0f, qPrintable(name));
                before = now;
            }
        }
    }

    void standingRigKeepsItsFeetDown()
    {
        RigInput input;
        const Rig rig = buildRig(input);
        QCOMPARE(rig.parts[RightLeg].map(QVector3D(0, -12, 0)).y(), 0.0f);
        QCOMPARE(rig.parts[Head].map(QVector3D(0, 8, 0)).y(), 32.0f);
        QVERIFY(rig.parts[Cape].isIdentity());

        // Shifting weight in the idle pose slides the hips, not the feet.
        input.joints = evaluate(Pose::Idle, 2.7f);
        const Rig idle = buildRig(input);
        QVERIFY(std::abs(input.joints.sway) > 0.05f);
        QVERIFY(std::abs(idle.parts[RightLeg].map(QVector3D(0, -12, 0)).x() + 2.0f) < 0.02f);
    }

    void sittingRestsOnTheFloor()
    {
        RigInput input;
        input.joints = evaluate(Pose::Sit, 0);
        const Rig rig = buildRig(input);
        // The underside of the torso is at the hips.
        const float seat = rig.parts[Body].map(QVector3D(0, -12, 0)).y();
        QVERIFY(seat > 0.0f && seat < 3.0f);
        // And the legs point forward.
        QVERIFY(rig.parts[LeftLeg].map(QVector3D(0, -12, 0)).z() > 10.0f);
    }

    void wingMeshIsWholeFoldedAndSpread()
    {
        for (const float spread : { 0.0f, 0.5f, 1.0f }) {
            for (const bool left : { true, false }) {
                std::vector<Vertex> mesh;
                buildWing(left, spread, mesh);
                QCOMPARE(int(mesh.size()), WingVertices);
                QVERIFY(woundOutward(mesh));
                for (const Vertex& v : mesh)
                    QVERIFY(v.uv[0] >= 22 && v.uv[0] <= 46 && v.uv[1] >= 0 && v.uv[1] <= 22);
            }
        }
        // Folded it is the box the game draws, to the texel.
        std::vector<Vertex> folded;
        buildWing(true, 0, folded);
        for (const Vertex& v : folded) {
            QVERIFY(v.position[0] >= -11.001f && v.position[0] <= 1.001f);
            QVERIFY(v.position[1] >= -21.001f && v.position[1] <= 1.001f);
            QVERIFY(v.position[2] >= -3.001f && v.position[2] <= 1.001f);
        }
    }

    void theEyeStaysAboveTheFloor()
    {
        const QSizeF sizes[] = { { 550, 700 }, { 1000, 700 }, { 330, 560 } };
        for (const QSizeF& size : sizes) {
            for (const float zoom : { 0.8f, 1.0f, 2.5f, 4.0f }) {
                Camera camera;
                camera.zoom = zoom;
                camera.bottom = 76;
                camera.top = 46;
                camera.tall = 39.5f;
                const float low = lowestPitch(camera, size, 1.2f, -18.0f);
                QVERIFY(low >= -18.0f && low < 0.0f);
                camera.pitch = low;
                QVERIFY(eyeHeight(camera, size) >= FloorY + 1.2f - 0.01f);
                // A degree lower and it would be under: the limit is a limit, not a guess with slack.
                if (low > -18.0f) {
                    camera.pitch = low - 1.5f;
                    QVERIFY(eyeHeight(camera, size) < FloorY + 1.2f);
                }
            }
        }
        // Dragged down by a pan, the limit rises to keep the eye up.
        Camera panned;
        panned.pan = QPointF(0, -12);
        Camera centred;
        QVERIFY(lowestPitch(panned, QSizeF(600, 700)) > lowestPitch(centred, QSizeF(600, 700)));
    }

    void capesGetEveryFaceAndAnimatedOnesTheirFirstFrame()
    {
        // Painted on the outside only, two frames tall.
        QImage sheet(64, 64, QImage::Format_ARGB32);
        sheet.fill(Qt::transparent);
        for (int y = 1; y < 17; y++) {
            for (int x = 1; x < 11; x++)
                sheet.setPixel(x, y, qRgba(200, 20 * (x - 1), 0, 255));
        }
        for (int y = 33; y < 49; y++) {
            for (int x = 1; x < 11; x++)
                sheet.setPixel(x, y, qRgba(0, 0, 255, 255));
        }
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        QVERIFY(sheet.save(&buffer, "PNG"));
        const QImage cape = decodeCape(png);
        QCOMPARE(cape.size(), QSize(64, 32));
        // The inside is the outside seen from the other side: left and right change places.
        QCOMPARE(cape.pixel(12, 5), cape.pixel(10, 5));
        QCOMPARE(cape.pixel(21, 5), cape.pixel(1, 5));
        QCOMPARE(qAlpha(cape.pixel(0, 5)), 255);
        QCOMPARE(qAlpha(cape.pixel(5, 0)), 255);
        // Nothing invented where the cape has no wings at all.
        QCOMPARE(qAlpha(cape.pixel(28, 10)), 0);

        // A cape that is not twice as wide as one frame is tall, in any multiple, is no cape.
        QVERIFY(decodeCape(QByteArray("nonsense")).isNull());
    }

    void elytraArtIsOnlyWhatWasDrawnAsWings()
    {
        // A cape with wings drawn where the game looks for them.
        QImage drawn(64, 32, QImage::Format_ARGB32);
        drawn.fill(Qt::transparent);
        fill(drawn, QRect(1, 1, 10, 16), qRgba(200, 0, 0, 255));
        fill(drawn, QRect(24, 2, 10, 20), qRgba(90, 0, 0, 255));
        QVERIFY(hasElytraArt(drawn));

        // A cape and nothing else.
        QImage capeOnly(64, 32, QImage::Format_ARGB32);
        capeOnly.fill(Qt::transparent);
        fill(capeOnly, QRect(0, 0, 22, 17), qRgba(200, 0, 0, 255));
        QVERIFY(!hasElytraArt(capeOnly));

        // A picture laid over the whole sheet: paint where wings go, but nobody drew wings.
        QImage flooded(64, 32, QImage::Format_ARGB32);
        flooded.fill(qRgba(80, 140, 60, 255));
        QVERIFY(!hasElytraArt(flooded));
        QVERIFY(!hasElytraArt(QImage()));
    }

    void wingIsAThinPlate()
    {
        std::vector<Vertex> folded;
        buildWing(true, 0, folded);
        float nearest = 100;
        float farthest = -100;
        for (const Vertex& v : folded) {
            nearest = std::min(nearest, v.position[2]);
            farthest = std::max(farthest, v.position[2]);
        }
        // One texel through, the game's size across and along.
        QVERIFY(farthest - nearest <= 1.001f);
    }

    void capeTrayRules()
    {
        using Wardrobe::CapeEntry;
        const QList<CapeEntry> ordered = Wardrobe::orderCapes({ { "c", "vanilla" }, { "a", "Migrator" }, { "b", "cherry" }, { "d", "Birthday" } }, "c");
        QCOMPARE(ordered[0].id, QStringLiteral("c"));
        QCOMPARE(ordered[1].name, QStringLiteral("Birthday"));
        QCOMPARE(ordered[2].name, QStringLiteral("cherry"));
        QCOMPARE(ordered[3].name, QStringLiteral("Migrator"));
        QCOMPARE(Wardrobe::orderCapes({ { "b", "B" }, { "a", "a" } }, QString())[0].id, QStringLiteral("a"));

        // 42 wide tiles, 8 apart, in 330: six fit.
        QCOMPARE(Wardrobe::tilesInRow(330, 42, 8, 0), 0);
        QCOMPARE(Wardrobe::tilesInRow(330, 42, 8, 2), 2);
        QCOMPARE(Wardrobe::tilesInRow(330, 42, 8, 6), 6);
        // One more than fits: five show and the sixth place opens the rest.
        QCOMPARE(Wardrobe::tilesInRow(330, 42, 8, 7), 5);
        QCOMPARE(Wardrobe::tilesInRow(330, 42, 8, 47), 5);
        QCOMPARE(Wardrobe::tilesInRow(20, 42, 8, 47), 1);

        QVERIFY(Wardrobe::capeMatches("Cherry Blossom", "cher"));
        QVERIFY(Wardrobe::capeMatches("Cherry Blossom", "blo che"));
        QVERIFY(!Wardrobe::capeMatches("Cherry Blossom", "cherry pie"));
        QVERIFY(Wardrobe::capeMatches("Anything", "  "));
    }

    void wingsSpread()
    {
        RigInput folded;
        RigInput spread;
        spread.wings = 1;
        // The tip of the left wing: its far lower corner.
        const QVector3D tip(0, -20, -1);
        const QVector3D down = buildRig(folded).parts[LeftWing].map(tip);
        const QVector3D out = buildRig(spread).parts[LeftWing].map(tip);
        QVERIFY(down.y() < 8.0f);
        QVERIFY(out.x() > 20.0f);
        QVERIFY(out.y() > 18.0f);
    }

    // ---- framing and the photo

    void cameraFitsTheFigure()
    {
        const QSizeF sizes[] = { { 400, 700 }, { 900, 500 }, { 300, 300 }, { 1600, 400 } };
        for (const QSizeF& size : sizes) {
            SkinFrame frame;
            Camera camera;
            camera.yaw = 28;
            camera.pitch = 9;
            placeCamera(frame, camera, size);
            const QMatrix4x4 seen = frame.projection * frame.view;
            // The soles, the shoulders at their widest, and the top of the head.
            const QVector3D reach[] = { { 4, 0, 2 }, { 8, 24, 2 }, { 4, 32, 4 } };
            for (const QVector3D& corner : reach) {
                for (const float sx : { -1.0f, 1.0f }) {
                    for (const float sz : { -1.0f, 1.0f }) {
                        const QVector3D p = seen.map(QVector3D(corner.x() * sx, corner.y(), corner.z() * sz));
                        QVERIFY(std::abs(p.x()) < 1.0f && std::abs(p.y()) < 1.0f);
                    }
                }
            }
        }
    }

    void insetsMoveTheFigureIntoWhatIsLeft()
    {
        const QSizeF size(500, 800);
        SkinFrame frame;
        Camera camera;
        camera.bottom = 200;
        placeCamera(frame, camera, size);
        const QMatrix4x4 seen = frame.projection * frame.view;
        auto screenY = [&](float y) { return (0.5f - seen.map(QVector3D(0, y, 0)).y() / 2) * float(size.height()); };
        // Feet above the inset, head below the top, and the figure centred in between.
        QVERIFY(screenY(0) < 600.0f);
        QVERIFY(screenY(32) > 0.0f);
        QVERIFY(std::abs((screenY(0) + screenY(32)) / 2 - 300.0f) < 12.0f);
    }

    void photoSizesKeepTheirShape()
    {
        QCOMPARE(photoSize(1024, QStringLiteral("square")), QSize(1024, 1024));
        QCOMPARE(photoSize(1024, QStringLiteral("portrait")), QSize(768, 1024));
        QCOMPARE(photoSize(1024, QStringLiteral("wide")), QSize(1820, 1024));
        // Nothing larger than a graphics card will take, whatever is asked for.
        QCOMPARE(photoSize(100000, QStringLiteral("square")), QSize(4096, 4096));
        QCOMPARE(photoSize(4096, QStringLiteral("wide")), QSize(4096, 2304));
        QCOMPARE(photoSize(1, QStringLiteral("nonsense")), QSize(64, 64));
    }

    void photoComesOutStraight()
    {
        // What comes back from the card has color already multiplied by alpha. A PNG wants it plain.
        QImage drawn(4, 4, QImage::Format_RGBA8888_Premultiplied);
        drawn.fill(Qt::transparent);
        drawn.setPixelColor(1, 1, QColor(255, 0, 0, 255));
        drawn.setPixelColor(2, 2, QColor(0, 255, 0, 128));
        const QImage photo = finishPhoto(drawn);
        QCOMPARE(photo.format(), QImage::Format_ARGB32);
        QCOMPARE(qAlpha(photo.pixel(0, 0)), 0);
        QCOMPARE(photo.pixel(1, 1), qRgba(255, 0, 0, 255));
        QCOMPARE(qAlpha(photo.pixel(2, 2)), 128);
        QVERIFY(qGreen(photo.pixel(2, 2)) > 250);

        QCOMPARE(photoFileName(QStringLiteral("Ember knight"), QStringLiteral("wave"), 3), QStringLiteral("Ember knight wave 3.png"));
        QCOMPARE(photoFileName(QStringLiteral("a/b:c"), QStringLiteral("idle"), 0), QStringLiteral("a b c idle.png"));
        QCOMPARE(photoFileName(QString(), QStringLiteral("idle"), 0), QStringLiteral("Skin idle.png"));
    }

    // ---- the brush and the tools behind it

    void lineFollowsThePointerAndIsOneUndoStep()
    {
        SkinDocument doc;
        SkinBrush brush;
        brush.setDocument(&doc);
        brush.setColor(QColor(255, 0, 0));
        brush.setTool(QStringLiteral("line"));
        QSignalSpy finished(&brush, &SkinBrush::finished);

        // On the front of the head: dragged out one way, then back to somewhere else.
        brush.press(8, 8);
        brush.drag(15, 15);
        QCOMPARE(doc.pixel(12, 12), QColor(255, 0, 0));
        brush.drag(15, 8);
        // The first try is gone: only the line to where the pointer is now is left.
        QCOMPARE(doc.pixel(12, 12).alpha(), 0);
        QCOMPARE(doc.pixel(12, 8), QColor(255, 0, 0));
        brush.release();
        QCOMPARE(finished.count(), 1);

        QVERIFY(doc.canUndo());
        doc.undo();
        QCOMPARE(doc.pixel(12, 8).alpha(), 0);
        QVERIFY(!doc.canUndo());
        QCOMPARE(brush.cost().value(QStringLiteral("steps")).toInt(), 3);
    }

    void shadingTouchesATexelOncePerStroke()
    {
        SkinDocument doc;
        doc.paint(10, 10, QColor(120, 120, 120), 1);
        SkinBrush brush;
        brush.setDocument(&doc);
        brush.setTool(QStringLiteral("shade"));

        brush.press(10, 10);
        const QColor once = doc.pixel(10, 10);
        QVERIFY(once.lightness() < 120);
        // Scrubbing back and forth over it in the same stroke does not keep darkening it.
        brush.drag(11, 10);
        brush.drag(10, 10);
        brush.drag(11, 10);
        brush.drag(10, 10);
        QCOMPARE(doc.pixel(10, 10), once);
        brush.release();

        // A new stroke darkens it again, and lightening brings it back up.
        brush.press(10, 10);
        brush.release();
        QVERIFY(doc.pixel(10, 10).lightness() < once.lightness());
        brush.setTool(QStringLiteral("lighten"));
        brush.press(10, 10);
        brush.release();
        QVERIFY(std::abs(doc.pixel(10, 10).lightness() - once.lightness()) <= 2);
        // Nothing is painted where there was nothing.
        brush.press(20, 10);
        brush.release();
        QCOMPARE(doc.pixel(20, 10).alpha(), 0);
    }

    void boxAndPick()
    {
        SkinDocument doc;
        SkinBrush brush;
        brush.setDocument(&doc);
        brush.setColor(QColor(0, 0, 255));
        brush.setTool(QStringLiteral("box"));
        brush.press(9, 9);
        brush.drag(13, 12);
        brush.release();
        QCOMPARE(doc.pixel(9, 9), QColor(0, 0, 255));
        QCOMPARE(doc.pixel(13, 12), QColor(0, 0, 255));
        QCOMPARE(doc.pixel(11, 9), QColor(0, 0, 255));
        QCOMPARE(doc.pixel(11, 10).alpha(), 0);

        QSignalSpy picked(&brush, &SkinBrush::picked);
        brush.setTool(QStringLiteral("pick"));
        brush.press(11, 10);
        QCOMPARE(picked.count(), 0);
        brush.press(11, 9);
        QCOMPARE(picked.count(), 1);
        QCOMPARE(picked.first().first().value<QColor>(), QColor(0, 0, 255));

        brush.hover(11, 9);
        QCOMPARE(brush.cursorRect(), QRectF(11, 9, 1, 1));
        QVERIFY(brush.hoverText().contains(QStringLiteral("11, 9")));
        brush.hover(-1, -1);
        QVERIFY(!brush.hovering());
        QVERIFY(brush.cursorRect().isEmpty());
    }

    // ---- what the wardrobe remembers, and what it finds elsewhere

    void notesSurviveARestart()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("notes.json");
        {
            Wardrobe::SkinNotes notes(path);
            notes.setFavourite("Fox", true);
            notes.markWorn("Knight", 1700000000000);
            notes.skinRenamed("Fox", "Red fox");
            const auto taken = notes.take("Knight");
            QCOMPARE(taken.worn, qint64(1700000000000));
            QCOMPARE(notes.worn("Knight"), qint64(0));
            notes.restore("Knight", taken);
        }
        Wardrobe::SkinNotes again(path);
        QVERIFY(again.favourite("Red fox"));
        QVERIFY(!again.favourite("Fox"));
        QCOMPARE(again.worn("Knight"), qint64(1700000000000));
        again.setFavourite("Red fox", false);
        QVERIFY(again.note("Red fox").isEmpty());
    }

    void findsSkinsOfOtherLaunchers()
    {
        QTemporaryDir roaming;
        auto pngOf = [](QRgb color, int height) {
            QImage image(64, height, QImage::Format_ARGB32);
            image.fill(color);
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            image.save(&buffer, "PNG");
            return bytes;
        };
        const QByteArray red = pngOf(qRgba(200, 0, 0, 255), 64);
        const QByteArray old = pngOf(qRgba(0, 0, 200, 255), 32);

        QDir(roaming.path()).mkpath(".minecraft");
        QDir(roaming.path()).mkpath("PrismLauncher/skins");
        QDir(roaming.path()).mkpath("PollyMC/skins");
        QJsonObject one{ { "name", "Red one" }, { "skinImage", QString::fromLatin1("data:image/png;base64," + red.toBase64()) }, { "slim", true } };
        QJsonObject broken{ { "name", "Broken" }, { "skinImage", "data:image/png;base64,AAAA" } };
        QFile json(roaming.filePath(".minecraft/launcher_custom_skins.json"));
        QVERIFY(json.open(QIODevice::WriteOnly));
        json.write(QJsonDocument(QJsonObject{ { "customSkins", QJsonObject{ { "a", one }, { "b", broken } } } }).toJson());
        json.close();

        auto put = [&](const QString& where, const QByteArray& data) {
            QFile file(roaming.filePath(where));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(data);
        };
        put("PrismLauncher/skins/Blue classic.png", old);
        put("PrismLauncher/skins/same red again.png", red);
        put("PrismLauncher/skins/notes.txt", "not a skin");
        put("PrismLauncher/skins/index.json", R"({"skins":[{"name":"Blue classic","model":"SLIM"}]})");
        put("PollyMC/skins/ours.png", pngOf(qRgba(0, 200, 0, 255), 64));

        // The launcher's own folder is left out; here that is the PollyMC one.
        const auto found = Wardrobe::findLauncherSkins(roaming.path(), roaming.filePath("PollyMC/skins"));
        QCOMPARE(found.size(), 2);
        QCOMPARE(found[0].name, QStringLiteral("Red one"));
        QCOMPARE(found[0].launcher, QStringLiteral("Minecraft Launcher"));
        QVERIFY(found[0].slim);
        QCOMPARE(found[1].name, QStringLiteral("Blue classic"));
        QVERIFY(found[1].slim);
        QVERIFY(found[0].digest != found[1].digest);
        QCOMPARE(Wardrobe::pictureDigest(red), found[0].digest);
        // Nothing was written anywhere it looked.
        QCOMPARE(QDir(roaming.filePath("PrismLauncher/skins")).entryList(QDir::Files).size(), 4);
        QVERIFY(Wardrobe::findLauncherSkins(QString()).isEmpty());
    }

    void plainWingsArePainted()
    {
        const QImage wings = plainWings(QColor(120, 120, 140));
        QCOMPARE(wings.size(), QSize(64, 32));
        QCOMPARE(qAlpha(wings.pixel(30, 10)), 255);
        // The cape's own corner of the sheet stays empty.
        QCOMPARE(qAlpha(wings.pixel(5, 5)), 0);
    }
};

QTEST_GUILESS_MAIN(SkinKitTest)

#include "SkinKit_test.moc"
