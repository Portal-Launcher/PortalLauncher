// SPDX-License-Identifier: GPL-3.0-only
#include "MovingPicture.h"

#include <QImageReader>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QThreadPool>
#include <QtConcurrentRun>

#include <algorithm>

namespace {

// A few pictures at once must not take every thread the launcher loads its pages with.
QThreadPool* workers()
{
    static QThreadPool* pool = [] {
        auto* made = new QThreadPool(qApp);
        made->setMaxThreadCount(2);
        return made;
    }();
    return pool;
}

}  // namespace

struct MovingPicture::Reel::Inside {
    QString file;
    std::unique_ptr<QImageReader> reader;
    int count = 0;  // frames since the beginning
    bool still = false;
};

MovingPicture::Reel::Reel(const QString& file) : m(std::make_unique<Inside>())
{
    m->file = file;
}

MovingPicture::Reel::~Reel() = default;

MovingPicture::Frame MovingPicture::Reel::next(const QSize& room)
{
    if (m->still)
        return {};
    Frame out;
    for (int turn = 0; turn < 2 && out.image.isNull(); turn++) {
        if (!m->reader) {
            m->reader = std::make_unique<QImageReader>(m->file);
            m->count = 0;
        }
        out.image = m->reader->read();
        if (!out.image.isNull())
            break;
        // The end, or nothing to read at all. One frame is a picture that does not move.
        const int had = m->count;
        m->reader.reset();
        if (had < 2) {
            m->still = true;
            return {};
        }
    }
    if (out.image.isNull())
        return {};
    m->count++;
    // Browsers take a wait this short for a mistake and use a tenth of a second, which is what the makers saw.
    const int stays = m->reader->nextImageDelay();
    out.stays = stays <= 10 ? 100 : stays;
    if (!room.isEmpty() && (out.image.width() > room.width() * 5 / 4 && out.image.height() > room.height() * 5 / 4))
        out.image = out.image.scaled(room, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    out.image.convertTo(QImage::Format_ARGB32_Premultiplied);
    return out;
}

MovingPicture::MovingPicture(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    m_wait.setSingleShot(true);
    m_wait.setTimerType(Qt::PreciseTimer);
    connect(&m_wait, &QTimer::timeout, this, &MovingPicture::show);
    connect(&m_reading, &QFutureWatcher<Frame>::finished, this, [this] {
        // Let go of for another file.
        if (m_reading.isCanceled())
            return;
        m_next = m_reading.result();
        if (m_next.image.isNull()) {
            m_over = true;
            return;
        }
        if (m_running)
            m_wait.start(static_cast<int>(std::max<qint64>(0, m_due.remainingTime())));
    });
}

void MovingPicture::setFile(const QString& file)
{
    if (m_file == file)
        return;
    m_file = file;
    m_wait.stop();
    // What is still being read for the file before is not waited for, and not shown.
    m_reading.setFuture({});
    m_next = {};
    m_image = {};
    m_fresh = true;
    m_over = false;
    m_reel = file.isEmpty() ? nullptr : std::make_shared<Reel>(file);
    m_due = QDeadlineTimer(0);
    m_frames = 0;
    emit fileChanged();
    emit framesChanged();
    update();
    read();
}

void MovingPicture::setRunning(bool on)
{
    if (m_running == on)
        return;
    m_running = on;
    emit runningChanged();
    if (!on)
        m_wait.stop();
    else if (!m_next.image.isNull())
        m_wait.start(0);
    else
        read();
}

void MovingPicture::setCrop(bool on)
{
    if (m_crop == on)
        return;
    m_crop = on;
    emit cropChanged();
    update();
}

void MovingPicture::read()
{
    if (!m_running || !m_reel || m_over || m_reading.isRunning() || !m_next.image.isNull())
        return;
    const qreal scale = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const QSize room = (size() * scale).toSize();
    m_reading.setFuture(QtConcurrent::run(workers(), [reel = m_reel, room] { return reel->next(room); }));
}

void MovingPicture::show()
{
    if (m_next.image.isNull())
        return;
    m_image = std::move(m_next.image);
    m_due = QDeadlineTimer(m_next.stays, Qt::PreciseTimer);
    m_next = {};
    m_fresh = true;
    m_frames++;
    emit framesChanged();
    update();
    read();
}

void MovingPicture::geometryChange(const QRectF& now, const QRectF& before)
{
    QQuickItem::geometryChange(now, before);
    update();
}

QSGNode* MovingPicture::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    auto* node = static_cast<QSGImageNode*>(old);
    if (m_image.isNull() || width() <= 0 || height() <= 0) {
        delete node;
        m_fresh = true;
        return nullptr;
    }
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
        m_fresh = true;
    }
    if (m_fresh) {
        node->setTexture(window()->createTextureFromImage(m_image));
        m_fresh = false;
    }
    QRectF part(QPointF(0, 0), QSizeF(m_image.size()));
    if (m_crop) {
        const QSizeF kept = size().scaled(part.size(), Qt::KeepAspectRatio);
        part = QRectF(QPointF((part.width() - kept.width()) / 2, (part.height() - kept.height()) / 2), kept);
    }
    node->setSourceRect(part);
    node->setRect(boundingRect());
    return node;
}
