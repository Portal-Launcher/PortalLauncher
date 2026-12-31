// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/GpuAdapters.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <dxgi.h>
#endif

namespace Runtime {

namespace {

constexpr quint64 OneGiB = 1024ull * 1024ull * 1024ull;
constexpr quint32 MicrosoftVendorId = 0x1414;

bool nameHas(const QString& name, const char* text)
{
    return name.contains(QLatin1String(text), Qt::CaseInsensitive);
}

}  // namespace

QString driverName(quint32 vendorId, const QString& version)
{
    if (gpuVendorFromPci(vendorId) != GpuVendor::Nvidia)
        return version;
    const QString digits = version.section(QLatin1Char('.'), -2).remove(QLatin1Char('.'));
    return digits.size() < 5 ? version : digits.right(5).left(3) + QLatin1Char('.') + digits.right(2);
}

AdapterKind classifyAdapter(const GpuAdapter& adapter)
{
    if (adapter.software || adapter.vendorId == MicrosoftVendorId || nameHas(adapter.name, "Basic Render Driver") ||
        nameHas(adapter.name, "WARP") || nameHas(adapter.name, "Microsoft Basic"))
        return AdapterKind::Software;

    const GpuVendor vendor = gpuVendorFromPci(adapter.vendorId);
    switch (vendor) {
        case GpuVendor::Nvidia:
            return AdapterKind::Discrete;
        case GpuVendor::Intel:
            // Arc cards carry their own memory; the integrated Arc graphics in newer laptop chips do not
            if (nameHas(adapter.name, "Arc(TM) Graphics") || nameHas(adapter.name, "Arc Graphics"))
                return AdapterKind::Integrated;
            return adapter.dedicatedVideoMemory >= 2 * OneGiB ? AdapterKind::Discrete : AdapterKind::Integrated;
        case GpuVendor::Amd:
            // APUs are called "AMD Radeon(TM) Graphics" or "Radeon 780M Graphics", cards have a model like RX 7600
            if (nameHas(adapter.name, " RX ") || nameHas(adapter.name, "RX ") || nameHas(adapter.name, " PRO ") ||
                nameHas(adapter.name, "Radeon VII") || nameHas(adapter.name, "FirePro") || nameHas(adapter.name, "Radeon R9") ||
                nameHas(adapter.name, "Radeon HD"))
                return AdapterKind::Discrete;
            if (nameHas(adapter.name, "Graphics"))
                return AdapterKind::Integrated;
            return adapter.dedicatedVideoMemory >= OneGiB ? AdapterKind::Discrete : AdapterKind::Integrated;
        case GpuVendor::Unknown:
        case GpuVendor::Other:
            break;
    }
    return adapter.dedicatedVideoMemory >= OneGiB ? AdapterKind::Discrete : AdapterKind::Integrated;
}

GpuTopology analyzeAdapters(const QList<GpuAdapter>& adapters)
{
    GpuTopology topology;
    topology.adapters = adapters;
    for (const GpuAdapter& adapter : adapters) {
        switch (classifyAdapter(adapter)) {
            case AdapterKind::Integrated:
                ++topology.integrated;
                if (topology.integratedVendor == GpuVendor::Unknown)
                    topology.integratedVendor = gpuVendorFromPci(adapter.vendorId);
                break;
            case AdapterKind::Discrete:
                ++topology.discrete;
                if (topology.discreteVendor == GpuVendor::Unknown) {
                    topology.discreteVendor = gpuVendorFromPci(adapter.vendorId);
                    topology.discreteName = adapter.name;
                }
                break;
            case AdapterKind::Software:
                ++topology.software;
                break;
        }
    }
    topology.hybrid = topology.integrated > 0 && topology.discrete > 0;
    return topology;
}

#ifdef Q_OS_WIN

QList<GpuAdapter> DxgiAdapters::adapters()
{
    QList<GpuAdapter> out;
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) || !factory)
        return out;
    for (UINT index = 0;; ++index) {
        IDXGIAdapter1* adapter = nullptr;
        if (factory->EnumAdapters1(index, &adapter) == DXGI_ERROR_NOT_FOUND || !adapter)
            break;
        DXGI_ADAPTER_DESC1 desc = {};
        if (SUCCEEDED(adapter->GetDesc1(&desc))) {
            GpuAdapter entry;
            entry.name = QString::fromWCharArray(desc.Description);
            entry.vendorId = desc.VendorId;
            entry.deviceId = desc.DeviceId;
            entry.dedicatedVideoMemory = desc.DedicatedVideoMemory;
            entry.sharedSystemMemory = desc.SharedSystemMemory;
            entry.software = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
            entry.luid = (static_cast<quint64>(static_cast<quint32>(desc.AdapterLuid.HighPart)) << 32) | desc.AdapterLuid.LowPart;
            LARGE_INTEGER driver = {};
            if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver)) && driver.QuadPart != 0) {
                const QString version = QStringLiteral("%1.%2.%3.%4")
                                            .arg(HIWORD(driver.HighPart))
                                            .arg(LOWORD(driver.HighPart))
                                            .arg(HIWORD(driver.LowPart))
                                            .arg(LOWORD(driver.LowPart), 4, 10, QLatin1Char('0'));
                entry.driver = driverName(entry.vendorId, version);
            }
            out.append(entry);
        }
        adapter->Release();
    }
    factory->Release();
    return out;
}

#else

QList<GpuAdapter> DxgiAdapters::adapters()
{
    return {};
}

#endif

}  // namespace Runtime
