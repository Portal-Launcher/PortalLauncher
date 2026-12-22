// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// What the processor and the graphics cards of this PC are called, for somebody who helps make Portal better and said
// yes to words that name them. A plain name and nothing else: no serial number, no address, no driver, no name of the
// PC or of a person. A part nobody can name stays unnamed.
namespace PortalAccount {

struct GraphicsCard {
    QString name;
    // Where the system has it, to tell which one a game runs on. Used on this PC only and never sent.
    QString at;
};

struct PcParts {
    QString cpu;
    QList<GraphicsCard> cards;
};

// "AMD Ryzen 7 5800X" out of "AMD Ryzen 7 5800X 8-Core Processor", "NVIDIA GeForce RTX 3080" out of what a driver
// calls it. Empty for anything that is not the name of a part by a maker Portal knows.
QString plainPart(const QString& raw);

// Asks the system, which takes a moment: on a worker.
PcParts partsOfThisPc();

// The card the game with this process ID draws on, by its name; empty when the system does not say, or when it uses
// several. With one card there is nothing to ask. On a worker, once the game has been up for a while.
QString cardOfGame(qint64 pid, const QList<GraphicsCard>& cards);

// The pieces of the two above that read files or text, for the tests.
// Linux: the PCI devices under `sys` (/sys), named from `proc` (/proc) for NVIDIA's own driver, then from the lists
// of names a system comes with (amdgpu.ids, pci.ids).
QList<GraphicsCard> cardsOfLinux(const QString& sys, const QString& proc, const QStringList& amdLists, const QStringList& pciLists);
// Windows: the adapter in a performance counter's instance, "pid_4_luid_0x00000000_0x0000E4F5_phys_0", as DXGI has it.
QString adapterOf(const QString& instance);

}  // namespace PortalAccount
