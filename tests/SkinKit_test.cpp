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

#include <array>
#include <cmath>
#include <random>

#include "ui/shell/skin/SkinBrush.h"
#include "ui/shell/skin/SkinCape.h"
#include "ui/shell/skin/SkinDocument.h"
#include "wardrobe/CapeTray.h"
#include "wardrobe/SkinDrafts.h"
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
    input.slim = slim;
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

// Every point of the cape worth checking, on both faces, every half texel across and every quarter texel down, with
// the outside made the way the mesh makes it: each row as thick as the panel above it, the top row square to the back.
struct Sample {
    QVector3D at;
    int panel;
    int down;
    int across;
    int face;
    QString where() const { return QStringLiteral("panel %1, %2 down, %3 across, %4").arg(panel).arg(down).arg(across).arg(face ? "outside" : "inside"); }
};
std::vector<Sample> capeSamples(const CapePoints& points, const QVector3D& sewn)
{
    std::vector<Sample> out;
    std::array<QVector3D, CapeRows> away;
    away[0] = sewn;
    for (int r = 1; r < CapeRows; r++) {
        const QVector3D across = (points[(r - 1) * 2 + 1] - points[(r - 1) * 2]).normalized();
        away[r] = QVector3D::crossProduct(across, middleOf(points, r) - middleOf(points, r - 1)).normalized();
    }
    for (int r = 0; r + 1 < CapeRows; r++) {
        for (int t = 0; t <= 8; t++) {
            for (int u = 0; u <= 20; u++) {
                for (int face = 0; face < 2; face++) {
                    const QVector3D a = points[r * 2] + (points[r * 2 + 1] - points[r * 2]) * (float(u) / 20) + away[r] * float(face);
                    const QVector3D b = points[r * 2 + 2] + (points[r * 2 + 3] - points[r * 2 + 2]) * (float(u) / 20) + away[r + 1] * float(face);
                    out.push_back({ a + (b - a) * (float(t) / 8), r, t, u, face });
                }
            }
        }
    }
    return out;
}

// Empty when no part of the cape, either face, is under the floor, over the line of the shoulders, in front of the back
// where the torso is, or inside the head, an arm or a leg with whatever of the outer layer the skin has there.
QString throughSomething(const CapePoints& points, const CapeInput& input)
{
    const Rig& rig = input.rig;
    const QMatrix4x4 toBack = rig.shoulders.inverted();
    struct Solid {
        const Box* box;
        QMatrix4x4 to;
        float grow;
    };
    std::vector<Solid> parts;
    for (const Box& box : boxes()) {
        if (box.overlay || box.sheet != SkinSheet || !box.usedWith(input.slim))
            continue;
        if (box.part == Head)
            parts.push_back({ &box, rig.parts[Head].inverted(), -0.01f });
        else if (box.part == RightArm || box.part == LeftArm)
            parts.push_back({ &box, rig.parts[box.part].inverted(), input.fit.back > 0 ? 0.22f : 0.0f });
        else if (box.part == RightLeg || box.part == LeftLeg)
            parts.push_back({ &box, rig.parts[box.part].inverted(), input.fit.legs });
    }
    const float back = -(2.0f + input.fit.back);
    for (const Sample& sample : capeSamples(points, capeSewn(rig))) {
        const QVector3D& p = sample.at;
        auto at = [&] { return sample.where(); };
        if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z()))
            return at() + QStringLiteral(" is not a number");
        if (input.floor && p.y() < FloorY - 0.001f)
            return at() + QStringLiteral(" under the floor");
        const QVector3D q = toBack.map(p);
        if (q.y() > 0.01f)
            return at() + QStringLiteral(" over the shoulders, %1 %2 %3").arg(q.x()).arg(q.y()).arg(q.z());
        if (q.y() > -12.0f && q.z() > back + 0.001f)
            return at() + QStringLiteral(" in front of the back, %1 %2 %3").arg(q.x()).arg(q.y()).arg(q.z());
        for (const Solid& part : parts) {
            const QVector3D l = part.to.map(p);
            // A sliver thinner than this can fall between the places the cape is kept clear.
            const float g = part.grow - 0.01f;
            QVector3D lo = part.box->min - QVector3D(g, g, g);
            QVector3D hi = part.box->max + QVector3D(g, g, g);
            // A hat stands off the head all round but underneath, where its rim lies over the collar.
            if (part.box->part == Head) {
                lo -= QVector3D(input.fit.hat, 0, input.fit.hat);
                hi += QVector3D(input.fit.hat, input.fit.hat, input.fit.hat);
            }
            // An arm counts from where it turns down: the top of the shoulder above that is under the cape by design.
            if (part.box->part == RightArm || part.box->part == LeftArm)
                hi.setY(-0.01f);
            if (l.x() > lo.x() && l.x() < hi.x() && l.y() > lo.y() && l.y() < hi.y() && l.z() > lo.z() && l.z() < hi.z())
                return at() + QStringLiteral(" inside the %1 at %2 %3 %4").arg(partKey(part.box->part)).arg(l.x()).arg(l.y()).arg(l.z());
        }
    }
    return QString();
}

