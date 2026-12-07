// SPDX-License-Identifier: GPL-3.0-only
#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

#include "ui/shell/skin/SkinBrush.h"
#include "ui/shell/skin/SkinCape.h"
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

// A figure standing still on the floor.
CapeInput standing()
{
    CapeInput input;
    input.rig = buildRig(RigInput());
    return input;
}

CapeInput fromJoints(const Joints& joints, float rate, bool slim)
{
    RigInput rigged;
    rigged.joints = joints;
    rigged.slim = slim;
    CapeInput input;
    input.rig = buildRig(rigged);
    input.speed = joints.speed * rate;
    input.bob = joints.bob;
    input.crouch = joints.crouch;
    return input;
}

// A pose as the view plays it, `t` seconds in.
CapeInput posed(Pose pose, float t, bool slim = false)
{
    return fromJoints(evaluate(pose, t), 1.0f, slim);
}

// One pose into another as the view changes them: what the limbs were doing held, the new pose blended in over
// 0.4 of a second (or put on at once), running at `rate` of its pace.
CapeInput blended(Pose from, Pose to, float t, float rate, bool slim, bool blend = true)
{
    const float b = blend ? std::min(1.0f, t / 0.4f) : 1.0f;
    return fromJoints(Joints::mix(evaluate(from, 0.5f), evaluate(to, t), b * b * (3 - 2 * b)), rate, slim);
}

QVector3D middleOf(const CapePoints& points, int row)
{
    return (points[row * 2] + points[row * 2 + 1]) / 2;
}

// How far out from the back the first stretch below the hinge points, in degrees, measured from the upright
// figure the way the game measures it.
float hingeOut(const CapePoints& points, const Rig& rig)
{
    const QMatrix4x4 toBack = rig.shoulders.inverted();
    const QVector3D d = toBack.map(middleOf(points, 1)) - toBack.map(middleOf(points, 0));
    return qRadiansToDegrees(std::atan2(-d.z(), -d.y())) + rig.hunch;
}

// The most any two stretches of the board point apart, in degrees.
float bendOf(const CapePoints& points)
{
    float most = 0;
    for (int a = 0; a + 1 < CapeRows; a++) {
        const QVector3D da = (middleOf(points, a + 1) - middleOf(points, a)).normalized();
        for (int b = a + 1; b + 1 < CapeRows; b++) {
            const QVector3D db = (middleOf(points, b + 1) - middleOf(points, b)).normalized();
            most = std::max(most, qRadiansToDegrees(std::acos(std::clamp(QVector3D::dotProduct(da, db), -1.0f, 1.0f))));
        }
    }
    return most;
}

// Empty when the board is flat across: every row ten texels long, all of them parallel, and each square to the
// board's length, so nothing folds or twists across the width.
QString twistOf(const CapePoints& points)
{
    const QVector3D first = (points[1] - points[0]).normalized();
    for (int r = 0; r < CapeRows; r++) {
        const QVector3D row = points[r * 2 + 1] - points[r * 2];
        if (std::abs(row.length() - 10.0f) > 0.001f)
            return QStringLiteral("row %1 is %2 long").arg(r).arg(row.length());
        if (QVector3D::crossProduct(row.normalized(), first).length() > 0.0005f)
            return QStringLiteral("row %1 is not parallel to the top").arg(r);
        if (r + 1 < CapeRows) {
            const QVector3D along = (middleOf(points, r + 1) - middleOf(points, r)).normalized();
            if (std::abs(QVector3D::dotProduct(along, row.normalized())) > 0.0005f)
                return QStringLiteral("stretch %1 is skewed").arg(r);
        }
    }
    return QString();
}

