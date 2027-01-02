// SPDX-License-Identifier: GPL-3.0-only
#include "ShellGraphicsWarm.h"

#include <QDebug>
#include <QQuickGraphicsDevice>
#include <QQuickWindow>
#include <QRunnable>
#include <QTimer>

#include <algorithm>
#include <atomic>

#ifdef Q_OS_WIN
#include <mutex>
#include <thread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#include <dxgi1_3.h>
#pragma comment(lib, "d3d11.lib")
#endif

namespace Portal {

#ifdef Q_OS_WIN
namespace {

struct Device {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;

    void release()
    {
        if (context)
            context->Release();
        if (device)
            device->Release();
        *this = {};
    }
};

std::mutex s_lock;
// Never let go of: a launcher that ends before it made a window would otherwise stop over a thread nobody waited for.
std::thread& s_making = *new std::thread;
Device s_device;

// Direct3D 11 on the system's first card is what Qt would pick. Anything else somebody asked for is left to Qt.
bool ours()
{
    if (qEnvironmentVariable("PORTAL_GPU_WARM") == QLatin1String("0"))
        return false;
    const QString backend = qEnvironmentVariable("QSG_RHI_BACKEND");
    return (backend.isEmpty() || backend == QLatin1String("d3d11")) && qEnvironmentVariableIsEmpty("QSG_RHI_PREFER_SOFTWARE_RENDERER") &&
           qEnvironmentVariableIsEmpty("QT_D3D_ADAPTER_INDEX") && qEnvironmentVariableIsEmpty("QSG_RHI_DEBUG_LAYER") &&
           qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND");
}

Device make()
{
    Device made;
    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    const HRESULT result = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, ARRAYSIZE(levels), D3D11_SDK_VERSION, &made.device,
                                             nullptr, &made.context);
    if (FAILED(result))
        made.release();
    return made;
}

// Lets the driver go of what it only kept in case. It may touch what the window draws with, so it runs where that runs.
void trim()
{
    std::lock_guard<std::mutex> held(s_lock);
    IDXGIDevice3* dxgi = nullptr;
    if (s_device.device && SUCCEEDED(s_device.device->QueryInterface(IID_PPV_ARGS(&dxgi)))) {
        dxgi->Trim();
        dxgi->Release();
    }
}

// A moment after the last frame, and now and then while something keeps moving. Only a frame starts the clock, so a
// window at rest has none running.
class Trimmer : public QObject {
   public:
    explicit Trimmer(QQuickWindow* window) : QObject(window), m_window(window)
    {
        m_clock.setSingleShot(true);
        connect(&m_clock, &QTimer::timeout, this, [this] {
            const int drawn = m_frames.exchange(0);
            const bool moving = drawn > 2;
            m_wait = moving ? std::min(m_wait * 2, 60000) : LEAST;
            if (moving)
                m_clock.start(m_wait);
            else
                m_counting = false;
            m_window->scheduleRenderJob(QRunnable::create(trim), QQuickWindow::NoStage);
        });
        connect(
            window, &QQuickWindow::frameSwapped, this,
            [this] {
                m_frames++;
                if (!m_counting.exchange(true))
                    QMetaObject::invokeMethod(this, [this] { m_clock.start(LEAST); }, Qt::QueuedConnection);
            },
            Qt::DirectConnection);
    }

   private:
    static constexpr int LEAST = 1500;
    QQuickWindow* m_window;
    QTimer m_clock;
    int m_wait = LEAST;
    std::atomic<int> m_frames{ 0 };
    std::atomic<bool> m_counting{ false };
};

}  // namespace
#endif

void warmGraphics()
{
#ifdef Q_OS_WIN
    std::lock_guard<std::mutex> lock(s_lock);
    if (!ours() || s_device.device || s_making.joinable())
        return;
    s_making = std::thread([] { s_device = make(); });
#endif
}

void handGraphics(QQuickWindow* window)
{
#ifdef Q_OS_WIN
    warmGraphics();
    std::lock_guard<std::mutex> lock(s_lock);
    if (s_making.joinable())
        s_making.join();
    // No device of ours: Qt tries on its own, and says what is wrong if it cannot either.
    if (s_device.device)
        window->setGraphicsDevice(QQuickGraphicsDevice::fromDeviceAndContext(s_device.device, s_device.context));
#else
    Q_UNUSED(window)
#endif
}

void giveGraphics(QQuickWindow* window)
{
    handGraphics(window);
#ifdef Q_OS_WIN
    new Trimmer(window);
    // The driver was updated or gave up: Qt starts over and would be handed the same dead device again.
    // On the thread that draws, between the old scene graph and the new one, which is when it is looked at next.
    QObject::connect(
        window, &QQuickWindow::sceneGraphInvalidated, window,
        [window] {
            std::lock_guard<std::mutex> held(s_lock);
            if (!s_device.device || s_device.device->GetDeviceRemovedReason() == S_OK)
                return;
            qWarning() << "The graphics device is gone; making another.";
            s_device.release();
            s_device = make();
            window->setGraphicsDevice(s_device.device ? QQuickGraphicsDevice::fromDeviceAndContext(s_device.device, s_device.context) : QQuickGraphicsDevice());
        },
        Qt::DirectConnection);
#else
    Q_UNUSED(window)
#endif
}

void dropGraphics()
{
#ifdef Q_OS_WIN
    std::lock_guard<std::mutex> lock(s_lock);
    if (s_making.joinable())
        s_making.join();
    if (s_device.context) {
        s_device.context->ClearState();
        s_device.context->Flush();
    }
    s_device.release();
#endif
}

}  // namespace Portal
