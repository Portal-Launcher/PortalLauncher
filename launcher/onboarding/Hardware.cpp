// SPDX-License-Identifier: GPL-3.0-only
#include "Hardware.h"

#include <QRegularExpression>
#include <QThread>

#include "HardwareInfo.h"

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#include <vector>

// The adapter list comes from DXGI, which nothing else in the launcher links.
#pragma comment(lib, "dxgi.lib")
#endif

namespace Onboarding {

QString tidyName(const QString& raw)
{
    QString name = raw;
    name.remove(QStringLiteral("(R)")).remove(QStringLiteral("(TM)")).remove(QStringLiteral("(tm)"));
    name.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    return name.trimmed();
}

namespace {

#ifdef Q_OS_WIN

int physicalCores()
{
    DWORD length = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length);
    if (length == 0)
        return 0;
    std::vector<char> buffer(length);
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &length))
        return 0;
    int cores = 0;
    for (DWORD at = 0; at < length;) {
        const auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + at);
        if (info->Relationship == RelationProcessorCore)
            cores++;
        if (info->Size == 0)
            break;
        at += info->Size;
    }
    return cores;
}

// The adapter Windows would pick for a game, and its own video memory. The
// launcher's HardwareInfo names the adapters but does not size them.
void readGpu(QString& name, int& vramMb)
{
    Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)) != DXGI_ERROR_NOT_FOUND; i++) {
        DXGI_ADAPTER_DESC1 desc;
        if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            name = QString::fromWCharArray(desc.Description);
            vramMb = static_cast<int>(desc.DedicatedVideoMemory / (1024 * 1024));
            return;
        }
        adapter.Reset();
    }
}

#endif

}  // namespace

Hardware readHardware()
{
    Hardware hw;
    hw.cpu = tidyName(HardwareInfo::cpuInfo());
    hw.threads = QThread::idealThreadCount();
    hw.memoryMb = HardwareInfo::totalRamMiB();
#ifdef Q_OS_WIN
    hw.cores = physicalCores();
    readGpu(hw.gpu, hw.vramMb);
#endif
    if (hw.gpu.isEmpty()) {
        const QStringList gpus = HardwareInfo::gpuInfo();
        if (!gpus.isEmpty())
            hw.gpu = tidyName(QString(gpus.first()).remove(QStringLiteral("GPU:")));
    }
    // A name the system could not discover comes back as a sentence about the failure.
    if (hw.gpu.startsWith(QLatin1String("GPU discovery failed")))
        hw.gpu.clear();
    return hw;
}

}  // namespace Onboarding