// Empty when the board, sampled every texel across and every half texel down, is outside both legs with their
// trousers on, behind the plane of the back, below the line of the shoulders and above the floor.
QString throughSomething(const CapePoints& points, const Rig& rig, bool slim)
{
    const QMatrix4x4 toBack = rig.shoulders.inverted();
    std::vector<std::pair<const Box*, QMatrix4x4>> legs;
    for (const Box& box : boxes()) {
        if (box.overlay && box.sheet == SkinSheet && box.usedWith(slim) && (box.part == RightLeg || box.part == LeftLeg))
            legs.push_back({ &box, rig.parts[box.part].inverted() });
    }
    for (int r = 0; r + 1 < CapeRows; r++) {
        for (int t = 0; t <= 4; t++) {
            for (int u = 0; u <= 10; u++) {
                const QVector3D a = points[r * 2] + (points[r * 2 + 1] - points[r * 2]) * (float(u) / 10);
                const QVector3D b = points[r * 2 + 2] + (points[r * 2 + 3] - points[r * 2 + 2]) * (float(u) / 10);
                const QVector3D p = a + (b - a) * (float(t) / 4);
                const QString at = QStringLiteral("stretch %1, %2 down, %3 across").arg(r).arg(t).arg(u);
                if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z()))
                    return at + QStringLiteral(" is not a number");
                if (p.y() < FloorY - 0.001f)
                    return at + QStringLiteral(" under the floor");
                const QVector3D q = toBack.map(p);
                if (q.z() > -2.34f || q.y() > 0.02f)
                    return at + QStringLiteral(" in front of the back or over the shoulders, %1 %2 %3").arg(q.x()).arg(q.y()).arg(q.z());
                for (const auto& [box, toLeg] : legs) {
                    const QVector3D l = toLeg.map(p);
                    // A slice of a corner thinner than this can fall between the places the board is kept clear.
                    const float grow = box->inflate - 0.1f;
                    const QVector3D lo = box->min - QVector3D(grow, grow, grow);
                    const QVector3D hi = box->max + QVector3D(grow, grow, grow);
                    if (l.x() > lo.x() && l.x() < hi.x() && l.y() > lo.y() && l.y() < hi.y() && l.z() > lo.z() && l.z() < hi.z())
                        return at + QStringLiteral(" inside the %1 at %2 %3 %4").arg(partKey(box->part)).arg(l.x()).arg(l.y()).arg(l.z());
                }
            }
        }
    }
    return QString();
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

    // ---- the cape

    void gameCapeKeepsTheGamesNumbers()
    {
        // The game's rule run as the game runs it, held at each speed until its cloak has caught up. Standing it hangs
        // 6 degrees off the back; walking (4.317 blocks a second) the cloak trails three ticks' travel, 0.648 of a
        // block, so it is out 6 + 64.8 / 2; sprinting (5.612) 6 + 84.2 / 2; a crouch adds 25.
        struct Case {
            Pose pose;
            float out;
        };
        const Case cases[] = { { Pose::Stand, 6.0f }, { Pose::Idle, 6.0f }, { Pose::Walk, 38.38f }, { Pose::Run, 48.09f }, { Pose::Crouch, 31.0f } };
        for (const Case& c : cases) {
            CapeInput input = posed(c.pose, 0);
            // The stride's bob held at the moment it adds nothing, so the angle is the trailing alone.
            input.bob = QVector2D(0, 1);
            GameCape game;
            game.reset(standing());
            for (int frame = 0; frame < 240 * 3; frame++)
                game.step(input, 1.0f / 240);
            const CapeAngles a = game.angles();
            qInfo("game, %s: out %.2f, roll %.2f, yaw %.2f", qPrintable(poseName(c.pose)), double(a.out), double(a.roll), double(a.yaw));
            QVERIFY2(std::abs(a.out - c.out) < 0.05f, qPrintable(poseName(c.pose) + QStringLiteral(" out %1").arg(a.out)));
            QVERIFY(std::abs(a.roll) < 0.001f && std::abs(a.yaw) < 0.001f);
            QVERIFY(std::abs(GameCape::settled(input).out - c.out) < 0.05f);
        }

        // The bob: at the top of a stride a walk adds 32 times a tenth of a block.
        CapeInput walking = posed(Pose::Walk, 0);
        walking.bob = QVector2D(1, 0);
        QVERIFY(std::abs(GameCape::settled(walking).out - (38.38f + 3.2f)) < 0.05f);

        // Its limits: however fast, out no more than 6 + 150 / 2, and moving sideways tips it by no more than 20 / 2,
        // rolled one way and turned the other by the same amount.
        CapeInput fast = standing();
        fast.speed = 200;
        QVERIFY(std::abs(GameCape::settled(fast).out - 81.0f) < 0.001f);
        GameCape slid;
        CapeInput sliding = standing();
        slid.reset(sliding);
        for (int frame = 0; frame < 240; frame++) {
            // Five blocks a second toward the figure's left, +x.
            sliding.rig.shoulders.translate(5.0f * 16.0f / 240, 0, 0);
            slid.step(sliding, 1.0f / 240);
            QVERIFY(std::abs(slid.angles().roll + slid.angles().yaw) < 0.001f);
        }
        QVERIFY2(std::abs(slid.angles().roll + 10.0f) < 0.001f, qPrintable(QString::number(slid.angles().roll)));
    }

    void capeHingeFollowsTheGameInEverySteadyPose()
    {
        // In every pose held for a while, the stage's hinge is within a few degrees of the game's. The stage's bob is
        // drawn live and the game's between its ticks, which is most of what difference there is.
        for (const bool slim : { false, true }) {
            for (const QString& name : poseNames()) {
                const Pose pose = poseFromName(name);
                if (pose == Pose::Fly)
                    continue;
                StageCape cape;
                GameCape game;
                cape.reset(posed(pose, 0, slim));
                game.reset(posed(pose, 0, slim));
                float worst = 0;
                for (int frame = 0; frame < 240 * 4; frame++) {
                    const CapeInput input = posed(pose, float(frame) / 240, slim);
                    cape.step(input, 1.0f / 240);
                    game.step(input, 1.0f / 240);
                    if (frame < 240 * 2)
                        continue;
                    worst = std::max(worst, std::abs(hingeOut(cape.points(), input.rig) - game.angles().out));
                }
                qInfo("%s %s: the hinge at most %.2f degrees from the game's", qPrintable(name), slim ? "slim" : "classic", double(worst));
                QVERIFY2(worst < 4.0f, qPrintable(name + QStringLiteral(" %1").arg(worst)));
            }
        }
    }

    void capeTipsLikeTheGameWalkingRoundATurn()
    {
        // Walking and turned steadily under the mouse, the game's cloak trails the way the figure was going a moment
        // ago and tips the board to one side. The stage's cape tips the same way by about as much.
        for (const Pose pose : { Pose::Walk, Pose::Run }) {
            for (const float rate : { 60.0f, 150.0f, -150.0f }) {
                StageCape cape;
                GameCape game;
                cape.reset(posed(pose, 0));
                game.reset(posed(pose, 0));
                float worst = 0;
                for (int frame = 0; frame < 240 * 3; frame++) {
                    CapeInput input = posed(pose, float(frame) / 240);
                    input.turn = rate * float(frame) / 240;
                    cape.step(input, 1.0f / 240);
                    game.step(input, 1.0f / 240);
                    if (frame > 240 * 2)
                        worst = std::max(worst, std::abs(cape.angles().roll - game.angles().roll));
                }
                qInfo("%s turning %.0f degrees a second: rolled %.2f, the game %.2f, at most %.2f apart", qPrintable(poseName(pose)), double(rate),
                      double(cape.angles().roll), double(game.angles().roll), double(worst));
                QVERIFY(std::abs(game.angles().roll) > 2.0f);
                QVERIFY2(worst < 1.5f, qPrintable(QString::number(worst)));
            }
        }
    }
    void capeBendsOnlyALittleAndNeverAcross()
    {
        // The bend is the most any two stretches of the board point apart, in degrees, measured off the points. It is
        // measured where nothing is in the way of the board (a resting fold over a leg or onto the floor is not a bend
        // of its own), through changes between the poses that stand: at most 8.5 degrees. And on every step in every
        // pose the board is flat across: every row the same ten texels, all parallel, all square to the board's length.
        const Pose free[] = { Pose::Stand, Pose::Idle, Pose::Walk, Pose::Run, Pose::Wave, Pose::Look };
        float most = 0;
        for (const Pose from : free) {
            for (const Pose to : free) {
                StageCape cape;
                cape.reset(posed(from, 0));
                for (int frame = 0; frame < 240 * 3; frame++) {
                    const float t = float(frame) / 240;
                    const CapeInput input = blended(from, to, t, 1.0f, false);
                    cape.step(input, 1.0f / 240);
                    // While the pose is still changing a leg can swing into the board, and where it rests on it is not bend.
                    const float bend = frame > 240 ? bendOf(cape.points()) : 0.0f;
                    most = std::max(most, bend);
                    QVERIFY2(bend <= 8.5f, qPrintable(QStringLiteral("%1 to %2 frame %3: %4").arg(poseName(from), poseName(to)).arg(frame).arg(bend)));
                    QVERIFY(cape.bend() <= 8.5f);
                }
            }
        }
        qInfo("the most the board bent: %.2f degrees", double(most));
        QVERIFY(most > 1.0f);

        for (const QString& name : poseNames()) {
            StageCape cape;
            cape.reset(posed(Pose::Run, 0));
            for (int frame = 0; frame < 240 * 2; frame++) {
                CapeInput input = blended(Pose::Run, poseFromName(name), float(frame) / 240, 1.0f, false);
                input.turn = float(frame) * 3.0f;
                cape.step(input, 1.0f / 240);
                const QString twisted = twistOf(cape.points());
                QVERIFY2(twisted.isEmpty(), qPrintable(name + QStringLiteral(" frame %1: ").arg(frame) + twisted));
            }
        }
    }

    void capeMovesTheSameAtAnyFrameRate()
    {
        // A second and a quarter of a walk into a run with a drag in it, drawn at 60 frames a second, at 144 and at 240.
        auto input = [](float t) {
            CapeInput in = blended(Pose::Walk, Pose::Run, t, 1.0f, false);
            in.turn = t < 0.5f ? 0.0f : std::min(1.0f, t - 0.5f) * 240.0f;
            return in;
        };
        const int rates[3] = { 60, 144, 240 };
        CapePoints ends[3];
        CapeAngles angles[3];
        for (int r = 0; r < 3; r++) {
            StageCape cape;
            cape.reset(input(0));
            const int frames = rates[r] * 5 / 4;
            for (int frame = 1; frame <= frames; frame++)
                cape.step(input(float(frame) / float(rates[r])), 1.0f / float(rates[r]));
            ends[r] = cape.points();
            angles[r] = cape.angles();
        }
        float most = 0;
        for (int r = 1; r < 3; r++) {
            for (size_t i = 0; i < ends[0].size(); i++)
                most = std::max(most, (ends[r][i] - ends[0][i]).length());
            QVERIFY2(std::abs(angles[r].out - angles[0].out) < 0.5f && std::abs(angles[r].roll - angles[0].roll) < 0.3f,
                     qPrintable(QStringLiteral("at %1 frames a second").arg(rates[r])));
        }
        qInfo("60, 144 and 240 frames a second end at most %.3f texels apart", double(most));
        QVERIFY(most < 0.15f);
        QVERIFY(std::abs(angles[0].roll) > 1.0f);
    }

    void capeNeverGoesThroughTheBodyOrTheFloor()
    {
        // Every pose into every other, classic and slim, blended as the view blends them and put on at once, with a
        // drag in the middle and then the figure slowing to a stop. On every step: no part of the board inside a leg
        // or its trousers, nothing in front of the back or over the shoulders, nothing under the floor. Once still it
        // is asleep, in the pose's own resting shape.
        const QStringList names = poseNames();
        for (const bool slim : { false, true }) {
            for (const bool blend : { true, false }) {
                for (const QString& fromName : names) {
                    for (const QString& toName : names) {
                        const Pose from = poseFromName(fromName);
                        const Pose to = poseFromName(toName);
                        // Flying puts the elytra on, and a figure in its wings shows no cape.
                        if (from == to || to == Pose::Fly)
                            continue;
                        const QString where = QStringLiteral("%1 to %2, %3, %4").arg(fromName, toName, slim ? "slim" : "classic", blend ? "blended" : "at once");
                        StageCape cape;
                        cape.reset(posed(from, 0, slim));
                        for (int frame = 0; frame < 240 * 3; frame++) {
                            const float t = float(frame) / 240;
                            CapeInput input = blended(from, to, t, 1.0f, slim, blend);
                            input.turn = t < 1.0f ? 0.0f : t < 1.6f ? (t - 1.0f) * 400.0f : 240.0f;
                            cape.step(input, 1.0f / 240);
                            const QString wrong = throughSomething(cape.points(), input.rig, slim);
                            QVERIFY2(wrong.isEmpty(), qPrintable(where + QStringLiteral(" frame %1: ").arg(frame) + wrong));
                        }
                        // The pose's pace eases to nothing and the figure stands still where it is.
                        CapeInput still = blended(from, to, 3.0f, 0.0f, slim, blend);
                        still.turn = 240.0f;
                        int frames = 0;
                        while (cape.step(still, 1.0f / 240) && frames < 240 * 4)
                            frames++;
                        QVERIFY2(cape.asleep(), qPrintable(where + QStringLiteral(" never came to rest")));
                        QVERIFY2(frames < 240 * 2, qPrintable(where + QStringLiteral(" took %1 steps to rest").arg(frames)));
                        QVERIFY2(cape.points() == StageCape::rest(still), qPrintable(where + QStringLiteral(" rests off its resting shape")));
                        QVERIFY2(throughSomething(cape.points(), still.rig, slim).isEmpty(), qPrintable(where));
                    }
                }
            }
        }
    }

    void capeSleepsAndRestsTheSameEveryTime()
    {
        StageCape cape;
        cape.reset(posed(Pose::Walk, 0));
        for (int frame = 0; frame < 240; frame++)
            cape.step(posed(Pose::Walk, float(frame) / 240), 1.0f / 240);
        QVERIFY(!cape.asleep());

        // The figure stops: it settles, and says so, within two seconds.
        CapeInput input = posed(Pose::Idle, 0);
        int frames = 0;
        while (cape.step(input, 1.0f / 240) && frames < 240 * 10)
            frames++;
        qInfo("from a walk to still in %.2f s", double(frames) / 240);
        QVERIFY2(frames < 480, qPrintable(QString::number(frames)));
        QVERIFY(cape.asleep());

        // Asleep, nothing about it changes, not by a hair, however long it is asked.
        const CapePoints rest = cape.points();
        QVERIFY(rest == StageCape::rest(input));
        for (int frame = 0; frame < 2000; frame++)
            QVERIFY(!cape.step(input, 1.0f / 240));
        QVERIFY(cape.points() == rest);

        // The same shape whichever way it is asked for, and whichever way the figure is turned.
        StageCape again;
        again.reset(input);
        QVERIFY(again.points() == rest);
        input.turn = 120;
        again.reset(input);
        QVERIFY(again.points() == rest);

        // It hangs from the top of the back, 6 degrees out, down to the backs of the knees.
        const CapeInput standingStill = standing();
        const CapePoints hanging = StageCape::rest(standingStill);
        QVERIFY((hanging[0] - QVector3D(-5, 24, -2.36f)).length() < 0.01f);
        QVERIFY((hanging[1] - QVector3D(5, 24, -2.36f)).length() < 0.01f);
        QVERIFY(std::abs(hingeOut(hanging, standingStill.rig) - 6.0f) < 0.01f);
        QVERIFY(std::abs(hanging[CapeRows * 2 - 1].y() - (24.0f - 16.0f * std::cos(qDegreesToRadians(6.0f)))) < 0.01f);

        // And it wakes for a turn.
        input.turn = 2;
        QVERIFY(cape.step(input, 1.0f / 240));
    }

    void capeAnswersADragAndAFlickWithinLimits()
    {
        // The view's own turns: an ordinary drag (300 degrees a second for 0.4 of a second) and the hardest flick it
        // allows (1100 degrees a second), each let go and coasting down as the view coasts, slowing with a 0.42 s time
        // constant. The cape tips no more than two degrees further than the game's own board in the same turn, never past the game's
        // 10 degrees; standing, an ordinary drag tips it a good deal less. It lifts a little, never swings past where it
        // rests, and is back at rest within half a second of the view coming to a stop.
        struct Turn {
            const char* name;
            float spin;
            float held;
            float mostLift;
        };
        const Turn turns[] = { { "ordinary drag", 300, 0.4f, 3.0f }, { "hard flick", 1100, 0.1f, 5.5f } };
        for (const Turn& turn : turns) {
            for (const Pose pose : { Pose::Idle, Pose::Walk, Pose::Run, Pose::Crouch }) {
                StageCape cape;
                GameCape game;
                CapeInput input = posed(pose, 0);
                cape.reset(input);
                game.reset(input);
                const float rest = cape.angles().out;
                float spin = turn.spin;
                float yaw = 0;
                float tip = 0;
                float gameTip = 0;
                float lift = 0;
                float peak = 0;
                float wrongWay = 0;
                float stopped = -1;
                float back = -1;
                for (int frame = 0; frame < 240 * 5; frame++) {
                    const float t = float(frame) / 240;
                    if (t > turn.held)
                        spin *= std::exp(-(1.0f / 240) / 0.42f);
                    if (std::abs(spin) < 1.5f)
                        spin = 0;
                    yaw += spin / 240;
                    input = posed(pose, 0);
                    input.turn = yaw;
                    cape.step(input, 1.0f / 240);
                    game.step(input, 1.0f / 240);
                    const CapeAngles a = cape.angles();
                    tip = std::max({ tip, std::abs(a.roll), std::abs(a.yaw) });
                    gameTip = std::max(gameTip, std::abs(game.angles().roll));
                    lift = std::max(lift, a.out - rest);
                    // Turning +y the hem swings to +x and back toward 0, never past it.
                    peak = std::max(peak, a.roll);
                    if (peak > 1.0f)
                        wrongWay = std::max(wrongWay, -a.roll);
                    if (stopped < 0 && spin == 0)
                        stopped = t;
                    if (stopped >= 0 && back < 0 && std::abs(a.roll) < 0.25f && std::abs(a.out - rest) < 0.25f)
                        back = t;
                }
                qInfo("%s, %s: tipped %.2f (the game %.2f), lifted %.2f, %.2f past rest, back %.2f s after the view stopped", turn.name,
                      qPrintable(poseName(pose)), double(tip), double(gameTip), double(lift), double(wrongWay), double(back - stopped));
                QVERIFY2(tip <= gameTip + 2.0f && tip <= 10.0f, qPrintable(QString::number(tip)));
                if (pose == Pose::Idle && turn.spin < 500)
                    QVERIFY(tip < 7.0f);
                QVERIFY2(lift <= turn.mostLift, qPrintable(QString::number(lift)));
                QVERIFY(peak > 1.0f);
                QVERIFY2(wrongWay < 0.2f, qPrintable(QString::number(wrongWay)));
                QVERIFY(back >= 0 && back - stopped <= 0.5f);
            }
        }
    }
    void capeLivesThroughLongFramesAndJumps()
    {
        StageCape cape;
        CapeInput input = posed(Pose::Run, 0);
        cape.reset(input);
        // A frame half a second long, the view turned round in one go, a pose put on with no blend.
        cape.step(input, 0.5f);
        input.turn = 180;
        cape.step(input, 1.0f / 60);
        input = posed(Pose::Sit, 0);
        input.turn = 180;
        cape.step(input, 1.0f / 60);
        for (int frame = 0; frame < 240; frame++)
            cape.step(input, 1.0f / 240);
        for (const QVector3D& p : cape.points())
            QVERIFY(std::isfinite(p.x()) && std::isfinite(p.y()) && std::isfinite(p.z()));
        QVERIFY(throughSomething(cape.points(), input.rig, false).isEmpty());
        QVERIFY(std::abs(cape.angles().roll) < 10.01f);
    }

    void capeMeshIsWhole()
    {
        std::vector<Vertex> mesh;
        buildCape(StageCape::rest(standing()), mesh);
        QCOMPARE(int(mesh.size()), CapeVertices);
        QVERIFY(woundOutward(mesh));
        for (const Vertex& v : mesh) {
            QVERIFY2(std::abs(v.position[0]) <= 5.6f, qPrintable(QStringLiteral("%1 %2 %3").arg(v.position[0]).arg(v.position[1]).arg(v.position[2])));
            // Every vertex reads from inside the unwrapped cape on the sheet.
            QVERIFY(v.uv[0] >= 0 && v.uv[0] <= 22 && v.uv[1] >= 0 && v.uv[1] <= 17);
        }
    }

    void capeCost()
    {
        StageCape cape;
        cape.reset(posed(Pose::Run, 0));
        std::vector<Vertex> mesh;
        QElapsedTimer clock;
        clock.start();
        for (int frame = 0; frame < 2400; frame++) {
            CapeInput input = posed(Pose::Run, float(frame) / 240);
            input.turn = float(frame) * 0.5f;
            cape.step(input, 1.0f / 240);
            // The mesh is made once a picture, here as at 60 frames a second.
            if (frame % 4 == 0) {
                mesh.clear();
                buildCape(cape.points(), mesh);
            }
        }
        qInfo("cape: %.2f microseconds a step, mesh included", double(clock.nsecsElapsed()) / 1000.0 / 2400.0);

        // And where something is in the way on every step: sitting, the hem on the floor.
        cape.reset(posed(Pose::Sit, 0));
        clock.restart();
        for (int frame = 0; frame < 2400; frame++) {
            CapeInput input = posed(Pose::Sit, float(frame) / 240);
            input.turn = float(frame) * 0.5f;
            cape.step(input, 1.0f / 240);
        }
        qInfo("cape resting on the floor: %.2f microseconds a step", double(clock.nsecsElapsed()) / 1000.0 / 2400.0);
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
