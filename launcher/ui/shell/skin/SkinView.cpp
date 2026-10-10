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

#include "SkinView.h"

#include "SkinImage.h"
#include "SkinRenderer.h"

#include <QAbstractAnimation>
#include <QCache>
#include <QDateTime>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QWheelEvent>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr float FieldOfView = SkinKit::FieldOfView;
constexpr float TurntableSpeed = 28.0f;  // degrees per second
constexpr float PitchLow = -18.0f;
constexpr float PitchHigh = 52.0f;
constexpr float RestEase = 0.8f;   // seconds from full pace to standing still
constexpr float WakeEase = 0.45f;  // and back

float approach(float current, float goal, float seconds, float lag)
{
    return current + (goal - current) * (1.0f - std::exp(-seconds / lag));
}

float wrapDegrees(float angle)
{
    angle = std::fmod(angle + 180.0f, 360.0f);
    if (angle < 0)
        angle += 360.0f;
    return angle - 180.0f;
}

// The curve the rest of the shell uses for things that travel: fast out, long settle.
float emphasized(float t)
{
    const float u = 1.0f - t;
    return 1.0f - u * u * u * u;
}

// One step of a damped spring. Returns true while it is still moving.
bool spring(float& value, float& speed, float goal, float stiffness, float damping, float seconds)
{
    speed += (stiffness * (goal - value) - damping * speed) * seconds;
    value += speed * seconds;
    if (std::abs(goal - value) < 0.02f && std::abs(speed) < 0.2f) {
        value = goal;
        speed = 0;
        return false;
    }
    return true;
}

bool remote(const QUrl& url)
{
    return url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https");
}

// Skins that were decoded before, by file. A view that is handed a file it has
// shown already (a card scrolled back into sight, a grid that reflowed) gets
// it at once instead of blinking through a reload. Only touched on the GUI thread.
struct Stamp {
    QDateTime modified;
    qint64 size = 0;
    bool operator==(const Stamp& other) const { return size == other.size && modified == other.modified; }
};

struct Decoded {
    QImage image;
    Stamp stamp;
};

QCache<QString, Decoded>& decodedSkins()
{
    static QCache<QString, Decoded> cache(256);
    return cache;
}

Stamp stampOf(const QString& path)
{
    const QFileInfo info(path);
    return { info.lastModified(), info.size() };
}

}  // namespace

// Runs the view from the scene's animation clock, so motion steps once per
// displayed frame and stops costing anything when the view goes to sleep.
class SkinTicker : public QAbstractAnimation {
   public:
    explicit SkinTicker(SkinView* view) : QAbstractAnimation(view), m_view(view) {}
    int duration() const override { return -1; }

   protected:
    void updateCurrentTime(int time) override
    {
        const int step = time - m_last;
        m_last = time;
        if (step > 0)
            m_view->advance(step / 1000.0f);
    }
    void updateState(State now, State) override
    {
        if (now == Running)
            m_last = 0;
    }

   private:
    SkinView* m_view;
    int m_last = 0;
};

SkinView::SkinView(QQuickItem* parent) : QQuickRhiItem(parent)
{
    setSampleCount(4);
    setAlphaBlending(true);
    m_ticker = new SkinTicker(this);
    m_joints = SkinKit::evaluate(m_pose, 0);

    // A brush outline or a color moves nothing: one more picture is all it needs, not the clock.
    connect(this, &SkinView::appearanceChanged, this, &SkinView::redraw);
    connect(this, &SkinView::homeChanged, this, &SkinView::redraw);
    connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow* window) {
        if (!window)
            return;
        connect(window, &QWindow::visibilityChanged, this, [this](QWindow::Visibility visibility) {
            if (visibility == QWindow::Hidden || visibility == QWindow::Minimized)
                sleep();
            else
                wake();
        });
    });
}

SkinView::~SkinView() = default;

QQuickRhiItemRenderer* SkinView::createRenderer()
{
    return new SkinRenderer;
}

bool SkinView::animating() const
{
    return m_ticker->state() == QAbstractAnimation::Running;
}

