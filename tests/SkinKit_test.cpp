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

// The longest thread of the sheet, across or down: cloth that keeps its length never has one much over the gap.
float longestThread(const Cloth& cloth)
{
    float most = 0;
    for (int r = 0; r < Cloth::Down; r++) {
        for (int c = 0; c < Cloth::Across; c++) {
            if (c + 1 < Cloth::Across)
                most = std::max(most, (cloth.point(r, c + 1) - cloth.point(r, c)).length());
            if (r + 1 < Cloth::Down)
                most = std::max(most, (cloth.point(r + 1, c) - cloth.point(r, c)).length());
        }
    }
    return most;
}

QString longestAt(const Cloth& cloth)
{
    QString out;
    for (int r = 0; r < Cloth::Down; r++) {
        for (int c = 0; c < Cloth::Across; c++) {
            if (c + 1 < Cloth::Across && (cloth.point(r, c + 1) - cloth.point(r, c)).length() > Cloth::Gap * 1.04f)
                out += QStringLiteral(" across r%1c%2 %3").arg(r).arg(c).arg((cloth.point(r, c + 1) - cloth.point(r, c)).length());
            if (r + 1 < Cloth::Down && (cloth.point(r + 1, c) - cloth.point(r, c)).length() > Cloth::Gap * 1.04f)
                out += QStringLiteral(" down r%1c%2 %3").arg(r).arg(c).arg((cloth.point(r + 1, c) - cloth.point(r, c)).length());
        }
    }
    return out;
}

// Every point of the cape behind the plane of the back and below the line of the shoulders, in the torso's frame:
// a cape that has gone over the head or round onto the chest breaks one or the other.
QString frontOrAbove(const Cloth& cloth, const Rig& rig)
{
    const QMatrix4x4 toTorso = rig.shoulders.inverted();
    for (int i = 0; i < Cloth::Points; i++) {
        const QVector3D q = toTorso.map(cloth.points()[i]);
        if (q.z() > -2.34f || q.y() > 0.02f)
            return QStringLiteral("point %1 at %2 %3 %4 in the torso's frame").arg(i).arg(q.x()).arg(q.y()).arg(q.z());
    }
    return QString();
}

// The middle of the hem, in the torso's frame.
QVector3D hemInTorso(const Cloth& cloth, const Rig& rig)
{
    return rig.shoulders.inverted().map((cloth.point(Cloth::Down - 1, 2) + cloth.point(Cloth::Down - 1, 3)) / 2);
}

// How far the cape swings out from hanging straight down the back, in degrees.
float swingOf(const Cloth& cloth, const Rig& rig)
{
    const QVector3D v = hemInTorso(cloth, rig) - QVector3D(0, 0, -2.36f);
    return qRadiansToDegrees(std::acos(std::clamp(-v.y() / std::max(v.length(), 0.001f), -1.0f, 1.0f)));
}

