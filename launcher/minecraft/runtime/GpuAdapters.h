// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  Which graphics adapters the PC has, and whether it is a hybrid system
 *  (an integrated GPU next to a discrete one, the usual gaming laptop). The
 *  list comes through an interface; DxgiAdapters asks Windows, StaticAdapters
 *  holds a fixed list for tests.
 *
 *  DXGI does not say "integrated", so classifyAdapter() works it out from the
 *  vendor, the name and the dedicated memory. It is a best effort and says so:
 *  the one thing that depends on it, asking Windows for the fast GPU, is also
 *  something a person can undo.
 */
#pragma once

#include <QList>
#include <QString>

#include "minecraft/runtime/RuntimeTypes.h"

namespace Runtime {

struct GpuAdapter {
    QString name;
    quint32 vendorId = 0;
    quint32 deviceId = 0;
    quint64 dedicatedVideoMemory = 0;
    quint64 sharedSystemMemory = 0;
    /** DXGI's software flag, set for WARP */
    bool software = false;
    /** Windows' own number for it, which changes with every start of the PC: to match what a process draws on. */
    quint64 luid = 0;
    /** The driver, the way its maker writes it ("560.94" for NVIDIA). Empty when Windows does not say. */
    QString driver;
};

class AdapterEnumerator {
   public:
    virtual ~AdapterEnumerator() = default;
    virtual QList<GpuAdapter> adapters() = 0;
};

/** Windows' number for a driver as the maker of the card writes it: 32.0.15.6094 is NVIDIA's 560.94. */
QString driverName(quint32 vendorId, const QString& version);

/** A fixed list. */
class StaticAdapters : public AdapterEnumerator {
   public:
    explicit StaticAdapters(const QList<GpuAdapter>& list) : m_list(list) {}
    QList<GpuAdapter> adapters() override { return m_list; }

   private:
    QList<GpuAdapter> m_list;
};

/** Asks Windows through DXGI. Creates no window. Empty on other systems or when DXGI is not there. */
class DxgiAdapters : public AdapterEnumerator {
   public:
    QList<GpuAdapter> adapters() override;
};

enum class AdapterKind {
    Integrated,
    Discrete,
    Software,  // Microsoft Basic Render Driver, WARP: no real GPU
};

AdapterKind classifyAdapter(const GpuAdapter& adapter);

struct GpuTopology {
    QList<GpuAdapter> adapters;
    int integrated = 0;
    int discrete = 0;
    int software = 0;
    /** An integrated and a discrete GPU side by side. */
    bool hybrid = false;
    /** The first real discrete adapter, if any. */
    GpuVendor discreteVendor = GpuVendor::Unknown;
    GpuVendor integratedVendor = GpuVendor::Unknown;
    QString discreteName;

    /** The vendor of the GPU the game will most likely run on: the discrete one if there is one, else the integrated one. */
    GpuVendor primaryVendor() const { return discrete > 0 ? discreteVendor : integratedVendor; }
};

GpuTopology analyzeAdapters(const QList<GpuAdapter>& adapters);

}  // namespace Runtime