void SkinView::wake()
{
    update();
    if (!isVisible() || !window() || animating())
        return;
    m_ticker->start();
    emit animatingChanged();
}

void SkinView::sleep()
{
    if (!animating())
        return;
    m_ticker->stop();
    emit animatingChanged();
}

void SkinView::refresh()
{
    m_stale = true;
    wake();
}

void SkinView::redraw()
{
    m_stale = true;
    update();
}

void SkinView::setSource(const QUrl& source)
{
    if (m_source == source)
        return;
    m_source = source;
    emit sourceChanged();
    loadSkin();
}

void SkinView::setDocument(SkinDocument* document)
{
    if (m_document == document)
        return;
    if (m_document)
        disconnect(m_document, nullptr, this, nullptr);
    m_document = document;
    if (m_document)
        connect(m_document, &SkinDocument::changed, this, &SkinView::documentEdited);
    emit documentChanged();
    loadSkin();
}

void SkinView::setCapeSource(const QUrl& source)
{
    if (m_capeSource == source)
        return;
    m_capeSource = source;
    emit capeSourceChanged();
    loadCape();
}

void SkinView::setSlim(bool slim)
{
    if (m_slim == slim)
        return;
    m_slim = slim;
    emit slimChanged();
    refresh();
}

void SkinView::setPose(const QString& pose)
{
    const SkinKit::Pose next = SkinKit::poseFromName(pose);
    if (next == m_pose)
        return;
    // Blend out of whatever the limbs are doing right now, so a change mid-stride stays smooth.
    m_blendFrom = m_joints;
    m_blend = 0;
    m_pose = next;
    m_quiet = 0;
    emit poseChanged();
    refresh();
}

void SkinView::setPaused(bool paused)
{
    if (m_paused == paused)
        return;
    m_paused = paused;
    emit pausedChanged();
    refresh();
}

void SkinView::setRestAfter(int milliseconds)
{
    milliseconds = std::max(0, milliseconds);
    if (m_restAfter == milliseconds)
        return;
    m_restAfter = milliseconds;
    emit restAfterChanged();
    poke();
}

void SkinView::poke()
{
    m_quiet = 0;
    // Awake and running already: the next step sees the reset. Asleep with the pace at 0: start it again.
    if (m_rate < 1.0f && !animating())
        wake();
}

void SkinView::setYaw(qreal yaw)
{
    if (qFuzzyCompare(float(yaw), m_yaw) && qFuzzyCompare(float(yaw), m_goalYaw))
        return;
    m_yaw = m_goalYaw = float(yaw);
    m_glide.active = false;
    emit orbitChanged();
    refresh();
}

void SkinView::setPitch(qreal pitch)
{
    if (qFuzzyCompare(float(pitch), m_pitch) && qFuzzyCompare(float(pitch), m_goalPitch))
        return;
    m_pitch = m_goalPitch = float(pitch);
    m_glide.active = false;
    emit orbitChanged();
    refresh();
}

void SkinView::setZoom(qreal zoom)
{
    const float clamped = std::clamp(float(zoom), float(m_minimumZoom), float(m_maximumZoom));
    if (qFuzzyCompare(clamped, m_zoom) && qFuzzyCompare(clamped, m_goalZoom))
        return;
    m_zoom = m_goalZoom = clamped;
    m_glide.active = false;
    emit orbitChanged();
    refresh();
}

void SkinView::setInteractive(bool interactive)
{
    if (m_interactive == interactive)
        return;
    m_interactive = interactive;
    setAcceptedMouseButtons(m_interactive ? m_dragButtons : Qt::MouseButtons(Qt::NoButton));
    emit interactiveChanged();
}

void SkinView::setDragButtons(Qt::MouseButtons buttons)
{
    if (m_dragButtons == buttons)
        return;
    m_dragButtons = buttons;
    setAcceptedMouseButtons(m_interactive ? m_dragButtons : Qt::MouseButtons(Qt::NoButton));
    emit interactiveChanged();
}

void SkinView::setTurntable(bool turntable)
{
    if (m_turntable == turntable)
        return;
    m_turntable = turntable;
    emit turntableChanged();
    wake();
}

