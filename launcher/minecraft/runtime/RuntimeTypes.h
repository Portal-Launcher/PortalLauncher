// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  Small types every piece of the runtime shares: which loader an instance
 *  uses, which GPU vendor the PC has.
 */
#pragma once

#include <QString>
#include <QStringList>

#include <optional>

namespace Runtime {

enum class Loader {
    Vanilla,
    Fabric,
    Quilt,
    Forge,
    NeoForge,
};

/** The lower case id used in JSON and in Modrinth's loader lists: "fabric", "neoforge", ... */
QString loaderId(Loader loader);
QString loaderName(Loader loader);
std::optional<Loader> loaderFromId(const QString& id);

/**
 * The Modrinth loader categories whose files can run on this loader, best match
 * first. Quilt runs Fabric mods. NeoForge on 1.20.1 still accepts Forge mods,
 * later NeoForge versions do not. Vanilla gets none.
 */
QStringList compatibleLoaderIds(Loader loader, const QString& minecraftVersion);

enum class GpuVendor {
    Unknown,
    Nvidia,
    Amd,
    Intel,
    Other,
};

QString gpuVendorId(GpuVendor vendor);
std::optional<GpuVendor> gpuVendorFromId(const QString& id);
/** PCI vendor ids as DXGI reports them: 0x10DE, 0x1002 and 0x1022, 0x8086. */
GpuVendor gpuVendorFromPci(quint32 pciVendorId);
/** A driver or product string such as "NVIDIA GeForce RTX 4060 Laptop GPU". */
GpuVendor gpuVendorFromName(const QString& name);

/** "1536 MB" below 1 GB, "6 GB" or "6.5 GB" above, for explanations a person reads. */
QString formatMiB(qint64 mib);

}  // namespace Runtime
