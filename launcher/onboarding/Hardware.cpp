// SPDX-License-Identifier: GPL-3.0-only
#include "Hardware.h"

#include <QList>
#include <QRegularExpression>
#include <QThread>

#include <utility>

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

QString cardName(const QString& line)
{
    QString name = line;
    name.remove(QStringLiteral("GPU:"));
    name = name.section(QLatin1Char(';'), 0, 0).section(QStringLiteral(" (driver in use"), 0, 0);
    name.remove(QRegularExpression(QStringLiteral("\\(rev [0-9a-f]+\\)")));
    static const QList<std::pair<QString, QString>> makers = { { QStringLiteral("Advanced Micro Devices, Inc. [AMD/ATI]"), QStringLiteral("AMD") },
                                                              { QStringLiteral("NVIDIA Corporation"), QStringLiteral("NVIDIA") },
                                                              { QStringLiteral("Intel Corporation"), QStringLiteral("Intel") } };
    name = name.trimmed();
    for (const auto& [full, maker] : makers) {
        if (!name.startsWith(full))
            continue;
        name = name.mid(full.size()).trimmed();
        // The chip's name first, and what the shops call it in brackets.
        const qsizetype open = name.lastIndexOf(QLatin1Char('['));
        const qsizetype close = name.lastIndexOf(QLatin1Char(']'));
        if (open >= 0 && close > open + 1)
            name = name.mid(open + 1, close - open - 1);
        if (!name.startsWith(maker))
            name.prepend(maker + QLatin1Char(' '));
        break;
    }
    return tidyName(name);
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
            hw.gpu = cardName(gpus.first());
    }
    // A name the system could not discover comes back as a sentence about the failure.
    if (hw.gpu.startsWith(QLatin1String("GPU discovery failed")))
        hw.gpu.clear();
    return hw;
}

}  // namespace Onboarding