void SkinView::setLookTarget(const QPointF& target)
{
    if (m_lookTarget == target)
        return;
    m_lookTarget = target;
    emit lookChanged();
    poke();
    if (m_lookEnabled)
        wake();
}

void SkinView::setLookEnabled(bool enabled)
{
    if (m_lookEnabled == enabled)
        return;
    m_lookEnabled = enabled;
    emit lookChanged();
    wake();
}

void SkinView::setPlaceholderColor(const QColor& color)
{
    if (m_placeholderColor == color)
        return;
    m_placeholderColor = color;
    emit placeholderColorChanged();
    if (m_status != Ready)
        showSkin(SkinKit::mannequin(m_placeholderColor), false);
}

void SkinView::setStatus(Status status)
{
    if (m_status == status)
        return;
    m_status = status;
    emit statusChanged();
}

void SkinView::loadSkin()
{
    const int serial = ++m_skinSerial;

    if (m_document) {
        showSkin(SkinKit::forDisplay(m_document->image()), m_shownOnce);
        setStatus(Ready);
        return;
    }
    if (m_source.isEmpty()) {
        showSkin(SkinKit::mannequin(m_placeholderColor), m_shownOnce);
        setStatus(Empty);
        return;
    }

    const QString path = remote(m_source) ? QString() : SkinKit::localPath(m_source);
    const Stamp stamp = path.isEmpty() ? Stamp() : stampOf(path);
    if (!path.isEmpty()) {
        const Decoded* known = decodedSkins().object(path);
        if (known && known->stamp == stamp) {
            showSkin(known->image, m_shownOnce && m_holdPrevious);
            setStatus(Ready);
            return;
        }
    }

    if (!m_shownOnce || !m_holdPrevious)
        showSkin(SkinKit::mannequin(m_placeholderColor), false);
    setStatus(Loading);

    // Decoding and the legacy conversion happen on a pool thread. The GUI
    // thread only ever receives a finished 64x64 image.
    auto deliver = [this, serial, path, stamp](const QFuture<QImage>& future) {
        auto* watcher = new QFutureWatcher<QImage>(this);
        connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, serial, path, stamp] {
            watcher->deleteLater();
            const QImage image = watcher->result();
            // Worth keeping even when this view has moved on to another file.
            if (!image.isNull() && !path.isEmpty())
                decodedSkins().insert(path, new Decoded{ image, stamp });
            if (serial != m_skinSerial)
                return;
            if (image.isNull()) {
                setStatus(Failed);
                return;
            }
            showSkin(image, true);
            setStatus(Ready);
        });
        watcher->setFuture(future);
    };

    if (remote(m_source)) {
        QQmlEngine* engine = qmlEngine(this);
        if (!engine) {
            setStatus(Failed);
            return;
        }
        QNetworkReply* reply = engine->networkAccessManager()->get(QNetworkRequest(m_source));
        connect(reply, &QNetworkReply::finished, this, [this, reply, serial, deliver] {
            reply->deleteLater();
            if (serial != m_skinSerial)
                return;
            if (reply->error() != QNetworkReply::NoError) {
                setStatus(Failed);
                return;
            }
            const QByteArray data = reply->readAll();
            deliver(QtConcurrent::run([data] { return SkinKit::forDisplay(SkinKit::decode(data)); }));
        });
        return;
    }

    deliver(QtConcurrent::run([path] { return SkinKit::forDisplay(SkinKit::read(path)); }));
}

void SkinView::loadCape()
{
    const int serial = ++m_capeSerial;
    if (m_capeSource.isEmpty()) {
        m_capeImage = {};
        refresh();
        return;
    }

    auto deliver = [this, serial](const QFuture<QImage>& future) {
        auto* watcher = new QFutureWatcher<QImage>(this);
        connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, serial] {
            watcher->deleteLater();
            if (serial == m_capeSerial)
                showCape(watcher->result());
        });
        watcher->setFuture(future);
    };

    if (remote(m_capeSource)) {
        QQmlEngine* engine = qmlEngine(this);
        if (!engine)
            return;
        QNetworkReply* reply = engine->networkAccessManager()->get(QNetworkRequest(m_capeSource));
        connect(reply, &QNetworkReply::finished, this, [reply, deliver] {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError)
                return;
            const QByteArray data = reply->readAll();
            deliver(QtConcurrent::run([data] { return SkinKit::capeForDisplay(SkinKit::decodeCape(data)); }));
        });
        return;
    }

    const QString path = SkinKit::localPath(m_capeSource);
    deliver(QtConcurrent::run([path] { return SkinKit::capeForDisplay(SkinKit::readCape(path)); }));
}

