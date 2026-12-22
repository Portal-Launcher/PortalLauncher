// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "onboarding/Hardware.h"

// The name setup shows for the graphics card, from what each system says about it.
class HardwareTest : public QObject {
    Q_OBJECT

   private slots:
    void namesTheCard_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("name");
        QTest::newRow("nvidia") << "GPU: NVIDIA Corporation GA106M [GeForce RTX 3060 Mobile / Max-Q] (rev a1); Lenovo Device 3a47 (driver in use: nvidia; drivers available: nouveau, nvidia)"
                                << "NVIDIA GeForce RTX 3060 Mobile / Max-Q";
        QTest::newRow("amd") << "GPU: Advanced Micro Devices, Inc. [AMD/ATI] Ellesmere [Radeon RX 470/480] (rev e7); Sapphire Technology Limited Radeon RX 580 Pulse 4GB (driver in use: amdgpu; drivers available: amdgpu)"
                             << "AMD Radeon RX 470/480";
        QTest::newRow("intel without brackets") << "GPU: Intel Corporation UHD Graphics 620 (rev 07); Dell Device 0817 (driver in use: i915; drivers available: i915)"
                                                << "Intel UHD Graphics 620";
        QTest::newRow("a machine in a machine") << "GPU: Red Hat, Inc. Virtio 1.0 GPU (rev 01); Red Hat, Inc. Device 1100 (driver in use: virtio-pci; drivers available: NONE)"
                                                << "Red Hat, Inc. Virtio 1.0 GPU";
        QTest::newRow("a Mac") << "GPU: Apple M2" << "Apple M2";
        QTest::newRow("Windows' own words") << "NVIDIA GeForce RTX 3080" << "NVIDIA GeForce RTX 3080";
    }

    void namesTheCard()
    {
        QFETCH(QString, line);
        QTEST(Onboarding::cardName(line), "name");
    }
};

QTEST_GUILESS_MAIN(HardwareTest)

#include "Hardware_test.moc"
