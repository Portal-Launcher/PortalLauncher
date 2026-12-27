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

#include "SkinBrush.h"
#include "SkinCape.h"
#include "SkinDocument.h"
#include "SkinFrame.h"
#include "SkinPose.h"
#include "SkinShell.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QQuickRhiItem>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

#include <vector>

class SkinRenderer;
class SkinTicker;

// The 3D player figure. Shows a skin from a file, a URL or a document being
// edited, poses and animates it, and lets the pointer turn it around.
// It draws only while something is moving, and its ambient motion settles to
// a stop when nobody has touched it for a while.
class SkinView : public QQuickRhiItem {
    Q_OBJECT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(SkinDocument* document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(QUrl capeSource READ capeSource WRITE setCapeSource NOTIFY capeSourceChanged)
    // With a brush, a press on the figure paints instead of turning it, and the brush is told what the pointer is over.
    Q_PROPERTY(SkinBrush* brush READ brush WRITE setBrush NOTIFY brushChanged)
    Q_PROPERTY(bool slim READ slim WRITE setSlim NOTIFY slimChanged)
    Q_PROPERTY(QString pose READ pose WRITE setPose NOTIFY poseChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
    Q_PROPERTY(int restAfter READ restAfter WRITE setRestAfter NOTIFY restAfterChanged)
    Q_PROPERTY(bool resting READ resting NOTIFY restingChanged)
    // Somebody is looking: the pointer is over the figure. Its motion does not settle while this holds.
    Q_PROPERTY(bool attended READ attended WRITE setAttended NOTIFY attendedChanged)
    Q_PROPERTY(QStringList poses READ poses CONSTANT)

    Q_PROPERTY(qreal yaw READ yaw WRITE setYaw NOTIFY orbitChanged)
    Q_PROPERTY(qreal pitch READ pitch WRITE setPitch NOTIFY orbitChanged)
    Q_PROPERTY(qreal zoom READ zoom WRITE setZoom NOTIFY orbitChanged)
    Q_PROPERTY(qreal homeYaw MEMBER m_homeYaw NOTIFY homeChanged)
    Q_PROPERTY(qreal homePitch MEMBER m_homePitch NOTIFY homeChanged)
    Q_PROPERTY(qreal minimumZoom MEMBER m_minimumZoom NOTIFY homeChanged)
    Q_PROPERTY(qreal maximumZoom MEMBER m_maximumZoom NOTIFY homeChanged)
    Q_PROPERTY(bool interactive READ interactive WRITE setInteractive NOTIFY interactiveChanged)
    Q_PROPERTY(bool horizontalOnly MEMBER m_horizontalOnly NOTIFY interactiveChanged)
    Q_PROPERTY(Qt::MouseButtons dragButtons READ dragButtons WRITE setDragButtons NOTIFY interactiveChanged)
    Q_PROPERTY(bool turntable READ turntable WRITE setTurntable NOTIFY turntableChanged)
    // Where the middle of the floor the figure stands on is in the item, and how many pixels one of the figure's own
    // units (a texel of the skin) is there: for a picture of the ground behind it, which has to stay under its feet.
    Q_PROPERTY(QPointF standing READ standing NOTIFY standingChanged)
    Q_PROPERTY(qreal unit READ unit NOTIFY standingChanged)
    Q_PROPERTY(QPointF lookTarget READ lookTarget WRITE setLookTarget NOTIFY lookChanged)
    Q_PROPERTY(bool lookEnabled READ lookEnabled WRITE setLookEnabled NOTIFY lookChanged)

    Q_PROPERTY(bool showHat MEMBER m_showHat NOTIFY appearanceChanged)
    Q_PROPERTY(bool showJacket MEMBER m_showJacket NOTIFY appearanceChanged)
    Q_PROPERTY(bool showSleeves MEMBER m_showSleeves NOTIFY appearanceChanged)
    Q_PROPERTY(bool showPants MEMBER m_showPants NOTIFY appearanceChanged)
    Q_PROPERTY(bool showCape MEMBER m_showCape NOTIFY appearanceChanged)
    Q_PROPERTY(bool gameCape MEMBER m_gameCape NOTIFY appearanceChanged)
    Q_PROPERTY(bool showElytra READ showElytra WRITE setShowElytra NOTIFY elytraChanged)
    Q_PROPERTY(bool elytraSpread READ elytraSpread WRITE setElytraSpread NOTIFY elytraChanged)
    // How far spread wings open: 1 is level, less is a V.
    Q_PROPERTY(float wingReach READ wingReach WRITE setWingReach NOTIFY elytraChanged)
    Q_PROPERTY(QColor wingColor READ wingColor WRITE setWingColor NOTIFY elytraChanged)
    // Body parts taken off the figure, by key: head, body, rightArm, leftArm, rightLeg, leftLeg.
    Q_PROPERTY(QStringList hiddenParts READ hiddenParts WRITE setHiddenParts NOTIFY hiddenPartsChanged)
    // Ground under the feet that reaches a little way round them, or (stage) one that runs back into the dark.
    Q_PROPERTY(bool floor MEMBER m_floor NOTIFY framingChanged)
    Q_PROPERTY(bool stage MEMBER m_stage NOTIFY framingChanged)
    // The camera stays as it is for somebody who stands, whatever they do: a leap and open wings may leave the frame.
    Q_PROPERTY(bool steady MEMBER m_steady NOTIFY framingChanged)
    Q_PROPERTY(QColor glowColor MEMBER m_glowColor NOTIFY appearanceChanged)
    // Pixels at the top and bottom of the item that other things sit on. The figure is framed in what is left.
    Q_PROPERTY(qreal insetTop MEMBER m_insetTop NOTIFY framingChanged)
    Q_PROPERTY(qreal insetBottom MEMBER m_insetBottom NOTIFY framingChanged)
    Q_PROPERTY(qreal insetLeft MEMBER m_insetLeft NOTIFY framingChanged)
    Q_PROPERTY(qreal insetRight MEMBER m_insetRight NOTIFY framingChanged)
    // The key light stands on the right instead of the left: for a figure that faces what stands on its right.
    Q_PROPERTY(bool keyRight MEMBER m_keyRight NOTIFY appearanceChanged)
    Q_PROPERTY(bool shadow MEMBER m_shadow NOTIFY appearanceChanged)
    Q_PROPERTY(QColor floorColor MEMBER m_floorColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor shadowColor MEMBER m_shadowColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor rimColor MEMBER m_rimColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor placeholderColor READ placeholderColor WRITE setPlaceholderColor NOTIFY placeholderColorChanged)
    Q_PROPERTY(int fadeDuration MEMBER m_fadeDuration NOTIFY fadeDurationChanged)
    Q_PROPERTY(bool holdPrevious MEMBER m_holdPrevious NOTIFY holdPreviousChanged)

    Q_PROPERTY(bool grid MEMBER m_grid NOTIFY appearanceChanged)
    Q_PROPERTY(QRectF cursorRect MEMBER m_cursorRect NOTIFY appearanceChanged)
    Q_PROPERTY(QRectF mirrorCursorRect MEMBER m_mirrorCursorRect NOTIFY appearanceChanged)
    Q_PROPERTY(QRectF highlightRect MEMBER m_highlightRect NOTIFY appearanceChanged)

    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool animating READ animating NOTIFY animatingChanged)
    Q_PROPERTY(bool dragging READ dragging NOTIFY draggingChanged)

   public:
    enum Status { Empty, Loading, Ready, Failed };
    Q_ENUM(Status)

    // What a pick is allowed to land on.
    enum PickTarget { PickVisible, PickBase, PickOverlay };
    Q_ENUM(PickTarget)

    explicit SkinView(QQuickItem* parent = nullptr);
    ~SkinView() override;

    QUrl source() const { return m_source; }
    void setSource(const QUrl& source);
    SkinDocument* document() const { return m_document; }
    void setDocument(SkinDocument* document);
    SkinBrush* brush() const { return m_brush; }
    void setBrush(SkinBrush* brush);
    QUrl capeSource() const { return m_capeSource; }
    void setCapeSource(const QUrl& source);
    bool slim() const { return m_slim; }
    void setSlim(bool slim);
    QString pose() const { return SkinKit::poseName(m_pose); }
    void setPose(const QString& pose);
    bool paused() const { return m_paused; }
    void setPaused(bool paused);
    int restAfter() const { return m_restAfter; }
    void setRestAfter(int milliseconds);
    bool resting() const { return m_resting; }
    bool attended() const { return m_attended; }
    void setAttended(bool attended);
    bool showElytra() const { return m_showElytra; }
    void setShowElytra(bool show);
    bool elytraSpread() const { return m_elytraSpread; }
    float wingReach() const { return m_wingReach; }
    void setWingReach(float reach);
    void setElytraSpread(bool spread);
    QColor wingColor() const { return m_wingColor; }
    void setWingColor(const QColor& color);
    QStringList hiddenParts() const { return m_hiddenParts; }
    void setHiddenParts(const QStringList& parts);
    QStringList poses() const { return SkinKit::poseNames(); }

    qreal yaw() const { return m_yaw; }
    void setYaw(qreal yaw);
    qreal pitch() const { return m_pitch; }
    void setPitch(qreal pitch);
    qreal zoom() const { return m_zoom; }
    void setZoom(qreal zoom);
    bool interactive() const { return m_interactive; }
    void setInteractive(bool interactive);
    Qt::MouseButtons dragButtons() const { return m_dragButtons; }
    void setDragButtons(Qt::MouseButtons buttons);
    bool turntable() const { return m_turntable; }
    void setTurntable(bool turntable);
    QPointF standing() const { return m_standing; }
    qreal unit() const { return m_unit; }
    QPointF lookTarget() const { return m_lookTarget; }
    void setLookTarget(const QPointF& target);
    bool lookEnabled() const { return m_lookEnabled; }
    void setLookEnabled(bool enabled);
    QColor placeholderColor() const { return m_placeholderColor; }
    void setPlaceholderColor(const QColor& color);

    Status status() const { return m_status; }
    bool animating() const;
    bool dragging() const { return m_dragging; }

    // The skin texel under a point of the item: { hit, x, y, part, name, face, overlay }.
    Q_INVOKABLE QVariantMap pick(qreal x, qreal y, int target = PickVisible) const;
    // Eases back to the home angle and zoom.
    Q_INVOKABLE void resetView();
    Q_INVOKABLE void turnTo(qreal yaw, qreal pitch);
    Q_INVOKABLE void turnBy(qreal yaw, qreal pitch);
    Q_INVOKABLE void zoomBy(qreal factor);
    // Tells the view somebody is here: ambient motion that had settled starts again.
    Q_INVOKABLE void poke();
    // How many pictures this view has drawn so far. A view at rest stops counting.
    Q_INVOKABLE int framesDrawn() const { return m_framesDrawn; }
    // How far the pose has run, in seconds of its own time. A walk cycle is 2 pi / 7.2 of them.
    Q_INVOKABLE qreal poseClock() const { return m_time; }
    // Draws what the view shows now (skin, pose, angle and zoom, no floor) into a picture
    // of this size with nothing behind the figure. Answers with photoTaken.
    Q_INVOKABLE void takePhoto(int width, int height, const QString& purpose = QString());

   signals:
    void sourceChanged();
    void documentChanged();
    void capeSourceChanged();
    void brushChanged();
    void slimChanged();
    void poseChanged();
    void pausedChanged();
    void restAfterChanged();
    void restingChanged();
    void attendedChanged();
    void elytraChanged();
    void hiddenPartsChanged();
    void framingChanged();
    void photoTaken(const QImage& image, const QString& purpose);
    void orbitChanged();
    void standingChanged();
    void homeChanged();
    void interactiveChanged();
    void turntableChanged();
    void lookChanged();
    void appearanceChanged();
    void placeholderColorChanged();
    void fadeDurationChanged();
    void holdPreviousChanged();
    void statusChanged();
    void animatingChanged();
    void draggingChanged();

   protected:
    QQuickRhiItemRenderer* createRenderer() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;

   private:
    friend class SkinRenderer;
    friend class SkinTicker;

    void advance(float seconds);
    bool tick(float seconds);
    void wake();
    void sleep();
    void refresh();
    void redraw();
    void noteStanding();
    void rebuild() const;
    void takeFrame(SkinFrame& frame, SkinUploads& uploads);

    struct Hit {
        int box = -1;
        SkinKit::Face face = SkinKit::Front;
        QPoint texel;
    };
    bool hitAt(qreal x, qreal y, int target, Hit& hit) const;
    int brushTarget(bool pickOnly) const;
    void brushOver(const QPointF& position);

    void loadSkin();
    void loadCape();
    void showSkin(const QImage& image, bool arrive);
    void showCape(const QImage& image);
    void dressBack();
    void stepCape(float seconds, bool& busy);
    void fillFrame(SkinFrame& frame) const;
    SkinKit::Camera camera(const QSizeF& size, bool framed) const;
    bool wingsOut() const;
    void documentEdited();
    void setStatus(Status status);
    void endDrag(bool fling);
    void zoomAround(float zoom, const QPointF& anchor);
    float unitsPerPixel(float zoom) const;
    QPointF project(const QVector3D& point) const;
    SkinKit::Ray rayAt(qreal x, qreal y) const;
    QVector2D lookGoal() const;

    QUrl m_source;
    QUrl m_capeSource;
    QPointer<SkinDocument> m_document;
    QPointer<SkinBrush> m_brush;
    bool m_brushDown = false;
    int m_cursorShown = -1;
    QImage m_skinImage;
    QImage m_capeImage;
    SkinKit::LookPtr m_wearing;
    bool m_figure = false;       // there is something to draw yet
    bool m_wingsPlain = false;   // the wings wear the made-up texture, not the cape's
    bool m_wingsWereOut = false;
    SkinUploads m_pending;
    int m_skinSerial = 0;
    int m_capeSerial = 0;
    Status m_status = Empty;
    bool m_shownOnce = false;

    bool m_slim = false;
    SkinKit::Pose m_pose = SkinKit::Pose::Idle;
    bool m_paused = false;
    float m_time = 0;
    SkinKit::Joints m_joints;
    SkinKit::Joints m_blendFrom;
    float m_blend = 1;
    // Ambient motion runs at `m_rate` of its normal pace: it eases down to 0 once
    // nothing has touched the view for `m_restAfter` ms, and back up on a poke.
    int m_restAfter = 0;
    float m_quiet = 0;
    float m_rate = 1;
    bool m_resting = false;

    // Orbit: what is shown follows the goal with a short lag, which hides the
    // steps in mouse input and gives every release a soft landing.
    float m_yaw = 0;
    float m_pitch = 0;
    float m_zoom = 1;
    QPointF m_pan;
    float m_goalYaw = 0;
    float m_goalPitch = 0;
    float m_goalZoom = 1;
    QPointF m_goalPan;
    QPointF m_standing;
    qreal m_unit = 0;
    qreal m_homeYaw = 0;
    qreal m_homePitch = 0;
    qreal m_minimumZoom = 0.8;
    qreal m_maximumZoom = 2.5;
    float m_spin = 0;  // degrees per second, carried after a release

    struct Glide {
        bool active = false;
        float elapsed = 0;
        float duration = 0.45f;
        float yaw[2]{};
        float pitch[2]{};
        float zoom[2]{};
        QPointF pan[2];
    } m_glide;

    bool m_interactive = false;
    bool m_horizontalOnly = false;
    Qt::MouseButtons m_dragButtons = Qt::LeftButton;
    bool m_turntable = false;
    bool m_dragging = false;
    bool m_panning = false;
    QPointF m_lastPosition;
    QElapsedTimer m_dragClock;
    struct Sample {
        qint64 time;
        float yaw;
    };
    std::vector<Sample> m_trail;

    QPointF m_lookTarget;
    bool m_lookEnabled = false;
    QVector2D m_look;
    QVector2D m_lookSpeed;

    mutable SkinKit::StageCape m_cape;
    // For side by side pictures only: the game's own cape, as it moves in the game, in place of ours.
    bool m_gameCape = false;
    mutable SkinKit::GameCape m_game;
    mutable SkinKit::CapePoints m_gamePoints;
    mutable SkinKit::CapeFit m_capeFit;
    mutable qint64 m_capeFitKey = -1;
    mutable int m_capeFitLayers = -1;
    float m_owed = 0;
    SkinKit::CapeInput capeInput() const;
    int capeLayers() const;
    bool capeFitStale() const;
    float lowPitch() const;
    mutable SkinKit::Rig m_rig;
    float m_wings = 0;
    float m_wingsSpeed = 0;
    // A small turn the figure makes as a new skin arrives, and the spring that brings it back.
    float m_flourish = 0;
    float m_flourishSpeed = 0;

    float m_arrival = 1;
    float m_capeFade = 1;
    int m_fadeDuration = 160;
    // Off for views that get handed a different skin while recycled in a list:
    // the old one must not linger while the new one loads.
    bool m_holdPrevious = true;

    bool m_showHat = true;
    bool m_showJacket = true;
    bool m_showSleeves = true;
    bool m_showPants = true;
    bool m_showCape = true;
    bool m_showElytra = false;
    bool m_elytraSpread = false;
    float m_wingReach = 1;
    QColor m_wingColor = QColor(0x8a, 0x86, 0x9c);
    QStringList m_hiddenParts;
    std::array<bool, 6> m_hidden{};
    bool m_attended = false;
    int m_framesDrawn = 0;
    bool m_floor = false;
    bool m_stage = false;
    bool m_steady = false;
    qreal m_insetTop = 0;
    qreal m_insetBottom = 0;
    qreal m_insetLeft = 0;
    qreal m_insetRight = 0;
    bool m_keyRight = false;
    QColor m_glowColor = QColor(255, 255, 255, 200);
    bool m_shadow = true;
    bool m_grid = false;
    QColor m_floorColor = QColor(0x1b, 0x17, 0x26);
    QColor m_shadowColor = QColor(0, 0, 0, 150);
    QColor m_rimColor = QColor(210, 200, 255);
    QColor m_placeholderColor = QColor(0, 0, 0, 0);
    QRectF m_cursorRect;
    QRectF m_mirrorCursorRect;
    QRectF m_highlightRect;

    SkinTicker* m_ticker = nullptr;
    mutable bool m_stale = true;
    mutable SkinFrame m_frame;
    mutable float m_distance = 80;
};