void SkinView::showSkin(const QImage& image, bool crossFade)
{
    const bool fade = crossFade && m_fadeDuration > 0;
    m_skinImage = image;
    m_pending.skin = image;
    m_pending.skinCrossFade = fade;
    m_skinFade = fade ? 0.0f : 1.0f;
    m_shownOnce = true;
    m_quiet = 0;
    refresh();
}

void SkinView::showCape(const QImage& image)
{
    const bool fade = !m_capeImage.isNull() && !image.isNull() && m_fadeDuration > 0;
    m_capeImage = image;
    if (!image.isNull()) {
        m_pending.cape = image;
        m_pending.capeCrossFade = fade;
        m_capeFade = fade ? 0.0f : 1.0f;
    }
    refresh();
}

void SkinView::documentEdited()
{
    if (!m_document)
        return;
    // Edits go straight into the texture that is showing. No fade: paint has to land under the brush at once.
    m_skinImage = SkinKit::forDisplay(m_document->image());
    m_pending.skin = m_skinImage;
    m_pending.skinCrossFade = false;
    m_skinFade = 1;
    update();
}

float SkinView::unitsPerPixel(float zoom) const
{
    const float tanHalf = std::tan(qDegreesToRadians(FieldOfView / 2));
    return height() > 0 ? 2.0f * (m_distance * m_zoom / zoom) * tanHalf / float(height()) : 0.0f;
}

void SkinView::rebuild() const
{
    if (!m_stale)
        return;
    m_stale = false;

    SkinKit::Camera camera;
    camera.yaw = m_yaw;
    camera.pitch = m_pitch;
    camera.zoom = m_zoom;
    camera.pan = m_pan;
    camera.floor = m_floor;
    camera.spread = m_pose == SkinKit::Pose::Spread;
    m_distance = SkinKit::placeCamera(m_frame, camera, QSizeF(width(), height()));

    SkinKit::RigInput input;
    input.joints = m_joints;
    input.lookYaw = m_look.x();
    input.lookPitch = m_look.y();
    input.capeLift = m_capeLift;
    input.capeSide = m_capeSide;
    input.slim = m_slim;
    const SkinKit::Rig rig = SkinKit::buildRig(input);
    m_frame.parts = rig.parts;
    m_frame.feet = rig.feet;
    m_frame.planted[0] = rig.planted[0];
    m_frame.planted[1] = rig.planted[1];
}

void SkinView::takeFrame(SkinFrame& frame, SkinUploads& uploads)
{
    rebuild();
    m_frame.slim = m_slim;
    m_frame.hat = m_showHat;
    m_frame.jacket = m_showJacket;
    m_frame.sleeves = m_showSleeves;
    m_frame.pants = m_showPants;
    m_frame.cape = m_showCape && !m_showElytra && !m_capeImage.isNull();
    m_frame.elytra = m_showElytra && !m_capeImage.isNull();
    m_frame.floor = m_floor;
    m_frame.shadow = m_shadow;
    m_frame.skinFade = m_skinFade;
    m_frame.capeFade = m_capeFade;
    m_frame.grid = m_grid ? 1.0f : 0.0f;
    m_frame.cursor = m_cursorRect;
    m_frame.mirrorCursor = m_mirrorCursorRect;
    m_frame.highlight = m_highlightRect;
    m_frame.floorTop = m_floorColor;
    m_frame.floorSide = m_floorSideColor;
    m_frame.floorLine = m_floorLineColor;
    m_frame.shadowColor = m_shadowColor;
    m_frame.rimColor = m_rimColor;
    frame = m_frame;

    if (!m_pending.skin.isNull()) {
        uploads.skin = m_pending.skin;
        uploads.skinCrossFade = m_pending.skinCrossFade;
    }
    if (!m_pending.cape.isNull()) {
        uploads.cape = m_pending.cape;
        uploads.capeCrossFade = m_pending.capeCrossFade;
    }
    m_pending = {};
}

