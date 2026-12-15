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

#include "SkinStills.h"

#include "SkinCape.h"
#include "SkinFrame.h"
#include "SkinGpu.h"
#include "SkinImage.h"
#include "SkinPose.h"

#include <QCache>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QQuickTextureFactory>
#include <QQuickWindow>
#include <QThreadPool>
#include <QTimer>

#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <vector>

namespace SkinKit {

namespace {

QString colorText(const QColor& color)
{
    return color.isValid() ? color.name(QColor::HexArgb) : QString();
}

QColor colorFrom(const QJsonValue& value, const QColor& fallback)
{
    const QString text = value.toString();
    return text.isEmpty() ? fallback : QColor(text);
}

}  // namespace

// The URL path is the whole request, so two cards that want the same picture
// ask for the same thing and share one. Base64 keeps it to URL safe characters.
QString StillSpec::id() const
{
    QJsonObject o;
    o["s"] = skin.toString();
    o["c"] = cape.toString();
    o["m"] = colorText(mannequin);
    o["t"] = double(stamp);
    o["l"] = slim;
    o["w"] = size.width();
    o["h"] = size.height();
    o["y"] = double(yaw);
    o["p"] = double(pitch);
    o["z"] = double(zoom);
    o["f"] = floor;
    o["d"] = pedestal;
    o["g"] = figure;
    o["a"] = shadow;
    if (bust)
        o["b"] = true;
    o["sc"] = colorText(shadowColor);
    o["rc"] = colorText(rimColor);
    o["ft"] = colorText(floorColor);
    // What the pictures are drawn by: a new cape or floor makes new pictures, never old ones under a new name.
    o["v"] = 2;
    const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(json.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

StillSpec StillSpec::fromId(const QString& id)
{
    const QByteArray json = QByteArray::fromBase64(id.toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    StillSpec spec;
    spec.skin = QUrl(o["s"].toString());
    spec.cape = QUrl(o["c"].toString());
    spec.mannequin = colorFrom(o["m"], QColor());
    spec.stamp = qint64(o["t"].toDouble());
    spec.slim = o["l"].toBool();
    spec.size = QSize(o["w"].toInt(), o["h"].toInt());
    spec.yaw = float(o["y"].toDouble(spec.yaw));
    spec.pitch = float(o["p"].toDouble(spec.pitch));
    spec.zoom = float(o["z"].toDouble(spec.zoom));
    spec.floor = o["f"].toBool();
    spec.pedestal = o["d"].toBool();
    spec.figure = o["g"].toBool(true);
    spec.shadow = o["a"].toBool(true);
    spec.bust = o["b"].toBool();
    spec.shadowColor = colorFrom(o["sc"], spec.shadowColor);
    spec.rimColor = colorFrom(o["rc"], spec.rimColor);
    spec.floorColor = colorFrom(o["ft"], spec.floorColor);
    return spec;
}

}  // namespace SkinKit

using SkinKit::StillSpec;

namespace {

constexpr int SlotCount = 4;               // pictures drawn in one frame, at most
constexpr qint64 FrameBudgetNs = 3500000;  // and no more than this long spent on them
constexpr int MaxPixels = 2048;
constexpr int MaxPhotoPixels = 4096;

// Set when the application starts to quit: nothing is answered after that, so a late
// picture never reaches a view that is being taken down.
std::atomic<bool> quitting{ false };

// The link between a request and the image that answers it. Whichever of the
// two goes first clears its side, so a late answer for a dropped request is
// simply thrown away.
struct Ticket {
    std::mutex lock;
    QQuickImageResponse* response = nullptr;
    bool cancelled = false;
};

class StillResponse : public QQuickImageResponse {
   public:
    explicit StillResponse(std::shared_ptr<Ticket> ticket) : m_ticket(std::move(ticket)) {}
    ~StillResponse() override
    {
        std::lock_guard<std::mutex> lock(m_ticket->lock);
        m_ticket->response = nullptr;
    }

    QQuickTextureFactory* textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_error; }
    void cancel() override
    {
        std::lock_guard<std::mutex> lock(m_ticket->lock);
        m_ticket->cancelled = true;
    }

    void deliver(const QImage& image, const QString& error)
    {
        m_image = image;
        m_error = error;
        emit finished();
    }

   private:
    std::shared_ptr<Ticket> m_ticket;
    QImage m_image;
    QString m_error;
};

void answer(const std::shared_ptr<Ticket>& ticket, const QImage& image, const QString& error)
{
    if (quitting)
        return;
    std::lock_guard<std::mutex> lock(ticket->lock);
    if (ticket->cancelled || !ticket->response)
        return;
    auto* response = static_cast<StillResponse*>(ticket->response);
    QMetaObject::invokeMethod(
        response, [response, image, error] { response->deliver(image, error); }, Qt::QueuedConnection);
}

bool wanted(const std::shared_ptr<Ticket>& ticket)
{
    std::lock_guard<std::mutex> lock(ticket->lock);
    return !ticket->cancelled && ticket->response;
}

struct Job {
    QByteArray key;
    StillSpec spec;
    QSize pixels;
    SkinKit::LookPtr look;
    QImage cape;
    SkinKit::CapeFit capeFit;  // what the cape lies on, from the skin
    std::vector<std::shared_ptr<Ticket>> waiters;
    // A photo: a frame somebody else posed, and where the picture goes.
    bool posed = false;
    SkinFrame frame;
    std::function<void(const QImage&)> done;
};

struct Decoded {
    QImage image;
    QDateTime modified;
    qint64 size = 0;
};

// Meets requests on any thread, keeps what has been drawn, and hands the drawing
// to the render thread. Lives for the whole run.
class Hub : public QObject {
   public:
    static Hub& instance()
    {
        static Hub* hub = [] {
            auto* h = new Hub;
            h->moveToThread(QCoreApplication::instance()->thread());
            QObject::connect(
                QCoreApplication::instance(), &QCoreApplication::aboutToQuit, h, [] { quitting = true; }, Qt::DirectConnection);
            return h;
        }();
        return *hub;
    }

    // Pool thread: reads the files, then either answers from what is kept or queues a drawing.
    void prepare(const std::shared_ptr<Ticket>& ticket, const StillSpec& spec, const QSize& pixels)
    {
        if (quitting || !wanted(ticket))
            return;
        if (pixels.width() > MaxPixels || pixels.height() > MaxPixels) {
            answer(ticket, QImage(), QStringLiteral("Too large to draw"));
            return;
        }

        QImage skin;
        QImage cape;
        if (spec.mannequin.isValid()) {
            skin = SkinKit::mannequin(spec.mannequin);
        } else if (spec.figure && !spec.skin.isEmpty()) {
            skin = decoded(SkinKit::localPath(spec.skin), false);
            if (skin.isNull()) {
                answer(ticket, QImage(), QStringLiteral("The skin could not be read"));
                return;
            }
        }
        if (spec.figure && !spec.cape.isEmpty())
            cape = decoded(SkinKit::localPath(spec.cape), true);

        // Built out here, before anything is locked: a burst of requests must not queue up behind one another.
        const SkinKit::LookPtr look = skin.isNull() ? SkinKit::LookPtr() : SkinKit::makeLook(skin, spec.slim);

        QCryptographicHash hash(QCryptographicHash::Md5);
        if (!skin.isNull())
            hash.addData(QByteArrayView(reinterpret_cast<const char*>(skin.constBits()), skin.sizeInBytes()));
        if (!cape.isNull()) {
            hash.addData(QByteArrayView(reinterpret_cast<const char*>(cape.constBits()), cape.sizeInBytes()));
            hash.addData(QByteArray::number(cape.width()));
        }
        // Everything else that changes the picture. The files above are what the skin looks like, not where it is.
        StillSpec rest = spec;
        rest.skin = QUrl();
        rest.cape = QUrl();
        rest.stamp = 0;
        hash.addData(rest.id().toLatin1());
        hash.addData(QByteArray::number(pixels.width()) + 'x' + QByteArray::number(pixels.height()));
        const QByteArray key = hash.result();

        QImage kept;
        {
            std::lock_guard<std::mutex> lock(m_lock);
            if (const QImage* image = m_done.object(key)) {
                kept = *image;
            } else if (const auto known = m_known.constFind(key); known != m_known.constEnd()) {
                // The same picture is already waiting or being drawn: share it.
                known.value()->waiters.push_back(ticket);
                return;
            } else {
                auto job = std::make_shared<Job>();
                job->key = key;
                job->spec = spec;
                job->pixels = pixels;
                job->look = look;
                job->cape = cape;
                if (!cape.isNull())
                    job->capeFit = SkinKit::capeFit(skin, spec.slim);
                job->waiters.push_back(ticket);
                m_known.insert(key, job);
                m_queue.push_back(job);
            }
        }
        if (!kept.isNull()) {
            answer(ticket, kept, QString());
            return;
        }
        wake();
    }

    // Any thread: a photo to draw. Nothing is kept of it and nobody shares it.
    void submit(const std::shared_ptr<Job>& job)
    {
        if (quitting)
            return;
        {
            std::lock_guard<std::mutex> lock(m_lock);
            m_queue.push_back(job);
        }
        wake();
    }

    // Render thread: the newest request somebody still wants.
    std::shared_ptr<Job> take()
    {
        if (quitting)
            return nullptr;
        std::lock_guard<std::mutex> lock(m_lock);
        while (!m_queue.empty()) {
            std::shared_ptr<Job> job = m_queue.back();
            m_queue.pop_back();
            const bool any = std::any_of(job->waiters.begin(), job->waiters.end(), [](const auto& t) { return wanted(t); });
            if (any || job->done)
                return job;
            m_known.remove(job->key);
        }
        return nullptr;
    }

    bool pending()
    {
        if (quitting)
            return false;
        std::lock_guard<std::mutex> lock(m_lock);
        return !m_queue.empty();
    }

    // Render thread: a picture came back from the card.
    void finish(const std::shared_ptr<Job>& job, const QImage& image)
    {
        if (job->done) {
            if (!quitting)
                QMetaObject::invokeMethod(this, [job, image] { job->done(image); }, Qt::QueuedConnection);
            return;
        }
        std::vector<std::shared_ptr<Ticket>> waiters;
        {
            std::lock_guard<std::mutex> lock(m_lock);
            if (!image.isNull())
                m_done.insert(job->key, new QImage(image), int(image.sizeInBytes()));
            m_known.remove(job->key);
            waiters.swap(job->waiters);
        }
        for (const auto& ticket : waiters)
            answer(ticket, image, image.isNull() ? QStringLiteral("The picture could not be drawn") : QString());
    }

    // Any thread: lets go of the pictures and skins kept for reuse. They are drawn again when asked.
    void release()
    {
        std::lock_guard<std::mutex> lock(m_lock);
        m_done.clear();
        m_files.clear();
    }

    // Any thread: asks the GUI thread to give the render thread a frame to work in.
    void wake()
    {
        if (quitting)
            return;
        if (!m_woken.exchange(true))
            QMetaObject::invokeMethod(this, [this] { kick(); }, Qt::QueuedConnection);
    }

   private:
    // A wardrobe page of outfits is a few megabytes of pictures; more than that was memory the
    // process kept for good, since what it once holds is not given back to the system.
    Hub() : m_done(16 * 1024 * 1024), m_files(64) {}

    QImage decoded(const QString& path, bool cape)
    {
        if (path.isEmpty())
            return {};
        const QFileInfo info(path);
        const QString key = (cape ? QStringLiteral("cape:") : QStringLiteral("skin:")) + path;
        {
            std::lock_guard<std::mutex> lock(m_lock);
            if (const Decoded* known = m_files.object(key)) {
                if (known->size == info.size() && known->modified == info.lastModified())
                    return known->image;
            }
        }
        const QImage image = cape ? SkinKit::capeForDisplay(SkinKit::readCape(path)) : SkinKit::forDisplay(SkinKit::read(path));
        if (!image.isNull()) {
            std::lock_guard<std::mutex> lock(m_lock);
            m_files.insert(key, new Decoded{ image, info.lastModified(), info.size() });
        }
        return image;
    }

    // GUI thread.
    void kick()
    {
        m_woken = false;
        QQuickItem* host = ensureHost();
        if (host) {
            host->update();
            return;
        }
        // No window to draw in yet. Try again shortly.
        QTimer::singleShot(60, this, [this] { wake(); });
    }

    QQuickItem* ensureHost()
    {
        if (m_host)
            return m_host;
        // Only a window that is on its way to the screen draws frames. A picture asked for while
        // the main window is still being built (a bust in the sidebar) must not settle the host on
        // a window that never draws, or nothing is drawn for the rest of the run.
        QQuickWindow* window = nullptr;
        for (QWindow* candidate : QGuiApplication::allWindows()) {
            auto* quick = qobject_cast<QQuickWindow*>(candidate);
            if (quick && quick->isVisible()) {
                window = quick;
                break;
            }
        }
        if (!window)
            return nullptr;
        auto* host = new SkinStillHost(window->contentItem());
        host->setZ(-1000);
        m_host = host;
        return host;
    }

    std::mutex m_lock;
    std::deque<std::shared_ptr<Job>> m_queue;  // newest at the back, drawn first
    QHash<QByteArray, std::shared_ptr<Job>> m_known;
    QCache<QByteArray, QImage> m_done;
    QCache<QString, Decoded> m_files;
    std::atomic<bool> m_woken{ false };
    QPointer<QQuickItem> m_host;
};

// What comes back from the graphics card, delivered after the frame that drew it.
struct Readback {
    QRhiReadbackResult result;
    std::shared_ptr<Job> job;
    std::shared_ptr<std::atomic<bool>> busy;
    bool flip = false;
    qreal ratio = 1;
};

QImage picture(Readback& done)
{
    const QRhiReadbackResult& r = done.result;
    if (r.data.isEmpty() || r.pixelSize.isEmpty())
        return {};
    const auto format = r.format == QRhiTexture::BGRA8 ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGBA8888_Premultiplied;
    QImage image(reinterpret_cast<const uchar*>(r.data.constData()), r.pixelSize.width(), r.pixelSize.height(), format);
    // The bytes belong to the read back; the copy outlives it.
    image = done.flip ? image.flipped(Qt::Vertical) : image.copy();
    image.setDevicePixelRatio(done.ratio);
    return image;
}

// Draws the requested pictures in the host's frame, each into its own target.
class StillRenderer : public QQuickRhiItemRenderer {
   public:
    void initialize(QRhiCommandBuffer*) override
    {
        if (m_rhi != rhi()) {
            m_rhi = rhi();
            for (Slot& slot : m_slots)
                slot.reset();
        }
    }
    void synchronize(QQuickRhiItem*) override {}

    void render(QRhiCommandBuffer* cb) override
    {
        Hub& hub = Hub::instance();
        QElapsedTimer clock;
        clock.start();
        int drawn = 0;
        for (Slot& slot : m_slots) {
            if (slot.busy->load())
                continue;
            if (drawn > 0 && clock.nsecsElapsed() > FrameBudgetNs)
                break;
            const std::shared_ptr<Job> job = hub.take();
            if (!job)
                break;
            draw(slot, job, cb);
            drawn++;
        }

        // The item's own target gets its clear and nothing else; it is not meant to be seen.
        cb->beginPass(renderTarget(), QColor(0, 0, 0, 0), { 1.0f, 0 });
        cb->endPass();

        const bool inFlight = std::any_of(m_slots.begin(), m_slots.end(), [](const Slot& s) { return s.busy->load(); });
        if (hub.pending() || inFlight)
            update();
    }

   private:
    struct Slot {
        SkinPainter painter;
        QSize size;
        std::unique_ptr<QRhiTexture> color;
        std::unique_ptr<QRhiRenderBuffer> multisampled;
        std::unique_ptr<QRhiRenderBuffer> depth;
        std::unique_ptr<QRhiTextureRenderTarget> target;
        std::unique_ptr<QRhiRenderPassDescriptor> pass;
        std::shared_ptr<std::atomic<bool>> busy = std::make_shared<std::atomic<bool>>(false);

        void reset()
        {
            painter.release();
            target.reset();
            pass.reset();
            depth.reset();
            multisampled.reset();
            color.reset();
            size = QSize();
            busy->store(false);
        }

        void aim(QRhi* rhi, const QSize& pixels)
        {
            if (target && size == pixels)
                return;
            int samples = 1;
            for (int s : rhi->supportedSampleCounts()) {
                if (s <= 4)
                    samples = std::max(samples, s);
            }
            color.reset(rhi->newTexture(QRhiTexture::RGBA8, pixels, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
            color->create();
            QRhiColorAttachment attachment;
            if (samples > 1) {
                multisampled.reset(rhi->newRenderBuffer(QRhiRenderBuffer::Color, pixels, samples));
                multisampled->create();
                attachment.setRenderBuffer(multisampled.get());
                attachment.setResolveTexture(color.get());
            } else {
                multisampled.reset();
                attachment.setTexture(color.get());
            }
            depth.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, pixels, samples));
            depth->create();
            QRhiTextureRenderTargetDescription description(attachment);
            description.setDepthStencilBuffer(depth.get());
            target.reset(rhi->newTextureRenderTarget(description));
            pass.reset(target->newCompatibleRenderPassDescriptor());
            target->setRenderPassDescriptor(pass.get());
            target->create();
            size = pixels;
            painter.useTarget(target.get());
        }
    };

    void draw(Slot& slot, const std::shared_ptr<Job>& job, QRhiCommandBuffer* cb)
    {
        QRhi* r = rhi();
        if (!slot.painter.ready(r))
            slot.painter.create(r, cb);
        slot.aim(r, job->pixels);

        const StillSpec& spec = job->spec;
        SkinFrame frame;
        if (job->posed) {
            frame = job->frame;
        } else {
            SkinKit::Camera camera;
            camera.yaw = spec.yaw;
            camera.pitch = spec.pitch;
            camera.zoom = spec.zoom;
            if (spec.floor) {
                camera.tall = 41.0f;
                camera.wide = 31.0f;
                camera.mid = 15.3f;
            } else if (spec.bust) {
                // The head (24 to 32, the hat a little over) and the shoulders under it.
                camera.tall = 15.0f;
                camera.wide = 17.0f;
                camera.mid = 26.4f;
            }
            SkinKit::placeCamera(frame, camera, QSizeF(job->pixels));

            // Standing still, as a card shows it: no pose, the cape hanging at rest. A bust
            // turns its head part of the way back toward the viewer, so it seems to look out.
            SkinKit::RigInput input;
            input.joints = SkinKit::evaluate(SkinKit::Pose::Stand, 0);
            input.slim = spec.slim;
            if (spec.bust) {
                input.lookYaw = -spec.yaw * 0.45f;
                input.lookPitch = -3.0f;
            }
            const SkinKit::Rig rig = SkinKit::buildRig(input);
            frame.parts = rig.parts;
            frame.cape = !job->cape.isNull();
            frame.floor = spec.pedestal ? SkinFrame::Close : SkinFrame::NoFloor;
            frame.shadow = spec.shadow;
            frame.figure = spec.figure && job->look;
            frame.floorColor = spec.floorColor;
            frame.shadowColor = spec.shadowColor;
            frame.rimColor = spec.rimColor;
            if (frame.cape) {
                SkinKit::CapeInput still;
                still.rig = rig;
                still.slim = spec.slim;
                still.fit = job->capeFit;
                frame.capeRows = SkinKit::StageCape::rest(still);
                SkinKit::buildCape(frame.capeRows, frame.capeMesh, SkinKit::capeSewn(rig));
            }

        }

        SkinUploads uploads;
        uploads.look = job->look;
        uploads.cape = job->cape;

        auto* back = new Readback;
        back->job = job;
        back->busy = slot.busy;
        back->flip = r->isYUpInFramebuffer();
        back->ratio = !job->posed && spec.size.width() > 0 ? qreal(job->pixels.width()) / spec.size.width() : 1;
        back->result.completed = [back] {
            Hub::instance().finish(back->job, picture(*back));
            back->busy->store(false);
            delete back;
        };

        QRhiResourceUpdateBatch* batch = r->nextResourceUpdateBatch();
        batch->readBackTexture(QRhiReadbackDescription(slot.color.get()), &back->result);
        slot.busy->store(true);
        slot.painter.draw(cb, slot.target.get(), frame, uploads, batch);
    }

    QRhi* m_rhi = nullptr;
    std::array<Slot, SlotCount> m_slots;
};

}  // namespace

namespace SkinKit {

void drawPhoto(const SkinFrame& frame, const LookPtr& look, const QImage& back, const QSize& pixels, std::function<void(const QImage&)> done)
{
    if (!look || pixels.isEmpty() || pixels.width() > MaxPhotoPixels || pixels.height() > MaxPhotoPixels) {
        done(QImage());
        return;
    }
    auto job = std::make_shared<Job>();
    job->pixels = pixels;
    job->look = look;
    job->cape = back;
    job->posed = true;
    job->frame = frame;
    job->done = std::move(done);
    Hub::instance().submit(job);
}

void releaseStills()
{
    Hub::instance().release();
}

}  // namespace SkinKit

QUrl SkinStills::url(const QVariantMap& options) const
{
    auto color = [&options](const char* key, const QColor& fallback) {
        const QVariant value = options.value(QLatin1String(key));
        return value.isValid() ? value.value<QColor>() : fallback;
    };
    StillSpec spec;
    spec.skin = options.value(QStringLiteral("file")).toUrl();
    spec.cape = options.value(QStringLiteral("cape")).toUrl();
    for (const QUrl& file : { spec.skin, spec.cape }) {
        if (!file.isEmpty())
            spec.stamp += QFileInfo(SkinKit::localPath(file)).lastModified().toMSecsSinceEpoch();
    }
    spec.slim = options.value(QStringLiteral("slim")).toBool();
    spec.size = QSize(qRound(options.value(QStringLiteral("width")).toDouble()), qRound(options.value(QStringLiteral("height")).toDouble()));
    spec.yaw = options.value(QStringLiteral("yaw"), spec.yaw).toFloat();
    spec.pitch = options.value(QStringLiteral("pitch"), spec.pitch).toFloat();
    spec.zoom = options.value(QStringLiteral("zoom"), spec.zoom).toFloat();
    spec.floor = options.value(QStringLiteral("floor")).toBool();
    spec.pedestal = options.value(QStringLiteral("pedestal"), spec.floor).toBool();
    spec.figure = options.value(QStringLiteral("figure"), true).toBool();
    spec.shadow = options.value(QStringLiteral("shadow"), true).toBool();
    spec.bust = options.value(QStringLiteral("bust")).toBool();
    spec.mannequin = color("mannequin", QColor());
    spec.shadowColor = color("shadowColor", spec.shadowColor);
    spec.rimColor = color("rimColor", spec.rimColor);
    spec.floorColor = color("floorColor", spec.floorColor);
    return QUrl(QStringLiteral("image://skinstill/") + spec.id());
}

QImage SkinCapeProvider::requestImage(const QString& id, QSize* size, const QSize&)
{
    // The id is the cape file's address, percent encoded by whoever asked.
    const QImage face = SkinKit::capeFront(SkinKit::localPath(QUrl(QUrl::fromPercentEncoding(id.toUtf8()))));
    if (size)
        *size = face.size();
    return face;
}

QQuickImageResponse* SkinStillProvider::requestImageResponse(const QString& id, const QSize& requestedSize)
{
    auto ticket = std::make_shared<Ticket>();
    auto* response = new StillResponse(ticket);
    ticket->response = response;

    const StillSpec spec = StillSpec::fromId(id);
    if (spec.size.isEmpty()) {
        QMetaObject::invokeMethod(
            response, [response] { response->deliver(QImage(), QStringLiteral("No size to draw at")); }, Qt::QueuedConnection);
        return response;
    }
    const QSize pixels = requestedSize.isValid() ? requestedSize : spec.size;
    QThreadPool::globalInstance()->start([ticket, spec, pixels] { Hub::instance().prepare(ticket, spec, pixels); });
    return response;
}

SkinStillHost::SkinStillHost(QQuickItem* parent) : QQuickRhiItem(parent)
{
    setAcceptedMouseButtons(Qt::NoButton);
    setEnabled(false);
    setSize(QSizeF(1, 1));
}

QQuickRhiItemRenderer* SkinStillHost::createRenderer()
{
    return new StillRenderer;
}