// The widest gap, in texels, between the inside of the cape and the surface of the back, anywhere along the torso.
// Negative would be a cape inside the back. Trousers that stand out further than the back carry the cape out over the
// waist, as a belt would: then it is measured down to the waist only, the top ten texels of the twelve.
float gapOnTheBack(const CapePoints& points, const CapeInput& input, float* least = nullptr)
{
    const QMatrix4x4 toBack = input.rig.shoulders.inverted();
    const float back = -(2.0f + input.fit.back);
    const float waist = input.fit.legs > input.fit.back ? -10.0f : -12.0f;
    float most = -1e9f;
    float low = 1e9f;
    for (int r = 0; r + 1 < CapeRows; r++) {
        for (int t = 0; t <= 8; t++) {
            for (int u = 0; u <= 10; u++) {
                const QVector3D a = points[r * 2] + (points[r * 2 + 1] - points[r * 2]) * (float(u) / 10);
                const QVector3D b = points[r * 2 + 2] + (points[r * 2 + 3] - points[r * 2 + 2]) * (float(u) / 10);
                const QVector3D q = toBack.map(a + (b - a) * (float(t) / 8));
                if (q.y() < waist)
                    continue;
                most = std::max(most, back - q.z());
                low = std::min(low, back - q.z());
            }
        }
    }
    if (least)
        *least = low;
    return most;
}

// The most two neighbouring panels point apart, in degrees.
float sharpestFold(const CapePoints& points)
{
    float most = 0;
    for (int r = 0; r + 2 < CapeRows; r++) {
        const QVector3D a = (middleOf(points, r + 1) - middleOf(points, r)).normalized();
        const QVector3D b = (middleOf(points, r + 2) - middleOf(points, r + 1)).normalized();
        most = std::max(most, qRadiansToDegrees(std::acos(std::clamp(QVector3D::dotProduct(a, b), -1.0f, 1.0f))));
    }
    return most;
}

// Empty when every row is ten texels long and square to the panel above it: the cape bends only along its length.
QString twistOf(const CapePoints& points)
{
    for (int r = 0; r < CapeRows; r++) {
        const QVector3D row = points[r * 2 + 1] - points[r * 2];
        if (std::abs(row.length() - 10.0f) > 0.001f)
            return QStringLiteral("row %1 is %2 long").arg(r).arg(row.length());
        if (r > 0) {
            const QVector3D along = (middleOf(points, r) - middleOf(points, r - 1)).normalized();
            if (std::abs(QVector3D::dotProduct(along, row.normalized())) > 0.001f)
                return QStringLiteral("row %1 is skewed").arg(r);
        }
    }
    return QString();
}

// A deterministic stand-in for the view: poses blended in over 0.4 s from wherever the limbs were, a pace that eases
// down to a stop and back, and turns that coast the way the view's do.
struct Driver {
    Pose pose = Pose::Idle;
    Joints from = evaluate(Pose::Idle, 0);
    float blend = 1;
    float time = 0;
    float rate = 1;
    float rateGoal = 1;
    float yaw = 0;
    float spin = 0;
    float held = 0;  // seconds the spin is kept up before it is let go
    bool slim = false;
    CapeFit fit;