void SkinView::advance(float seconds)
{
    seconds = std::min(seconds, 0.05f);
    bool busy = false;
    const float yawBefore = m_yaw;

    if (m_glide.active) {
        m_glide.elapsed += seconds;
        const float t = std::min(1.0f, m_glide.elapsed / m_glide.duration);
        const float e = emphasized(t);
        m_yaw = m_goalYaw = m_glide.yaw[0] + (m_glide.yaw[1] - m_glide.yaw[0]) * e;
        m_pitch = m_goalPitch = m_glide.pitch[0] + (m_glide.pitch[1] - m_glide.pitch[0]) * e;
        m_zoom = m_goalZoom = m_glide.zoom[0] + (m_glide.zoom[1] - m_glide.zoom[0]) * e;
        m_pan = m_goalPan = m_glide.pan[0] + (m_glide.pan[1] - m_glide.pan[0]) * e;
        m_glide.active = t < 1;
        busy = true;
    } else {
        if (!m_dragging) {
            // After a release the model coasts and slows; with the turntable on it settles into a steady turn instead.
            if (m_turntable)
                m_spin = approach(m_spin, TurntableSpeed, seconds, 0.6f);
            else
                m_spin *= std::exp(-seconds / 0.42f);
            if (m_turntable || std::abs(m_spin) > 1.5f) {
                m_goalYaw += m_spin * seconds;
                busy = true;
            } else {
                m_spin = 0;
            }
            // A tilt dragged past its limit eases back inside.
            const float held = std::clamp(m_goalPitch, PitchLow, PitchHigh);
            if (held != m_goalPitch) {
                m_goalPitch = std::abs(held - m_goalPitch) < 0.05f ? held : approach(m_goalPitch, held, seconds, 0.09f);
                busy = true;
            }
            // Zoomed out again, the figure drifts back to the middle.
            const float reach = std::max(0.0f, m_goalZoom - 1.0f) * 14.0f;
            const QPointF kept(std::clamp(float(m_goalPan.x()), -reach, reach), std::clamp(float(m_goalPan.y()), -reach * 1.3f, reach * 1.3f));
            if (kept != m_goalPan) {
                m_goalPan = kept;
                busy = true;
            }
        }

        const float lag = m_dragging ? 0.035f : 0.06f;
        auto follow = [&](float& value, float goal, float snap) {
            if (value == goal)
                return;
            value = std::abs(goal - value) < snap ? goal : approach(value, goal, seconds, lag);
            busy = true;
        };
        follow(m_yaw, m_goalYaw, 0.02f);
        follow(m_pitch, m_goalPitch, 0.02f);
        follow(m_zoom, m_goalZoom, 0.0005f);
        float panX = float(m_pan.x());
        float panY = float(m_pan.y());
        follow(panX, float(m_goalPan.x()), 0.005f);
        follow(panY, float(m_goalPan.y()), 0.005f);
        m_pan = { panX, panY };
    }
    if (m_yaw != yawBefore || busy)
        emit orbitChanged();

    // The idle pose settles when nothing has touched the view for a while: its
    // pace eases to zero, so the figure slows to a stop instead of freezing mid-breath.
    m_quiet += seconds;
    const bool settle = m_restAfter > 0 && m_pose == SkinKit::Pose::Idle && !m_dragging && m_quiet * 1000.0f >= float(m_restAfter);
    m_rate = settle ? std::max(0.0f, m_rate - seconds / RestEase) : std::min(1.0f, m_rate + seconds / WakeEase);
    const bool resting = settle && m_rate == 0;
    if (resting != m_resting) {
        m_resting = resting;
        emit restingChanged();
    }
    if (!m_paused && SkinKit::poseMoves(m_pose)) {
        m_time += seconds * (m_rate * m_rate * (3 - 2 * m_rate));
        busy |= !resting;
    }
    if (m_blend < 1) {
        m_blend = std::min(1.0f, m_blend + seconds / 0.32f);
        busy = true;
    }
    const SkinKit::Joints live = SkinKit::evaluate(m_pose, m_time);
    const float eased = m_blend * m_blend * (3 - 2 * m_blend);
    m_joints = m_blend < 1 ? SkinKit::Joints::mix(m_blendFrom, live, eased) : live;

    const QVector2D look = lookGoal();
    busy |= spring(m_look[0], m_lookSpeed[0], look.x(), 120, 20, seconds);
    busy |= spring(m_look[1], m_lookSpeed[1], look.y(), 120, 20, seconds);

    // The cape trails the turn: it lifts with speed and swings to the outside.
    m_turnRate = approach(m_turnRate, (m_yaw - yawBefore) / std::max(seconds, 0.001f), seconds, 0.07f);
    if ((m_showCape || m_showElytra) && !m_capeImage.isNull()) {
        const float lift = 6.0f + m_joints.capeLift + std::min(std::abs(m_turnRate) * 0.05f, 34.0f);
        const float side = std::clamp(m_turnRate * 0.04f, -24.0f, 24.0f);
        busy |= spring(m_capeLift, m_capeLiftSpeed, lift, 70, 9, seconds);
        busy |= spring(m_capeSide, m_capeSideSpeed, side, 70, 9, seconds);
    }

    const float fadeStep = m_fadeDuration > 0 ? seconds * 1000.0f / float(m_fadeDuration) : 1.0f;
    if (m_skinFade < 1) {
        m_skinFade = std::min(1.0f, m_skinFade + fadeStep);
        busy = true;
    }
    if (m_capeFade < 1) {
        m_capeFade = std::min(1.0f, m_capeFade + fadeStep);
        busy = true;
    }

    m_stale = true;
    update();
    if (!busy)
        sleep();
}

