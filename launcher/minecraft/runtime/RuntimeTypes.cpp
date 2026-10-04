// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/RuntimeTypes.h"

#include "minecraft/runtime/McVersion.h"

namespace Runtime {

QString loaderId(Loader loader)
{
    switch (loader) {
        case Loader::Vanilla:
            return QStringLiteral("vanilla");
        case Loader::Fabric:
            return QStringLiteral("fabric");
        case Loader::Quilt:
            return QStringLiteral("quilt");
        case Loader::Forge:
            return QStringLiteral("forge");
        case Loader::NeoForge:
            return QStringLiteral("neoforge");
    }
    return QStringLiteral("vanilla");
}

QString loaderName(Loader loader)
{
    switch (loader) {
        case Loader::Vanilla:
            return QStringLiteral("Vanilla");
        case Loader::Fabric:
            return QStringLiteral("Fabric");
        case Loader::Quilt:
            return QStringLiteral("Quilt");
        case Loader::Forge:
            return QStringLiteral("Forge");
        case Loader::NeoForge:
            return QStringLiteral("NeoForge");
    }
    return QStringLiteral("Vanilla");
}

std::optional<Loader> loaderFromId(const QString& id)
{
    const QString lower = id.trimmed().toLower();
    for (Loader loader : { Loader::Vanilla, Loader::Fabric, Loader::Quilt, Loader::Forge, Loader::NeoForge }) {
        if (loaderId(loader) == lower)
            return loader;
    }
    return std::nullopt;
}

QStringList compatibleLoaderIds(Loader loader, const QString& minecraftVersion)
{
    switch (loader) {
        case Loader::Vanilla:
            return {};
        case Loader::Fabric:
            return { QStringLiteral("fabric") };
        case Loader::Quilt:
            return { QStringLiteral("quilt"), QStringLiteral("fabric") };
        case Loader::Forge:
            return { QStringLiteral("forge") };
        case Loader::NeoForge:
            // NeoForge 47.x for 1.20.1 is still the Forge API underneath
            if (McVersion::parse(minecraftVersion) == McVersion::parse(QStringLiteral("1.20.1")))
                return { QStringLiteral("neoforge"), QStringLiteral("forge") };
            return { QStringLiteral("neoforge") };
    }
    return {};
}

QString gpuVendorId(GpuVendor vendor)
{
    switch (vendor) {
        case GpuVendor::Unknown:
            return QStringLiteral("unknown");
        case GpuVendor::Nvidia:
            return QStringLiteral("nvidia");
        case GpuVendor::Amd:
            return QStringLiteral("amd");
        case GpuVendor::Intel:
            return QStringLiteral("intel");
        case GpuVendor::Other:
            return QStringLiteral("other");
    }
    return QStringLiteral("unknown");
}

std::optional<GpuVendor> gpuVendorFromId(const QString& id)
{
    const QString lower = id.trimmed().toLower();
    for (GpuVendor vendor : { GpuVendor::Unknown, GpuVendor::Nvidia, GpuVendor::Amd, GpuVendor::Intel, GpuVendor::Other }) {
        if (gpuVendorId(vendor) == lower)
            return vendor;
    }
    return std::nullopt;
}

GpuVendor gpuVendorFromPci(quint32 pciVendorId)
{
    switch (pciVendorId) {
        case 0x10DE:
            return GpuVendor::Nvidia;
        case 0x1002:
        case 0x1022:
            return GpuVendor::Amd;
        case 0x8086:
            return GpuVendor::Intel;
        case 0:
            return GpuVendor::Unknown;
        default:
            return GpuVendor::Other;
    }
}

GpuVendor gpuVendorFromName(const QString& name)
{
    const QString lower = name.toLower();
    if (lower.isEmpty())
        return GpuVendor::Unknown;
    if (lower.contains(QLatin1String("nvidia")) || lower.contains(QLatin1String("geforce")) || lower.contains(QLatin1String("quadro")))
        return GpuVendor::Nvidia;
    if (lower.contains(QLatin1String("amd")) || lower.contains(QLatin1String("radeon")) || lower.contains(QLatin1String("ati ")))
        return GpuVendor::Amd;
    if (lower.contains(QLatin1String("intel")) || lower.contains(QLatin1String("uhd graphics")) || lower.contains(QLatin1String("iris")) ||
        lower.contains(QLatin1String("arc ")))
        return GpuVendor::Intel;
    return GpuVendor::Other;
}

QString formatMiB(qint64 mib)
{
    if (mib < 1024)
        return QStringLiteral("%1 MB").arg(mib);
    const double gib = static_cast<double>(mib) / 1024.0;
    // 6 GB, 6.5 GB, 6.3 GB: one decimal is enough for a person
    QString text = QString::number(gib, 'f', 1);
    if (text.endsWith(QLatin1String(".0")))
        text.chop(2);
    return text + QStringLiteral(" GB");
}

}  // namespace Runtime
