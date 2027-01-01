// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDeadlineTimer>
#include <QFutureWatcher>
#include <QImage>
#include <QQuickItem>
#include <QTimer>

#include <memory>

// A gif or an animated webp that plays. Qt's own AnimatedImage reads every frame on the window's thread, and a gallery
// of large ones made the page stutter: here a worker reads them, one frame ahead, at the size they are shown. It draws
// nothing until it has a frame, so the still picture under it stays until then.
class MovingPicture : public QQuickItem {
    Q_OBJECT
    // A file on this PC; empty lets go of everything.
    Q_PROPERTY(QString file READ file WRITE setFile NOTIFY fileChanged)
    // Off, it stops on the frame it has.
    Q_PROPERTY(bool running READ running WRITE setRunning NOTIFY runningChanged)
    // Fills the item and cuts what is over, instead of being stretched to it.
    Q_PROPERTY(bool crop READ crop WRITE setCrop NOTIFY cropChanged)
    Q_PROPERTY(int frames READ frames NOTIFY framesChanged)

   public:
    explicit MovingPicture(QQuickItem* parent = nullptr);

    QString file() const { return m_file; }
    void setFile(const QString& file);
    bool running() const { return m_running; }
    void setRunning(bool on);
    bool crop() const { return m_crop; }
    void setCrop(bool on);
    // How many have been shown so far.
    int frames() const { return m_frames; }

    struct Frame {
        QImage image;
        int stays = 0;  // milliseconds
    };
    // Reads a file from its first frame to its last and then from the first again.
    class Reel {
       public:
        explicit Reel(const QString& file);
        ~Reel();
        // `room` is the largest it is shown, in the screen's pixels. No picture: the file holds none.
        Frame next(const QSize& room);

       private:
        struct Inside;
        std::unique_ptr<Inside> m;
    };

   signals:
    void fileChanged();
    void runningChanged();
    void cropChanged();
    void framesChanged();

   protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;

   private:
    void read();
    void show();

    QString m_file;
    std::shared_ptr<Reel> m_reel;
    QFutureWatcher<Frame> m_reading;
    QTimer m_wait;
    QDeadlineTimer m_due;
    QImage m_image;
    Frame m_next;
    int m_frames = 0;
    bool m_running = false, m_crop = false, m_fresh = false, m_over = false;
};
