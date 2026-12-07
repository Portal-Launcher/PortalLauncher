// SPDX-License-Identifier: GPL-3.0-only
#include "ShellGraphicsWarm.h"

#include <QtGlobal>

#ifdef Q_OS_WIN
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#pragma comment(lib, "d3d11.lib")
#endif

namespace Portal {

#ifdef Q_OS_WIN
namespace {

std::mutex s_lock;
std::condition_variable s_wake;
bool s_started = false;
bool s_released = false;

}  // namespace
#endif

void warmGraphics()
{
#ifdef Q_OS_WIN
    if (qEnvironmentVariable("PORTAL_GPU_WARM") == QLatin1String("0"))
        return;
    // Only for the driver the window is going to use: Direct3D 11 unless somebody chose otherwise.
    const QString backend = qEnvironmentVariable("QSG_RHI_BACKEND");
    if (!backend.isEmpty() && backend != QLatin1String("d3d11"))
        return;
    {
        std::lock_guard<std::mutex> lock(s_lock);
        if (s_started)
            return;
        s_started = true;
    }
    std::thread([] {
        // The adapter Qt picks first is the system's first, which is what no adapter means here.
        ID3D11Device* device = nullptr;
        ID3D11DeviceContext* context = nullptr;
        D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context);
        // Held until the window has its own, so the driver is not unloaded in between.
        {
            std::unique_lock<std::mutex> lock(s_lock);
            s_wake.wait_for(lock, std::chrono::seconds(30), [] { return s_released; });
        }
        if (context)
            context->Release();
        if (device)
            device->Release();
    }).detach();
#endif
}

void releaseWarmGraphics()
{
#ifdef Q_OS_WIN
    {
        std::lock_guard<std::mutex> lock(s_lock);
        s_released = true;
    }
    s_wake.notify_all();
#endif
}

}  // namespace Portal