QVector2D SkinView::lookGoal() const
{
    if (!m_lookEnabled || height() <= 0)
        return {};
    const QPointF head = project(QVector3D(0, 28, 0));
    const float reach = float(height()) * 0.85f;
    const float towardYaw = qRadiansToDegrees(std::atan2(float(m_lookTarget.x() - head.x()), reach));
    const float towardPitch = qRadiansToDegrees(std::atan2(float(m_lookTarget.y() - head.y()), reach));
    // The body is already turned by the view, so the head only makes up the difference.
    const float yaw = wrapDegrees(towardYaw - m_yaw);
    if (std::abs(yaw) > 115.0f)
        return {};
    // A glance, not a stare: the head goes part of the way and stops early.
    return { std::clamp(yaw * 0.5f, -26.0f, 26.0f), std::clamp((towardPitch - m_pitch) * 0.5f, -13.0f, 13.0f) };
}

QPointF SkinView::project(const QVector3D& point) const
{
    rebuild();
    const QVector3D ndc = (m_frame.projection * m_frame.view).map(point);
    return { (ndc.x() * 0.5 + 0.5) * width(), (0.5 - ndc.y() * 0.5) * height() };
}

SkinKit::Ray SkinView::rayAt(qreal x, qreal y) const
{
    rebuild();
    const float tanHalf = std::tan(qDegreesToRadians(FieldOfView / 2));
    const float aspect = float(width() / std::max<qreal>(1, height()));
    const float nx = float(2 * x / std::max<qreal>(1, width()) - 1);
    const float ny = float(1 - 2 * y / std::max<qreal>(1, height()));
    const QMatrix4x4 toModel = m_frame.view.inverted();
    return { toModel.map(QVector3D(0, 0, 0)), toModel.mapVector(QVector3D(nx * tanHalf * aspect, ny * tanHalf, -1)) };
}