// The furthest any point of one cape is from the same point of another.
float apart(const Cloth& a, const Cloth& b)
{
    float most = 0;
    for (int i = 0; i < Cloth::Points; i++)
        most = std::max(most, (a.points()[i] - b.points()[i]).length());
    return most;
}
// No point of the cloth, and nothing halfway along a thread, is inside a body part's box with the outer
// layer round it, or under the floor.
bool outsideTheBody(const Cloth& cloth, const Rig& rig, bool slim, float slack = 0)
{
    // Each probe with whether it is within a thread of the seam.
    std::vector<std::pair<QVector3D, bool>> probes;
    probes.push_back({ cloth.point(0, 0), true });
    probes.push_back({ cloth.point(0, Cloth::Across - 1), true });
    for (int r = 1; r < Cloth::Down; r++) {
        for (int c = 0; c < Cloth::Across; c++) {
            probes.push_back({ cloth.point(r, c), r <= 1 });
            if (c + 1 < Cloth::Across)
                probes.push_back({ (cloth.point(r, c) + cloth.point(r, c + 1)) / 2, r <= 1 });
            // The top row is sewn on, and where it is sewn is the pose's business.
            if (r > 1)
                probes.push_back({ (cloth.point(r, c) + cloth.point(r - 1, c)) / 2, false });
        }
    }
    for (const auto& [p, seam] : probes) {
        if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z()) || p.y() < FloorY - 0.001f)
            return false;
        for (const Box& box : boxes()) {
            // The torso, the arms and the legs. The cape is sewn on under the back of the hat, and how far a hat reaches is the skin's business.
            if (!box.overlay || box.sheet != SkinSheet || !box.usedWith(slim) || box.part == Head)
                continue;
            const QVector3D q = rig.parts[box.part].inverted().map(p);
            // The block of an arm above its socket turns through the corner of the seam as the arm swings over; the
            // game's own shoulder does the same. Only the cloth right at the seam is let off it.
            if (seam && (box.part == RightArm || box.part == LeftArm) && q.y() > 0)
                continue;
            const float grow = box.inflate - slack;
            const QVector3D lo = box.min - QVector3D(grow, grow, grow);
            const QVector3D hi = box.max + QVector3D(grow, grow, grow);
            if (q.x() > lo.x() && q.x() < hi.x() && q.y() > lo.y() && q.y() < hi.y() && q.z() > lo.z() && q.z() < hi.z()) {
                qWarning("inside %s at %.2f %.2f %.2f", qPrintable(partKey(box.part)), q.x(), q.y(), q.z());
                return false;
            }
        }
    }
    return true;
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
        // Sewn on along the top of the back, the full width of the cape.
        // Sewn on along the top of the back, over the jacket, between the shoulder blades; the two corners hang free beside the seam.
        for (int c = 1; c + 1 < Cloth::Across; c++)
            QVERIFY((cloth.point(0, c) - QVector3D(-5.0f + 2.0f * float(c), 24, -2.36f)).length() < 0.001f);
        QVERIFY(std::abs(cloth.point(0, 0).y() - 24.0f) < 0.3f);
        QVERIFY(std::abs(cloth.point(0, Cloth::Across - 1).y() - 24.0f) < 0.3f);
        for (int r = 1; r < Cloth::Down; r++) {
            for (int c = 0; c < Cloth::Across; c++) {
                const QVector3D p = cloth.point(r, c);
                QVERIFY(p.y() < cloth.point(r - 1, c).y());
                // Behind the back and the legs, and close to them: it hangs, it is not held out.
                QVERIFY(p.z() < -2.2f);
                QVERIFY(p.z() > -4.5f);
            }
        }
        QVERIFY(longestThread(cloth) < Cloth::Gap * 1.015f);
        // Down to the backs of the knees and no further, the way the game hangs it.
        QVERIFY(std::abs(cloth.point(Cloth::Down - 1, 2).y() - 8.0f) < 1.0f);
        // Standing still: it says so at once and costs nothing.
        QVERIFY(cloth.asleep());
        QVERIFY(!cloth.step(standing(), 1.0f / 60));
    }

    void capeKeepsItsLength()
    {
        // Thrown about as hard as the stage ever throws it: a sprint, a fling of the mouse, a change of pose.
        Cloth cloth;
        Cloth::Input input = standing();
        cloth.reset(input);
        for (int frame = 0; frame < 240 * 6; frame++) {
            const float t = float(frame) / 240;
            RigInput rigged;
            // Into a run and later into a sit, each blended in as the view blends a change of pose.
            const Joints run = Joints::mix(evaluate(Pose::Stand, 0), evaluate(Pose::Run, t), std::min(1.0f, t / 0.4f));
            rigged.joints = Joints::mix(run, evaluate(Pose::Sit, t), std::clamp((t - 3.0f) / 0.4f, 0.0f, 1.0f));
            input.rig = buildRig(rigged);
            input.air = rigged.joints.capeLift;
            input.wind = 1;
            input.turn = t < 2 ? t * 900.0f : 1800.0f;
            cloth.step(input, 1.0f / 240);
            // An arm swung back through the edge of the cape can draw one thread out a little for a moment; the sheet
            // as a whole never gives, and no thread ever by more than a tenth.
            QVERIFY2(longestThread(cloth) < Cloth::Gap * 1.1f, qPrintable(QStringLiteral("frame %1: %2").arg(frame).arg(longestAt(cloth))));
            for (int c = 0; c < Cloth::Across; c++) {
                float length = 0;
                for (int r = 1; r < Cloth::Down; r++)
                    length += (cloth.point(r, c) - cloth.point(r - 1, c)).length();
                QVERIFY2(length < Cloth::Length * 1.03f, qPrintable(QStringLiteral("frame %1 column %2: %3").arg(frame).arg(c).arg(length)));
            }
        }
    }

    void capeStaysOutsideTheBodyInEveryPose()
    {
        for (const bool slim : { false, true }) {
            for (const QString& name : poseNames()) {
                const Pose pose = poseFromName(name);
                // Flying puts the elytra on, and a figure in its wings shows no cape.
                if (pose == Pose::Fly)
                    continue;
                // From whatever the figure was doing before, so the change of pose itself is part of it.
                Cloth cloth;
                Cloth::Input input = standing();
                RigInput rigged;
                rigged.slim = slim;
                rigged.joints = evaluate(Pose::Walk, 0.3f);
                input.rig = buildRig(rigged);
                cloth.reset(input);
                const Joints from = rigged.joints;
                for (int frame = 0; frame < 240 * 4; frame++) {
                    const float t = float(frame) / 240;
                    const float blend = std::min(1.0f, t / 0.4f);
                    rigged.joints = Joints::mix(from, evaluate(pose, t), blend * blend * (3 - 2 * blend));
                    input.rig = buildRig(rigged);
                    input.air = std::max(0.0f, rigged.joints.capeLift);
                    input.buoyancy = rigged.joints.buoyancy;
                    input.wind = 1;
                    // A drag of the mouse one way and back again, part of the way through.
                    input.turn = t < 1.5f ? 0.0f : t < 2.2f ? (t - 1.5f) * 400.0f : std::max(0.0f, 280.0f - (t - 2.2f) * 500.0f);
                    cloth.step(input, 1.0f / 240);
                    const QString where = QStringLiteral("%1 %2, frame %3").arg(name, slim ? "slim" : "classic").arg(frame);
                    QVERIFY2(outsideTheBody(cloth, input.rig, slim), qPrintable(where));
                }
            }
        }
    }

    void capeMovesTheSameAtAnyFrameRate()
    {
        // A second and a half of a run with a turn in it, drawn at 60 frames a second, at 144, at 240, and with frames running free.
        Cloth::Input input = standing();
        input.wind = 1;
        input.air = 40;
        input.turn = 35;
        std::array<QVector3D, Cloth::Points> ends[4];
        const int rates[4] = { 60, 144, 240, 2000 };
        for (int r = 0; r < 4; r++) {
            Cloth cloth;
            cloth.reset(standing());
            for (int frame = 0; frame < rates[r] * 3 / 2; frame++)
                cloth.step(input, 1.0f / float(rates[r]));
            ends[r] = cloth.points();
        }
        for (int r = 1; r < 4; r++) {
            for (int i = 0; i < Cloth::Points; i++)
                QVERIFY2((ends[r][i] - ends[0][i]).length() < 0.15f, qPrintable(QStringLiteral("at %1 frames a second").arg(rates[r])));
        }
        // And it did move: this is not four capes agreeing to hang still.
        Cloth still;
        still.reset(standing());
        QVERIFY((ends[0][Cloth::Points - 1] - still.points()[Cloth::Points - 1]).length() > 4.0f);
    }

    void capeStreamsInARunAndSwingsOnATurn()
    {
        Cloth still;
        still.reset(standing());
        const QVector3D hem = still.point(Cloth::Down - 1, 2);

        Cloth running;
        running.reset(standing());
        Cloth::Input run = standing();
        run.air = 45;
        run.wind = 1;
        for (int frame = 0; frame < 240 * 2; frame++)
            QVERIFY(running.step(run, 1.0f / 240));
        // Thrown back and up behind the runner.
        QVERIFY(running.point(Cloth::Down - 1, 2).z() < hem.z() - 6.0f);
        QVERIFY(running.point(Cloth::Down - 1, 2).y() > hem.y() + 3.0f);

        // Turned under the mouse, the hem is left behind to one side, and the two edges no longer hang alike.
        Cloth turned;
        turned.reset(standing());
        Cloth::Input turning = standing();
        float most = 0;
        for (int frame = 0; frame < 120; frame++) {
            turning.turn = float(frame) * 2.5f;
            turned.step(turning, 1.0f / 240);
            most = std::max(most, std::abs(turned.point(Cloth::Down - 1, 2).x() - hem.x()));
        }
        QVERIFY(most > 0.5f);
    }

    void capeGoesToSleepAndStaysStill()
    {
        Cloth cloth;
        cloth.reset(standing());
        Cloth::Input input = standing();
        input.air = 40;
        input.wind = 1;
        for (int frame = 0; frame < 240; frame++)
            cloth.step(input, 1.0f / 240);

        // The air goes still. It settles, and says so, within a few seconds.
        input.air = 0;
        input.wind = 0;
        int frames = 0;
        while (cloth.step(input, 1.0f / 240) && frames < 240 * 10)
            frames++;
        QVERIFY2(frames < 240 * 5, "the cape took more than five seconds to come to rest");
        QVERIFY(cloth.asleep());

        // Asleep, nothing about it changes, not by a hair, however long it is asked.
        const auto rest = cloth.points();
        for (int frame = 0; frame < 2000; frame++)
            QVERIFY(!cloth.step(input, 1.0f / 240));
        QVERIFY(cloth.points() == rest);

        // And it wakes for a turn.
        input.turn = 10;
        QVERIFY(cloth.step(input, 1.0f / 240));
    }

    void capeLivesThroughLongFramesAndJumps()
    {
        Cloth cloth;
        Cloth::Input input = standing();
        cloth.reset(input);
        // A frame half a second long, the view turned round in one go, a pose put on with no blend.
        input.air = 40;
        input.wind = 1;
        cloth.step(input, 0.5f);
        input.turn = 180;
        cloth.step(input, 1.0f / 60);
        RigInput rigged;
        rigged.joints = evaluate(Pose::Sit, 0);
        input.rig = buildRig(rigged);
        cloth.step(input, 1.0f / 60);
        for (int frame = 0; frame < 240; frame++)
            cloth.step(input, 1.0f / 240);
        for (const QVector3D& p : cloth.points())
            QVERIFY(std::isfinite(p.x()) && std::isfinite(p.y()) && std::isfinite(p.z()));
        QVERIFY(longestThread(cloth) < Cloth::Gap * 1.04f);
        QVERIFY(outsideTheBody(cloth, input.rig, false));
    }

    void capeRestsTheSameEveryTime()
    {
        // Reduced motion and the cards both show the resting drape. It is the same drape each time it is asked for.
        RigInput rigged;
        rigged.joints = evaluate(Pose::Crouch, 0);
        Cloth::Input input = standing();
        input.rig = buildRig(rigged);
        Cloth a;
        Cloth b;
        a.reset(input);
        b.reset(input);
        QVERIFY(a.points() == b.points());
        QVERIFY(outsideTheBody(a, input.rig, false));
        // Turned in the room, it is still the same drape on the figure.
        input.turn = 120;
        b.reset(input);
        for (int i = 0; i < Cloth::Points; i++)
            QVERIFY((a.points()[i] - b.points()[i]).length() < 0.001f);
    }

    void capeMeshIsWhole()
    {
        Cloth cloth;
        cloth.reset(standing());
        std::vector<Vertex> mesh;
        buildCape(cloth.points(), mesh);
        QCOMPARE(int(mesh.size()), CapeVertices);
        QVERIFY(woundOutward(mesh));
        for (const Vertex& v : mesh) {
            QVERIFY2(std::abs(v.position[0]) <= 5.6f, qPrintable(QStringLiteral("%1 %2 %3").arg(v.position[0]).arg(v.position[1]).arg(v.position[2])));
            // Every vertex reads from inside the unwrapped cape on the sheet.
            QVERIFY(v.uv[0] >= 0 && v.uv[0] <= 22 && v.uv[1] >= 0 && v.uv[1] <= 17);
        }
    }

    void capeStaysBehindTheBackThroughEveryChangeOfPose()
    {
        // Every pose into every other, classic and slim, blended as the view blends them and put on at once. On every
        // step the cape is behind the back and below the shoulders, and outside the body; once still, it hangs the way
        // the pose's own resting drape does, whichever pose it came from.
        const QStringList names = poseNames();
        float worstRest = 0;
        QString worstPair;
        for (const bool slim : { false, true }) {
            for (const bool blend : { true, false }) {
                for (const QString& fromName : names) {
                    for (const QString& toName : names) {
                        if (fromName == toName)
                            continue;
                        const Pose from = poseFromName(fromName);
                        const Pose to = poseFromName(toName);
                        const QString where = QStringLiteral("%1 to %2, %3, %4").arg(fromName, toName, slim ? "slim" : "classic", blend ? "blended" : "at once");
                        RigInput rigged;
                        rigged.slim = slim;
                        Cloth cloth;
                        Cloth::Input input = standing();
                        auto drive = [&](const Joints& joints, float wind) {
                            rigged.joints = joints;
                            input.rig = buildRig(rigged);
                            input.air = std::max(0.0f, joints.capeLift) * wind;
                            input.buoyancy = joints.buoyancy;
                            input.wind = wind;
                            cloth.step(input, 1.0f / 240);
                            return frontOrAbove(cloth, input.rig);
                        };
                        rigged.joints = evaluate(from, 0);
                        input.rig = buildRig(rigged);
                        cloth.reset(input);
                        for (int frame = 0; frame < 120; frame++) {
                            const QString wrong = drive(evaluate(from, float(frame) / 240), 1);
                            QVERIFY2(wrong.isEmpty(), qPrintable(where + QStringLiteral(" before: ") + wrong));
                        }
                        const Joints left = evaluate(from, 0.5f);
                        for (int frame = 0; frame < 240 * 2; frame++) {
                            const float t = float(frame) / 240;
                            const float b = blend ? std::min(1.0f, t / 0.4f) : 1.0f;
                            const QString wrong = drive(Joints::mix(left, evaluate(to, t), b * b * (3 - 2 * b)), 1);
                            QVERIFY2(wrong.isEmpty(), qPrintable(where + QStringLiteral(" frame %1: ").arg(frame) + wrong));
                            // A pose put on at once moves an arm through the cloth in no time at all. For the first few steps the
                            // cloth is let off the outer layer by a fifth of a texel while it is put back outside; after that, nothing.
                            const float slack = !blend && frame < 4 ? 0.2f : 0.0f;
                            QVERIFY2(outsideTheBody(cloth, input.rig, slim, slack), qPrintable(where + QStringLiteral(" frame %1").arg(frame)));
                        }
                        // The figure slows to a stop, as the view lets it after a while, and the cape settles.
                        const Joints still = evaluate(to, 2.0f);
                        int frames = 0;
                        do {
                            const QString wrong = drive(still, 0);
                            QVERIFY2(wrong.isEmpty(), qPrintable(where + QStringLiteral(" settling: ") + wrong));
                        } while (!cloth.asleep() && ++frames < 240 * 8);
                        QVERIFY2(cloth.asleep(), qPrintable(where + QStringLiteral(" never came to rest")));
                        Cloth rest;
                        rest.reset(input);
                        const float off = apart(cloth, rest);
                        if (off > worstRest) {
                            worstRest = off;
                            worstPair = where;
                        }
                        QVERIFY2(off < 1.0f, qPrintable(where + QStringLiteral(" settles %1 from its resting drape").arg(off)));
                    }
                }
            }
        }
        qInfo("furthest a settled cape was from its pose's resting drape: %.3f (%s)", double(worstRest), qPrintable(worstPair));
    }

    void capeTrailsATurnWithWeight()
    {
        // An ordinary drag of the mouse: 300 degrees a second for 0.4 of a second, then let go, the view coasting
        // to a stop as it does after a release. The cape stays within 35 degrees of the back, comes back once, and
        // is still in about a second.
        Cloth cloth;
        Cloth::Input input = standing();
        cloth.reset(input);
        float turn = 0;
        float spin = 300;
        float most = 0;
        float time = 0;
        float settledAt = -1;
        float lastBig = 0;
        float caughtUp = -1;
        for (int frame = 0; frame < 240 * 4; frame++) {
            time = float(frame) / 240;
            if (time > 0.4f)
                spin *= std::exp(-(1.0f / 240) / 0.42f);
            if (std::abs(spin) < 1.5f)
                spin = 0;
            turn += spin / 240;
            input.turn = turn;
            cloth.step(input, 1.0f / 240);
            const float swing = swingOf(cloth, input.rig);
            most = std::max(most, swing);
            if (swing > 5.0f)
                lastBig = time;
            // When the view has all but stopped and the cloth has felt all of the turn.
            if (caughtUp < 0 && std::abs(spin) < 20.0f && std::abs(cloth.turnFelt() - turn) < 1.0f)
                caughtUp = time;
            QVERIFY(frontOrAbove(cloth, input.rig).isEmpty());
        }
        settledAt = lastBig;
        qInfo("ordinary drag: swung %.1f degrees at most, within 5 degrees from %.2f s, the turn over at %.2f s", double(most), double(settledAt), double(caughtUp));
        QVERIFY2(most < 35.0f, qPrintable(QStringLiteral("swung %1 degrees").arg(most)));
        // Hanging again within about a second of the turn being over.
        QVERIFY(caughtUp > 0);
        QVERIFY2(settledAt < caughtUp + 1.0f, qPrintable(QStringLiteral("still swinging at %1 s, the turn over at %2 s").arg(settledAt).arg(caughtUp)));
    }

    void capeHemStaysDownInAHardFlick()
    {
        // The hardest the view turns: a flick at 1100 degrees a second, coasting down after, in every pose, also
        // while the pose is changing. The hem does not come up past the waist.
        for (const QString& name : poseNames()) {
            const Pose pose = poseFromName(name);
            float steady = -100;
            for (const bool changing : { false, true }) {
                RigInput rigged;
                Cloth cloth;
                Cloth::Input input = standing();
                rigged.joints = evaluate(changing ? Pose::Idle : pose, 0);
                input.rig = buildRig(rigged);
                cloth.reset(input);
                float spin = 1100;
                float turn = 0;
                float highest = -100;
                float before = -100;
                for (int frame = 0; frame < 240 * 3; frame++) {
                    const float t = float(frame) / 240;
                    const float b = changing ? std::min(1.0f, t / 0.4f) : 1.0f;
                    rigged.joints = Joints::mix(evaluate(Pose::Idle, t), evaluate(pose, t), b * b * (3 - 2 * b));
                    input.rig = buildRig(rigged);
                    input.air = std::max(0.0f, rigged.joints.capeLift);
                    input.buoyancy = rigged.joints.buoyancy;
                    input.wind = 1;
                    // A second in the pose first, so the hem's own height in it is known; then the flick.
                    if (t > 1.0f) {
                        if (t > 1.15f)
                            spin *= std::exp(-(1.0f / 240) / 0.42f);
                        turn += spin / 240;
                    }
                    input.turn = turn;
                    cloth.step(input, 1.0f / 240);
                    const float hem = hemInTorso(cloth, input.rig).y();
                    if (t > 0.6f && t <= 1.0f)
                        before = std::max(before, hem);
                    if (t > 1.0f)
                        highest = std::max(highest, hem);
                    QVERIFY2(frontOrAbove(cloth, input.rig).isEmpty(), qPrintable(name));
                }
                qInfo("%s%s: hem at most %.2f in the flick, %.2f before it (the waist is -12)", qPrintable(name), changing ? " while changing" : "",
                      double(highest), double(before));
                // A run and a swim already carry the hem up behind the figure; the flick may add no more than a texel and a half to that.
                if (!changing)
                    steady = before;
                QVERIFY2(highest <= std::max(-12.0f, steady + 1.5f), qPrintable(name + QStringLiteral(" hem rose to %1").arg(highest)));
            }
        }
    }

    void capeCost()
    {
        RigInput rigged;
        Cloth cloth;
        Cloth::Input input = standing();
        cloth.reset(input);
        std::vector<Vertex> mesh;
        QElapsedTimer clock;
        clock.start();
        for (int frame = 0; frame < 2400; frame++) {
            rigged.joints = evaluate(Pose::Run, float(frame) / 240);
            input.rig = buildRig(rigged);
            input.air = rigged.joints.capeLift;
            input.turn = float(frame) * 0.5f;
            input.wind = 1;
            cloth.step(input, 1.0f / 240);
            // The mesh is made once a picture, here as at 60 frames a second.
            if (frame % 4 == 0) {
                mesh.clear();
                buildCape(cloth.points(), mesh);
            }
        }
        qInfo("cape: %.1f microseconds a tick, mesh included", double(clock.nsecsElapsed()) / 1000.0 / 2400.0);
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