    Joints joints() const
    {
        const Joints live = atPace(pose, time, rate);
        const float e = blend * blend * (3 - 2 * blend);
        return blend < 1 ? Joints::mix(from, live, e) : live;
    }
    void put(Pose next, bool once)
    {
        from = joints();
        pose = next;
        blend = once ? 1.0f : 0.0f;
    }
    void advance(float seconds)
    {
        blend = std::min(1.0f, blend + seconds / 0.4f);
        rate += std::clamp(rateGoal - rate, -seconds / 0.8f, seconds / 0.8f);
        time += seconds * rate * rate * (3 - 2 * rate);
        if (held > 0)
            held -= seconds;
        else
            spin *= std::exp(-seconds / 0.42f);
        if (std::abs(spin) < 1.5f)
            spin = 0;
        yaw += spin * seconds;
    }
    CapeInput input() const
    {
        const Joints j = joints();
        RigInput rigged;
        rigged.joints = j;
        rigged.slim = slim;
        CapeInput in;
        in.rig = buildRig(rigged);
        in.turn = yaw;
        in.speed = j.speed * rate;
        in.bob = j.bob;
        in.crouch = j.crouch;
        in.slim = slim;
        in.fit = fit;
        return in;
    }
};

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

    void capeFitReadsWhatIsPainted()
    {
        const QRgb ink = qRgba(200, 40, 40, 255);
        const CapeFit bare = capeFit(forDisplay(blankSkin()), false);
        QCOMPARE(bare.back, 0.0f);
        QCOMPARE(bare.legs, 0.0f);

        // One texel of jacket on the back is enough to lie on.
        QImage jacket = blankSkin();
        const QRect body = outerBox(Body, false).faceRect(Back);
        fill(jacket, QRect(body.left() + 3, body.top() + 5, 1, 1), ink);
        QCOMPARE(capeFit(forDisplay(jacket), false).back, 0.27f);
        QCOMPARE(capeFit(forDisplay(jacket), false).legs, 0.0f);
        // Unless the jacket is taken off.
        QCOMPARE(capeFit(forDisplay(jacket), false, false).back, 0.0f);

        // Sleeves meet the cape's edge, for whichever arms the skin has.
        QImage sleeves = blankSkin();
        fill(sleeves, outerBox(LeftArm, true).faceRect(Back), ink);
        QCOMPARE(capeFit(forDisplay(sleeves), true).back, 0.27f);
        QCOMPARE(capeFit(forDisplay(sleeves), true, true, false).back, 0.0f);

        // Trousers are what the hem hangs past.
        QImage trousers = blankSkin();
        fill(trousers, outerBox(RightLeg, false).faceRect(Back), ink);
        QCOMPARE(capeFit(forDisplay(trousers), false).legs, 0.25f);
        QCOMPARE(capeFit(forDisplay(trousers), false).back, 0.0f);
        QCOMPARE(capeFit(forDisplay(trousers), false, true, true, false).legs, 0.0f);
        // Paint on the front of the jacket is not under the cape.
        QImage front = blankSkin();
        fill(front, outerBox(Body, false).faceRect(Front), ink);
        QCOMPARE(capeFit(forDisplay(front), false).back, 0.0f);

        // A hat with anything on its back or underneath is over the collar when the head tips back; a brim on the
        // front is not, and neither is a hat taken off.
        QCOMPARE(bare.hat, 0.0f);
        QImage hat = blankSkin();
        fill(hat, outerBox(Head, false).faceRect(Back), ink);
        QCOMPARE(capeFit(forDisplay(hat), false).hat, 0.5f);
        QCOMPARE(capeFit(forDisplay(hat), false, true, true, true, false).hat, 0.0f);
        QImage brim = blankSkin();
        fill(brim, outerBox(Head, false).faceRect(Front), ink);
        QCOMPARE(capeFit(forDisplay(brim), false).hat, 0.0f);
    }

    void capeLiesOnTheBackAtRest()
    {
        // Standing, idling at any moment of its breath, looking round and waving, classic and slim, on a back with a
        // jacket, on a bare one, and on a bare back over trousers: the inside of the cape is never more than 0.15 of a
        // texel off the back anywhere along the torso (two pixels on the full stage), and never in it. Below the hips it
        // hangs just clear of the legs.
        const CapeFit fits[] = { { 0.27f, 0.25f }, { 0.0f, 0.0f }, { 0.0f, 0.25f } };
        float widest = 0;
        float hem = 0;
        for (const bool slim : { false, true }) {
            for (const CapeFit& fit : fits) {
                for (const Pose pose : { Pose::Stand, Pose::Idle, Pose::Wave, Pose::Look }) {
                    for (int i = 0; i < 40; i++) {
                        CapeInput in = posed(pose, float(i) * 0.73f, slim);
                        in.slim = slim;
                        in.fit = fit;
                        const CapePoints points = StageCape::rest(in);
                        const QString where = QStringLiteral("%1 at %2 s, %3, back %4 legs %5")
                                                  .arg(poseName(pose))
                                                  .arg(double(i) * 0.73)
                                                  .arg(slim ? "slim" : "classic")
                                                  .arg(double(fit.back))
                                                  .arg(double(fit.legs));
                        float least = 0;
                        const float gap = gapOnTheBack(points, in, &least);
                        // Looking round, the chest turns over hips that do not, and the hips stand out behind the cape.
                        if (pose != Pose::Look) {
                            widest = std::max(widest, gap);
                            QVERIFY2(gap <= 0.15f && least >= -0.001f, qPrintable(where + QStringLiteral(": %1 to %2 off the back").arg(least).arg(gap)));
                        }
                        const QString wrong = throughSomething(points, in);
                        QVERIFY2(wrong.isEmpty(), qPrintable(where + QStringLiteral(": ") + wrong));
                        if (pose != Pose::Stand)
                            continue;
                        // Standing square, the hem is a straight drop past the legs and no further off them than the trousers make it.
                        const float legsBack = -(2.0f + fit.legs);
                        for (int r = 6; r < CapeRows; r++) {
                            const float off = legsBack - middleOf(points, r).z();
                            hem = std::max(hem, off);
                            QVERIFY2(off >= 0 && off <= 0.35f, qPrintable(where + QStringLiteral(": row %1 %2 off the legs").arg(r).arg(off)));
                        }
                    }
                }
            }
        }
        qInfo("at rest the cape is at most %.3f texels off the back, and the hem %.3f off the legs", double(widest), double(hem));
    }

    void capeNeverGoesThroughAnything()
    {
        // A long run of everything the stage can do, the same every time: every pose that shows a cape put on blended
        // the way the view blends them and now and then all at once, ordinary drags, the hardest flick, the view put
        // round in one go, the pose's pace easing to a stop and back, long frames, at 30, 60, 144 and 240 frames a
        // second, classic and slim, over three kinds of skin. On every frame no point of either face of the cape is
        // inside the body, over the shoulders or under the floor. When it all stops, it goes to sleep in its resting shape.
        std::mt19937 random(20261207);
        auto pick = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(random); };
        auto chance = [&](float p) { return pick(0, 1) < p; };
        const Pose poses[] = { Pose::Stand, Pose::Idle, Pose::Walk, Pose::Run, Pose::Wave, Pose::Look, Pose::Crouch, Pose::Sit, Pose::Swim, Pose::Spread, Pose::Jump };
        const CapeFit fits[] = { { 0.27f, 0.25f }, { 0.0f, 0.0f }, { 0.0f, 0.25f } };
        const int rates[] = { 30, 60, 144, 240 };
        int checks = 0;
        float mostOut = 0;
        float mostSide = 0;
        for (int run = 0; run < 4; run++) {
            Driver view;
            view.slim = run % 2 == 1;
            view.fit = fits[run % 3];
            StageCape cape;
            cape.reset(view.input());
            float clock = 0;
            float next = 0;
            while (clock < 75.0f) {
                if (clock >= next) {
                    switch (int(random() % 6)) {
                        case 0:
                        case 1:
                            view.put(poses[random() % std::size(poses)], chance(0.1f));
                            break;
                        case 2:
                            view.spin = pick(-400, 400);
                            view.held = pick(0.1f, 0.6f);
                            break;
                        case 3:
                            view.spin = chance(0.5f) ? 1100.0f : -1100.0f;
                            view.held = 0.1f;
                            break;
                        case 4:
                            view.rateGoal = chance(0.5f) ? 0.0f : 1.0f;
                            break;
                        default:
                            view.yaw += pick(-720, 720);
                            break;
                    }
                    next = clock + pick(0.15f, 1.6f);
                }
                const float seconds = chance(0.004f) ? 0.5f : 1.0f / float(rates[run]);
                view.advance(seconds);
                clock += seconds;
                const CapeInput input = view.input();
                cape.step(input, seconds);
                for (const CapeLean& lean : cape.leans()) {
                    mostOut = std::max(mostOut, lean.out);
                    mostSide = std::max(mostSide, std::abs(lean.side));
                }
                const QString wrong = throughSomething(cape.points(), input);
                QVERIFY2(wrong.isEmpty(), qPrintable(QStringLiteral("run %1 at %2 s, %3: ").arg(run).arg(double(clock)).arg(poseName(view.pose)) + wrong));
                checks++;
            }
            // Everything stops: the pace eases out, the turn coasts down, and the cape comes to rest.
            view.rateGoal = 0;
            view.held = 0;
            for (int frame = 0; frame < 240 * 3; frame++) {
                view.advance(1.0f / 240);
                cape.step(view.input(), 1.0f / 240);
            }
            const CapeInput still = view.input();
            int frames = 0;
            while (cape.step(still, 1.0f / 240) && frames < 240 * 5)
                frames++;
            QVERIFY2(cape.asleep(), qPrintable(QStringLiteral("run %1 never came to rest").arg(run)));
            QVERIFY2(frames < 240 * 2, qPrintable(QStringLiteral("run %1 took %2 steps to rest").arg(run).arg(frames)));
            QVERIFY(cape.points() == StageCape::rest(still));
        }
        qInfo("%d frames checked; the most any panel leaned out was %.1f degrees and to the side %.1f", checks, double(mostOut), double(mostSide));
    }

    void capeHeadPushesTheCollarDown()
    {
        // Standing and looking ahead, the top of the cape is right at the shoulders. Looking up, or swimming with the
        // head raised, the back of the head comes down over the collar and the cape gives way down the back.
        StageCape cape;
        cape.reset(standing());
        QCOMPARE(cape.slide(), 0.0f);

        RigInput up;
        up.lookPitch = -13;
        CapeInput lookingUp = standing();
        lookingUp.rig = buildRig(up);
        cape.reset(lookingUp);
        qInfo("looking up the collar gives way by %.2f texels", double(cape.slide()));
        QVERIFY(cape.slide() > 0.3f && cape.slide() < 1.5f);
        QVERIFY2(throughSomething(cape.points(), lookingUp).isEmpty(), qPrintable(throughSomething(cape.points(), lookingUp)));

        const CapeInput swimming = posed(Pose::Swim, 0.3f);
        cape.reset(swimming);
        qInfo("swimming the collar gives way by %.2f texels", double(cape.slide()));
        QVERIFY(cape.slide() > 2.0f);
        QVERIFY2(throughSomething(cape.points(), swimming).isEmpty(), qPrintable(throughSomething(cape.points(), swimming)));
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

        // Standing, it starts right on the top of the back, over the jacket, and hangs straight down sixteen texels.
        const CapePoints hanging = StageCape::rest(standing());
        QVERIFY((hanging[0] - QVector3D(-5, 24, -2.31f)).length() < 0.001f);
        QVERIFY((hanging[1] - QVector3D(5, 24, -2.31f)).length() < 0.001f);
        QVERIFY((hanging[CapeRows * 2 - 1] - QVector3D(5, 8, -2.31f)).length() < 0.001f);

        // And it wakes for a turn, a layer taken off, and a pose that moves only the legs.
        input.turn = 122;
        QVERIFY(cape.step(input, 1.0f / 240));
        for (int frame = 0; frame < 240 * 5 && cape.step(input, 1.0f / 240); frame++) {
        }
        input.fit.back = 0;
        QVERIFY(cape.step(input, 1.0f / 240));
        for (int frame = 0; frame < 240 * 5 && cape.step(input, 1.0f / 240); frame++) {
        }
        QVERIFY(cape.points() == StageCape::rest(input));
    }

    void aPoseThatStopsStandsOnBothFeet()
    {
        // The stage slows a moving pose to a stop when nobody touches it. Frozen where its clock ran out, a walk could
        // stop with an arm swung back and the cape propped on it, and a jump in mid air. Stopped, the ones that go
        // somewhere stand on both feet with the arms hanging, whatever moment they were at, and the cape lies on the
        // back as it does standing.
        float frozenWorst = 0;
        float stoppedWorst = 0;
        for (const Pose pose : { Pose::Walk, Pose::Run, Pose::Jump }) {
            for (const bool slim : { false, true }) {
                for (int i = 0; i < 60; i++) {
                    const float t = float(i) * 0.025f;
                    const Joints stopped = atPace(pose, t, 0);
                    const QString where = QStringLiteral("%1 at %2 s, %3").arg(poseName(pose)).arg(double(t)).arg(slim ? "slim" : "classic");
                    QVERIFY2(stopped.rise == 0 && stopped.lean == 0 && stopped.drop == 0, qPrintable(where + QStringLiteral(" is off the ground")));
                    QVERIFY2(stopped.rightLeg.x() == 0 && stopped.leftLeg.x() == 0, qPrintable(where + QStringLiteral(" stopped mid-stride")));
                    QVERIFY2(stopped.rightArm.x() == 0 && stopped.leftArm.x() == 0, qPrintable(where + QStringLiteral(" does not hang its arms straight")));
                    CapeInput in = fromJoints(stopped, 0, slim);
                    float least = 0;
                    const float gap = gapOnTheBack(StageCape::rest(in), in, &least);
                    stoppedWorst = std::max(stoppedWorst, gap);
                    QVERIFY2(gap <= 0.15f && least >= -0.001f, qPrintable(where + QStringLiteral(": the cape is %1 off the back").arg(gap)));
                    QVERIFY2(throughSomething(StageCape::rest(in), in).isEmpty(), qPrintable(where));
                    const CapeInput frozen = fromJoints(evaluate(pose, t), 0, slim);
                    frozenWorst = std::max(frozenWorst, gapOnTheBack(StageCape::rest(frozen), frozen));
                }
                // At full pace it is the pose itself, and halfway it is on its way down.
                QVERIFY(atPace(pose, 0.4f, 1).rightLeg == evaluate(pose, 0.4f).rightLeg);
            }
        }
        // Standing about, the arms drift together: side on, a far hand swung behind the near one showed as a
        // sliver between the near arm and the cape.
        for (int i = 0; i < 40; i++) {
            const Joints idle = evaluate(Pose::Idle, float(i) * 0.37f);
            QCOMPARE(idle.rightArm.x(), idle.leftArm.x());
            QVERIFY(idle.rightArm.x() <= 0.0001f && idle.rightArm.x() >= -1.6001f);
        }
        // Poses that stay where they are hold whatever moment they stopped at.
        QVERIFY(atPace(Pose::Wave, 0.7f, 0).rightArm == evaluate(Pose::Wave, 0.7f).rightArm);
        qInfo("stopped the cape is at most %.3f texels off the back; frozen mid-move it stood %.2f off", double(stoppedWorst), double(frozenWorst));

        // As the stage plays it: a walk, left alone until the pace has eased out, ends standing and the cape asleep on the back.
        Driver view;
        view.put(Pose::Walk, true);
        StageCape cape;
        cape.reset(view.input());
        for (int frame = 0; frame < 240 * 2; frame++) {
            view.advance(1.0f / 240);
            cape.step(view.input(), 1.0f / 240);
        }
        view.rateGoal = 0;
        int frames = 0;
        while ((cape.step(view.input(), 1.0f / 240) || view.rate > 0) && frames < 240 * 6) {
            view.advance(1.0f / 240);
            frames++;
        }
        QVERIFY(cape.asleep());
        QCOMPARE(view.joints().rise, 0.0f);
        QVERIFY(gapOnTheBack(cape.points(), view.input()) <= 0.15f);
        qInfo("a walk left alone stands still with its cape asleep after %.2f s", double(frames) / 240);
    }

    void capeKeepsClearOfTheHat()
    {
        // Looking up or swimming the back of the head comes down over the collar, and a hat stands half a texel further
        // out than the head on every side but the bottom. The cape gives way for the hat as well.
        for (const float hat : { 0.0f, 0.5f }) {
            RigInput up;
            up.lookPitch = -13;
            up.lookYaw = 30;
            CapeInput lookingUp = standing();
            lookingUp.rig = buildRig(up);
            lookingUp.fit.hat = hat;
            StageCape cape;
            cape.reset(lookingUp);
            QVERIFY2(throughSomething(cape.points(), lookingUp).isEmpty(), qPrintable(throughSomething(cape.points(), lookingUp)));
            CapeInput swimming = posed(Pose::Swim, 0.3f);
            swimming.fit.hat = hat;
            cape.reset(swimming);
            QVERIFY2(throughSomething(cape.points(), swimming).isEmpty(), qPrintable(throughSomething(cape.points(), swimming)));
        }
        // Standing and looking ahead the hat changes nothing: the cape is sewn right at the shoulders.
        CapeInput bare = standing();
        bare.fit.hat = 0;
        QVERIFY(StageCape::rest(bare) == StageCape::rest(standing()));
    }

    void capeMovesTheSameAtAnyFrameRate()
    {
        // A second and a half of a walk into a run with a drag in it. The view works its motion out in steps of its own
        // and hands the cape each one, so drawn at 30, 60, 144 or 240 frames a second the cape sees the same thing and
        // ends in the same place. Handed only what each frame shows, the legs jump between frames, and the cape still
        // ends within a texel.
        auto input = [](float t) {
            CapeInput in = blended(Pose::Walk, Pose::Run, t, 1.0f, false);
            in.turn = t < 0.5f ? 0.0f : std::min(1.0f, t - 0.5f) * 240.0f;
            return in;
        };
        const int rates[] = { 240, 144, 60, 30 };
        CapePoints viewEnds[4];
        CapePoints frameEnds[4];
        for (int r = 0; r < 4; r++) {
            StageCape byView;
            StageCape byFrame;
            byView.reset(input(0));
            byFrame.reset(input(0));
            const int frames = rates[r] * 3 / 2;
            int ticks = 0;
            float owed = 0;
            for (int frame = 1; frame <= frames; frame++) {
                owed += 1.0f / float(rates[r]);
                while (owed >= StageCape::Tick - 1e-6f) {
                    owed -= StageCape::Tick;
                    ticks++;
                    byView.step(input(float(ticks) * StageCape::Tick), StageCape::Tick);
                }
                byFrame.step(input(float(frame) / float(rates[r])), 1.0f / float(rates[r]));
            }
            viewEnds[r] = byView.points();
            frameEnds[r] = byFrame.points();
        }
        float view = 0;
        float frame = 0;
        for (int r = 1; r < 4; r++) {
            for (size_t i = 0; i < viewEnds[0].size(); i++) {
                view = std::max(view, (viewEnds[r][i] - viewEnds[0][i]).length());
                frame = std::max(frame, (frameEnds[r][i] - frameEnds[0][i]).length());
            }
        }
        qInfo("30, 60, 144 and 240 frames a second end at most %.4f texels apart as the view drives it, %.3f handed frames", double(view), double(frame));
        QVERIFY(view < 0.02f);
        QVERIFY(frame < 1.0f);
    }

    void capeLiftsWithMotionAndSettlesWithWeight()
    {
        // Walking lifts it off the back, sprinting more, and the hem goes further out than the top: it curves.
        auto held = [](Pose pose, float& top, float& hem) {
            StageCape cape;
            cape.reset(posed(pose, 0));
            top = hem = 0;
            int n = 0;
            for (int frame = 0; frame < 240 * 5; frame++) {
                cape.step(posed(pose, float(frame) / 240), 1.0f / 240);
                if (frame < 240 * 3)
                    continue;
                top += cape.leans()[0].out;
                hem += cape.leans()[CapePanels - 1].out;
                n++;
            }
            top /= float(n);
            hem /= float(n);
        };
        float walkTop = 0, walkHem = 0, runTop = 0, runHem = 0;
        held(Pose::Walk, walkTop, walkHem);
        held(Pose::Run, runTop, runHem);
        qInfo("walking the cape leans out %.1f at the top and %.1f at the hem; running %.1f and %.1f", double(walkTop), double(walkHem), double(runTop),
              double(runHem));
        QVERIFY(walkHem > 15.0f && walkHem < 32.0f);
        QVERIFY(runHem > walkHem + 4.0f && runHem < 45.0f);
        QVERIFY(walkTop < walkHem && runTop < runHem);

        // Standing still and turned under the mouse: an ordinary drag and the hardest flick, each let go and coasting
        // down as the view coasts. It flares and trails the turn, never past 50 degrees out or 25 to the side, and is
        // asleep again within two and a half seconds of the view coming to a stop.
        struct Turn {
            const char* name;
            float spin;
            float held;
        };
        for (const Turn& turn : { Turn{ "an ordinary drag", 300, 0.4f }, Turn{ "the hardest flick", 1100, 0.1f } }) {
            for (const Pose pose : { Pose::Stand, Pose::Walk, Pose::Crouch, Pose::Sit }) {
                Driver view;
                view.put(pose, true);
                view.rateGoal = view.rate = 0;
                view.spin = turn.spin;
                view.held = turn.held;
                StageCape cape;
                cape.reset(view.input());
                float out = 0;
                float side = 0;
                float stopped = -1;
                float asleep = -1;
                for (int frame = 0; frame < 240 * 6; frame++) {
                    view.advance(1.0f / 240);
                    cape.step(view.input(), 1.0f / 240);
                    // Sitting, the hem lies on the floor behind: how far it flares is read above that.
                    for (int k = 0; k < CapePanels; k++) {
                        if (k < CapePanels - 2)
                            out = std::max(out, cape.leans()[k].out);
                        side = std::max(side, std::abs(cape.leans()[k].side));
                    }
                    const float t = float(frame) / 240;
                    if (stopped < 0 && view.spin == 0)
                        stopped = t;
                    if (stopped >= 0 && asleep < 0 && cape.asleep())
                        asleep = t;
                }
                qInfo("%s, %s: out to %.1f, to the side %.1f, asleep %.2f s after the view stopped", turn.name, qPrintable(poseName(pose)), double(out),
                      double(side), double(asleep - stopped));
                QVERIFY(out <= 50.0f && side <= 25.0f);
                if (pose == Pose::Stand)
                    QVERIFY(side > (turn.spin > 500 ? 4.0f : 1.0f));
                QVERIFY(asleep >= 0 && asleep - stopped <= 2.5f);
            }
        }

        // A hop: the cape floats out on the way down and lies back on the back between hops.
        StageCape cape;
        cape.reset(posed(Pose::Jump, 0));
        float floated = 0;
        float landed = 90;
        for (int frame = 0; frame < 240 * 6; frame++) {
            const float t = float(frame) / 240;
            cape.step(posed(Pose::Jump, t), 1.0f / 240);
            floated = std::max(floated, cape.leans()[CapePanels - 1].out);
            if (std::fmod(t, 1.5f) > 1.45f)
                landed = std::min(landed, cape.leans()[CapePanels - 1].out);
        }
        qInfo("hopping the hem floats out to %.1f and is back to %.1f before the next hop", double(floated), double(landed));
        QVERIFY(floated > 8.0f && floated < 45.0f);
        QVERIFY(landed < 3.0f);
    }

    void capeBendsOnlyAlongItsLength()
    {
        // In every pose, turning, on every step: each row ten texels and square to the panel above it, so the cape never
        // folds or twists across. Where nothing holds it, no two neighbouring panels fold more than 20 degrees apart:
        // a soft curve, never a hinge.
        float most = 0;
        for (const QString& name : poseNames()) {
            const Pose pose = poseFromName(name);
            if (pose == Pose::Fly)
                continue;
            const bool free = pose == Pose::Stand || pose == Pose::Idle || pose == Pose::Walk || pose == Pose::Run || pose == Pose::Wave;
            Driver view;
            view.put(pose, false);
            view.spin = 200;
            view.held = 1.0f;
            StageCape cape;
            cape.reset(view.input());
            for (int frame = 0; frame < 240 * 3; frame++) {
                view.advance(1.0f / 240);
                cape.step(view.input(), 1.0f / 240);
                const QString twisted = twistOf(cape.points());
                QVERIFY2(twisted.isEmpty(), qPrintable(name + QStringLiteral(" frame %1: ").arg(frame) + twisted));
                if (free && frame > 120) {
                    const float fold = sharpestFold(cape.points());
                    most = std::max(most, fold);
                    QVERIFY2(fold <= 20.0f, qPrintable(name + QStringLiteral(" frame %1 folds %2").arg(frame).arg(fold)));
                }
            }
        }
        qInfo("the sharpest fold where nothing held it: %.1f degrees", double(most));
        QVERIFY(most > 2.0f);
    }

    void capeLivesThroughLongFramesAndWildInput()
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
        QVERIFY(throughSomething(cape.points(), input).isEmpty());

        // Turned by a hundred thousand degrees between two frames, a speed no pose has, a frame of ten seconds.
        input.turn = 100000;
        cape.step(input, 1.0f / 60);
        input.speed = 1000;
        cape.step(input, 10.0f);
        for (int frame = 0; frame < 240; frame++)
            cape.step(input, 1.0f / 240);
        QVERIFY2(throughSomething(cape.points(), input).isEmpty(), qPrintable(throughSomething(cape.points(), input)));
        for (const CapeLean& lean : cape.leans())
            QVERIFY(std::isfinite(lean.out) && std::isfinite(lean.side) && lean.out < 90.0f);

        // And back to standing still, it comes to rest as if none of that happened.
        input = standing();
        int frames = 0;
        while (cape.step(input, 1.0f / 240) && frames < 240 * 5)
            frames++;
        QVERIFY(cape.asleep());
        QVERIFY(cape.points() == StageCape::rest(input));
    }

    void capeMeshIsWhole()
    {
        std::vector<Vertex> mesh;
        buildCape(StageCape::rest(standing()), mesh, capeSewn(standing().rig));
        QCOMPARE(int(mesh.size()), CapeVertices);
        QVERIFY(woundOutward(mesh));
        for (const Vertex& v : mesh) {
            QVERIFY2(std::abs(v.position[0]) <= 5.01f, qPrintable(QStringLiteral("%1 %2 %3").arg(v.position[0]).arg(v.position[1]).arg(v.position[2])));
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
        const double running = double(clock.nsecsElapsed()) / 1000.0 / 2400.0;

        // And lying on something on every step: crouched, along the back.
        cape.reset(posed(Pose::Crouch, 0));
        clock.restart();
        for (int frame = 0; frame < 2400; frame++) {
            CapeInput input = posed(Pose::Crouch, float(frame) / 240);
            input.turn = float(frame) * 0.5f;
            cape.step(input, 1.0f / 240);
        }
        const double lying = double(clock.nsecsElapsed()) / 1000.0 / 2400.0;
        qInfo("cape: %.1f microseconds a step running, mesh included; %.1f lying along a crouched back", running, lying);
#ifdef QT_NO_DEBUG
        // Four steps go into a frame at 60 a second. A tenth of a millisecond a step leaves the frame its time.
        QVERIFY2(running < 100.0 && lying < 100.0, qPrintable(QStringLiteral("%1 and %2 microseconds").arg(running).arg(lying)));
#else
        // An unoptimized build is several times slower than what people run, so the budget is not its to meet:
        // the Release builds check it.
        QSKIP("the cape's time budget is checked in optimized builds");
#endif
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

    // Legs beside each other, never through each other or the floor, and hands on them, not in them.
    void sittingKeepsEveryLimbToItself()
    {
        const auto deepest = [](const Rig& rig, Part one, const QVector3D& low, const QVector3D& high, Part other) {
            const QMatrix4x4 to = rig.parts[other].inverted() * rig.parts[one];
            float in = -100;
            for (int i = 0; i < 9 * 9 * 9; i++) {
                const QVector3D at(float(i % 9) / 8, float(i / 9 % 9) / 8, float(i / 81) / 8);
                const QVector3D p = to.map(low + (high - low) * at);
                in = std::max(in, std::min({ p.x() + 2, 2 - p.x(), p.y() + 12, -p.y(), p.z() + 2, 2 - p.z() }));
            }
            return in;
        };
        const QVector3D legLow(-2, -12, -2);
        const QVector3D legHigh(2, 0, 2);
        for (const bool slim : { false, true }) {
            for (int step = 0; step < 60; step++) {
                RigInput in;
                in.joints = evaluate(Pose::Sit, float(step) * 0.23f);
                in.slim = slim;
                const Rig rig = buildRig(in);
                QVERIFY(deepest(rig, RightLeg, legLow, legHigh, LeftLeg) <= 0.01f);
                const QVector3D rightLow(slim ? -2.0f : -3.0f, -10, -2);
                const QVector3D leftHigh(slim ? 2.0f : 3.0f, 2, 2);
                // On the leg and not over it: the lowest corner of each hand is where the top of the leg is.
                const float top = rig.parts[RightLeg].map(QVector3D(0, -6, 2)).y();
                float right = 100;
                float left = 100;
                for (const float x : { -1.0f, 1.0f })
                    for (const float z : { -2.0f, 2.0f }) {
                        right = std::min(right, rig.parts[RightArm].map(QVector3D(x < 0 ? rightLow.x() : 1, -10, z)).y());
                        left = std::min(left, rig.parts[LeftArm].map(QVector3D(x < 0 ? -1 : leftHigh.x(), -10, z)).y());
                    }
                QVERIFY(std::abs(right - top) <= 0.1f && std::abs(left - top) <= 0.1f);
                for (const Part leg : { RightLeg, LeftLeg }) {
                    QVERIFY(deepest(rig, RightArm, rightLow, { 1, 2, 2 }, leg) <= 0.1f);
                    QVERIFY(deepest(rig, LeftArm, { -1, -10, -2 }, leftHigh, leg) <= 0.1f);
                }
                // The feet point apart.
                QVERIFY(rig.parts[RightLeg].map(QVector3D(0, -12, 0)).x() < -3 && rig.parts[LeftLeg].map(QVector3D(0, -12, 0)).x() > 3);
            }
        }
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

    void aCopyLeavesTheEditsUnsavedUntilItIsInPlace()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        SkinDocument doc;
        doc.paint(10, 10, QColor(255, 0, 0), 1);
        QVERIFY(doc.modified());

        // The picture is written next to the skin first; until it replaces the skin the edits are not saved.
        const QString temp = dir.filePath(QStringLiteral("skin.png.saving"));
        QVERIFY(doc.saveCopy(QUrl::fromLocalFile(temp)));
        QVERIFY(QFile::exists(temp));
        QVERIFY(doc.modified());

        QSignalSpy modified(&doc, &SkinDocument::modifiedChanged);
        doc.markSaved();
        QVERIFY(!doc.modified());
        QCOMPARE(modified.count(), 1);
    }

    void undoingEveryChangeTakesTheArmsBackToo()
    {
        QTemporaryDir dir;
        const QUrl file = QUrl::fromLocalFile(dir.filePath("skin.png"));
        SkinDocument doc;
        doc.paint(10, 10, QColor(255, 0, 0), 1);
        QVERIFY(doc.save(file));
        QVERIFY(!doc.modified());
        const QImage saved = doc.image();

        doc.convertArms(true);
        doc.paint(12, 10, QColor(0, 0, 255), 1);
        QVERIFY(doc.modified());
        doc.revert();
        QVERIFY(!doc.modified());
        QVERIFY(!doc.slim());
        QCOMPARE(doc.image(), saved);
        // It is one step, so it can be taken back.
        doc.undo();
        QVERIFY(doc.slim());
        QCOMPARE(doc.pixel(12, 10), QColor(0, 0, 255));
    }

    void savingOverASkinLeavesNothingBesideIt()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("skin.png");
        SkinDocument doc;
        doc.paint(10, 10, QColor(255, 0, 0), 1);
        QVERIFY(doc.save(QUrl::fromLocalFile(path)));
        doc.paint(10, 10, QColor(0, 255, 0), 1);
        QVERIFY(doc.save(QUrl::fromLocalFile(path)));
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files), QStringList({ "skin.png" }));
        QCOMPARE(SkinKit::read(path).pixelColor(10, 10), QColor(0, 255, 0));
        // A place that cannot be written to is an error, and the drawing stays unsaved.
        doc.paint(10, 10, QColor(0, 0, 255), 1);
        QVERIFY(!doc.save(QUrl::fromLocalFile(path + "/skin.png")));
        QVERIFY(!doc.error().isEmpty());
        QVERIFY(doc.modified());
    }

    // ---- what the wardrobe remembers, and what it finds elsewhere

    void anUnsavedDrawingSurvivesARestart()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("edits.json");
        SkinDocument doc;
        doc.paint(10, 10, QColor(255, 0, 0, 128), 1);
        doc.setSlim(true);
        {
            Wardrobe::SkinDrafts drafts(path);
            QVERIFY(drafts.skins().isEmpty());
            drafts.keep("Fox", doc.image(), doc.slim());
            drafts.keep("Knight", doc.image(), false);
            drafts.skinRenamed("Fox", "Red fox");
        }
        {
            Wardrobe::SkinDrafts drafts(path);
            QCOMPARE(drafts.skins().size(), 2);
            QVERIFY(drafts.draft("Fox").isEmpty());
            const auto fox = drafts.draft("Red fox");
            QVERIFY(fox.slim);
            QCOMPARE(fox.picture, doc.image());

            // Put back into a document it is a change like any other, on top of the saved skin.
            SkinDocument again;
            again.become(fox.picture, fox.slim);
            QVERIFY(again.modified());
            QVERIFY(again.slim());
            again.undo();
            QVERIFY(!again.modified());

            // Saved or thrown away, it is not offered again.
            const auto knight = drafts.take("Knight");
            QVERIFY(!knight.isEmpty());
            drafts.take("Red fox");
        }
        QVERIFY(!QFile::exists(path));
        QVERIFY(Wardrobe::SkinDrafts(path).skins().isEmpty());
    }

    void aDrawingIsWrittenWhileItIsBeingMade()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("edits.json");
        SkinDocument doc;
        Wardrobe::SkinDrafts drafts(path);
        connect(&doc, &SkinDocument::changed, &drafts, [&] { drafts.keep("Fox", doc.image(), doc.slim()); });
        doc.paint(10, 10, QColor(255, 0, 0), 1);
        // Nobody saves and nobody closes anything.
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(path), 15000);
        Wardrobe::SkinDrafts other(path);
        QCOMPARE(other.draft("Fox").picture, doc.image());
    }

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
        // A Mac's Minecraft folder has no dot in front.
        QTemporaryDir mac;
        QVERIFY(QDir(mac.path()).mkpath("minecraft"));
        QVERIFY(QFile::copy(roaming.filePath(".minecraft/launcher_custom_skins.json"), mac.filePath("minecraft/launcher_custom_skins.json")));
        QVERIFY(!Wardrobe::findLauncherSkins(mac.path()).isEmpty());
    }

    void plainWingsArePainted()
    {
        const QImage wings = plainWings(QColor(120, 120, 140));
        QCOMPARE(wings.size(), QSize(64, 32));
        QCOMPARE(qAlpha(wings.pixel(30, 10)), 255);
        // Both faces are one wing: pale along the edge they share, and cut in steps at the tip.
        for (int y = 2; y < 22; y++) {
            for (int u = 0; u < 10; u++)
                QCOMPARE(wings.pixel(33 - u, y), wings.pixel(36 + u, y));
        }
        QVERIFY(qGray(wings.pixel(36, 10)) > qGray(wings.pixel(44, 10)));
        QCOMPARE(qAlpha(wings.pixel(36, 21)), 255);
        QCOMPARE(qAlpha(wings.pixel(45, 21)), 0);
        // The cape's own corner of the sheet stays empty.
        QCOMPARE(qAlpha(wings.pixel(5, 5)), 0);
    }
};

QTEST_GUILESS_MAIN(SkinKitTest)

#include "SkinKit_test.moc"