QVariantMap SkinView::pick(qreal x, qreal y, int target) const
{
    const SkinKit::Ray ray = rayAt(x, y);
    const auto& table = SkinKit::boxes();

    float nearest = std::numeric_limits<float>::max();
    int hitBox = -1;
    SkinKit::Crossing hit{};

    auto layerShown = [this](const SkinKit::Box& box) {
        switch (box.part) {
            case SkinKit::Head:
                return m_showHat;
            case SkinKit::Body:
                return m_showJacket;
            case SkinKit::RightArm:
            case SkinKit::LeftArm:
                return m_showSleeves;
            default:
                return m_showPants;
        }
    };

    for (int i = 0; i < int(table.size()); i++) {
        const SkinKit::Box& box = table[i];
        if (box.sheet != SkinKit::SkinSheet || !box.usedWith(m_slim))
            continue;
        if (box.overlay ? (target == PickBase || !layerShown(box)) : target == PickOverlay)
            continue;

        const QMatrix4x4 toJoint = m_frame.parts[box.part].inverted();
        const SkinKit::Ray local{ toJoint.map(ray.origin), toJoint.mapVector(ray.direction) };
        SkinKit::Crossing crossings[2];
        const int count = SkinKit::intersect(box, local, crossings);
        // A solid box is only ever seen from outside. An overlay shows its far wall through any hole in the near one.
        const int usable = box.overlay && target == PickVisible ? count : std::min(count, 1);
        for (int c = 0; c < usable; c++) {
            if (crossings[c].distance >= nearest)
                continue;
            if (box.overlay && target == PickVisible) {
                if (m_skinImage.isNull())
                    continue;
                const QPoint texel = crossings[c].texel;
                const uchar* pixel = m_skinImage.constScanLine(texel.y()) + texel.x() * 4;
                if (pixel[3] == 0)
                    continue;
            }
            nearest = crossings[c].distance;
            hitBox = i;
            hit = crossings[c];
        }
    }

    if (hitBox < 0)
        return { { QStringLiteral("hit"), false } };
    const SkinKit::Box& box = table[hitBox];
    return {
        { QStringLiteral("hit"), true },
        { QStringLiteral("x"), hit.texel.x() },
        { QStringLiteral("y"), hit.texel.y() },
        { QStringLiteral("part"), SkinKit::partKey(box.part) },
        { QStringLiteral("name"), SkinKit::partName(box.part) },
        { QStringLiteral("face"), SkinKit::faceName(hit.face) },
        { QStringLiteral("overlay"), box.overlay },
    };
}

void SkinView::resetView()
{
    m_quiet = 0;
    m_glide.active = true;
    m_glide.elapsed = 0;
    m_glide.duration = 0.5f;
    // Take the short way round rather than unwinding every turn made so far.
    m_yaw = float(m_homeYaw) + wrapDegrees(m_yaw - float(m_homeYaw));
    m_glide.yaw[0] = m_yaw;
    m_glide.yaw[1] = float(m_homeYaw);
    m_glide.pitch[0] = m_pitch;
    m_glide.pitch[1] = float(m_homePitch);
    m_glide.zoom[0] = m_zoom;
    m_glide.zoom[1] = 1;
    m_glide.pan[0] = m_pan;
    m_glide.pan[1] = {};
    m_spin = 0;
    wake();
}

void SkinView::turnTo(qreal yaw, qreal pitch)
{
    m_quiet = 0;
    m_glide.active = true;
    m_glide.elapsed = 0;
    m_glide.duration = 0.42f;
    m_glide.yaw[0] = m_yaw;
    m_glide.yaw[1] = m_yaw + wrapDegrees(float(yaw) - m_yaw);
    m_glide.pitch[0] = m_pitch;
    m_glide.pitch[1] = m_horizontalOnly ? m_pitch : std::clamp(float(pitch), PitchLow, PitchHigh);
    m_glide.zoom[0] = m_glide.zoom[1] = m_zoom;
    m_glide.pan[0] = m_glide.pan[1] = m_pan;
    m_spin = 0;
    wake();
}

void SkinView::turnBy(qreal yaw, qreal pitch)
{
    m_quiet = 0;
    m_glide.active = false;
    m_goalYaw += float(yaw);
    if (!m_horizontalOnly)
        m_goalPitch = std::clamp(m_goalPitch + float(pitch), PitchLow, PitchHigh);
    wake();
}

void SkinView::zoomBy(qreal factor)
{
    zoomAround(m_goalZoom * float(factor), QPointF(width() / 2, height() / 2));
}

void SkinView::zoomAround(float zoom, const QPointF& anchor)
{
    m_quiet = 0;
    rebuild();
    zoom = std::clamp(zoom, float(m_minimumZoom), float(m_maximumZoom));
    if (qFuzzyCompare(zoom, m_goalZoom))
        return;
    // Keep whatever is under the pointer under the pointer.
    const QPointF offset(anchor.x() - width() / 2, height() / 2 - anchor.y());
    const QPointF under = m_goalPan + offset * unitsPerPixel(m_goalZoom);
    m_goalPan = zoom <= 1.0f ? QPointF() : under - offset * unitsPerPixel(zoom);
    m_goalZoom = zoom;
    m_glide.active = false;
    wake();
}

void SkinView::mousePressEvent(QMouseEvent* event)
{
    if (!m_interactive || !(m_dragButtons & event->button())) {
        event->ignore();
        return;
    }
    m_dragging = true;
    m_quiet = 0;
    m_panning = event->button() == Qt::MiddleButton || (event->modifiers() & Qt::ShiftModifier);
    m_glide.active = false;
    m_spin = 0;
    m_lastPosition = event->position();
    m_dragClock.start();
    m_trail.clear();
    m_trail.push_back({ 0, m_goalYaw });
    setKeepMouseGrab(true);
    event->accept();
    emit draggingChanged();
    wake();
}

void SkinView::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_dragging) {
        event->ignore();
        return;
    }
    const QPointF delta = event->position() - m_lastPosition;
    m_lastPosition = event->position();

    if (m_panning) {
        const float scale = unitsPerPixel(m_goalZoom);
        m_goalPan += QPointF(-delta.x() * scale, delta.y() * scale);
    } else {
        m_goalYaw += float(delta.x()) * 0.5f;
        // Past the limits the tilt still follows, but only a third as far.
        const bool beyond = (m_goalPitch > PitchHigh && delta.y() > 0) || (m_goalPitch < PitchLow && delta.y() < 0);
        if (!m_horizontalOnly)
            m_goalPitch += float(delta.y()) * (beyond ? 0.11f : 0.34f);
    }

    const qint64 now = m_dragClock.elapsed();
    m_trail.push_back({ now, m_goalYaw });
    while (m_trail.size() > 2 && now - m_trail.front().time > 120)
        m_trail.erase(m_trail.begin());
    event->accept();
    wake();
}

void SkinView::mouseReleaseEvent(QMouseEvent* event)
{
    if (!m_dragging) {
        event->ignore();
        return;
    }
    endDrag(true);
    event->accept();
}

void SkinView::mouseUngrabEvent()
{
    if (m_dragging)
        endDrag(false);
}

void SkinView::endDrag(bool fling)
{
    const qint64 now = m_dragClock.elapsed();
    m_spin = 0;
    // A release right after moving carries the speed of the last tenth of a second. A release after holding still does not.
    if (fling && !m_panning && m_trail.size() >= 2 && now - m_trail.back().time < 60) {
        const Sample& first = m_trail.front();
        const Sample& last = m_trail.back();
        if (last.time > first.time)
            m_spin = std::clamp((last.yaw - first.yaw) * 1000.0f / float(last.time - first.time), -1100.0f, 1100.0f);
    }
    m_dragging = false;
    m_panning = false;
    setKeepMouseGrab(false);
    emit draggingChanged();
    wake();
}

void SkinView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (!m_interactive || !(m_dragButtons & event->button())) {
        event->ignore();
        return;
    }
    resetView();
    event->accept();
}

void SkinView::wheelEvent(QWheelEvent* event)
{
    if (!m_interactive) {
        event->ignore();
        return;
    }
    const float steps = float(event->angleDelta().y()) / 120.0f;
    zoomAround(m_goalZoom * std::pow(1.2f, steps), event->position());
    event->accept();
}

void SkinView::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
    QQuickRhiItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        refresh();
}

void SkinView::itemChange(ItemChange change, const ItemChangeData& value)
{
    QQuickRhiItem::itemChange(change, value);
    if (change == ItemVisibleHasChanged) {
        if (value.boolValue)
            wake();
        else
            sleep();
    }
}
