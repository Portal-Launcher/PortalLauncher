// SPDX-License-Identifier: GPL-3.0-only
#include "PcParts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <vector>

#include "HardwareInfo.h"
#include "minecraft/runtime/GpuAdapters.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <pdh.h>
#include <pdhmsg.h>
#endif

namespace PortalAccount {

namespace {

QString firstLineWith(const QString& path, const QString& start)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    // Files of /proc have no size, so they are read up to a limit rather than to their end.
    for (const QString& line : QString::fromUtf8(file.read(64 * 1024)).split(QLatin1Char('\n'))) {
        if (line.startsWith(start))
            return line.mid(start.size()).trimmed();
    }
    return {};
}

// "0x10de" in a file of its own, as /sys has it.
int hexIn(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return -1;
    bool ok = false;
    const int value = QString::fromLatin1(file.read(32)).trimmed().toInt(&ok, 16);
    return ok ? value : -1;
}

QString hex(int value, int digits)
{
    return QStringLiteral("%1").arg(value, digits, 16, QLatin1Char('0'));
}

// AMD's own list: "73BF,	C1,	AMD Radeon RX 6800 XT", by device and revision.
QString fromAmdList(const QStringList& lists, int device, int revision)
{
    for (const QString& path : lists) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        while (!file.atEnd()) {
            const QStringList parts = QString::fromUtf8(file.readLine()).split(QLatin1Char(','));
            if (parts.size() < 3)
                continue;
            bool known = false;
            bool revised = false;
            if (parts.at(0).trimmed().toInt(&known, 16) == device && known && parts.at(1).trimmed().toInt(&revised, 16) == revision && revised)
                return parts.mid(2).join(QLatin1Char(',')).trimmed();
        }
    }
    return {};
}

// The list of every PCI device: a maker's number at the start of a line, its devices below it after a tab, as
// "2206  GA102 [GeForce RTX 3080]". The name in brackets is the one on the box.
QString fromPciList(const QStringList& lists, int vendor, int device)
{
    const QString maker = hex(vendor, 4) + QLatin1Char(' ');
    const QString wanted = QLatin1Char('\t') + hex(device, 4) + QLatin1Char(' ');
    for (const QString& path : lists) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        bool here = false;
        while (!file.atEnd()) {
            const QString line = QString::fromUtf8(file.readLine());
            if (line.startsWith(QLatin1Char('#')) || line.trimmed().isEmpty())
                continue;
            if (!line.startsWith(QLatin1Char('\t'))) {
                if (here)
                    break;
                here = line.startsWith(maker);
                continue;
            }
            if (!here || !line.startsWith(wanted))
                continue;
            const QString text = line.mid(wanted.size()).trimmed();
            const qsizetype open = text.lastIndexOf(QLatin1Char('['));
            const QString name = open >= 0 && text.endsWith(QLatin1Char(']')) ? text.mid(open + 1, text.size() - open - 2) : text;
            // One number for several cards ("Radeon RX 470/480/570"): which of them it is, nobody can say.
            if (name.contains(QLatin1Char('/')))
                return {};
            // Without brackets it is a code name, except for the graphics in Intel's processors.
            if (open < 0 && !name.contains(QLatin1String("Graphics")))
                return {};
            return name;
        }
    }
    return {};
}

QString makerOf(int vendor)
{
    switch (vendor) {
        case 0x10de:
            return QStringLiteral("NVIDIA ");
        case 0x1002:
        case 0x1022:
            return QStringLiteral("AMD ");
        case 0x8086:
            return QStringLiteral("Intel ");
        default:
            return {};
    }
}

}  // namespace

QString plainPart(const QString& raw)
{
    static const QRegularExpression marks(QStringLiteral("\\((?:R|TM|C|SM)\\)|[\\x{00AE}\\x{2122}\\x{00A9}]"),
                                          QRegularExpression::CaseInsensitiveOption);
    // Everything from here on is a clock speed, the graphics inside a processor, or how a driver says hello.
    static const QRegularExpression after(QStringLiteral("\\s*(?:@|/PCIe|/SSE|\\bwith (?:Radeon|AMD|Intel|Iris|UHD|HD)\\b|\\s-\\s+Qualcomm\\b).*$"),
                                          QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression words(
        QStringLiteral("\\b\\d+(?:st|nd|rd|th) Gen\\b|\\b(?:\\d+|Two|Three|Four|Six|Eight|Ten|Twelve|Sixteen|Dual|Triple|Quad|Hexa|Octa)[- ]Cores?\\b|"
                       "\\b(?:CPU|APU|Processor)\\b|\\bSeries\\s*$"),
        QRegularExpression::CaseInsensitiveOption);
    QString name = raw;
    name.remove(marks);
    name.replace(QLatin1String("Advanced Micro Devices, Inc."), QLatin1String("AMD"));
    name.replace(QLatin1String("NVIDIA Corporation"), QLatin1String("NVIDIA"));
    name.replace(QLatin1String("Intel Corporation"), QLatin1String("Intel"));
    name.remove(after);
    name.remove(words);
    name = name.simplified();
    if (name.startsWith(QLatin1String("Radeon")) || name.startsWith(QLatin1String("Ryzen")))
        name.prepend(QLatin1String("AMD "));
    else if (name.startsWith(QLatin1String("GeForce")) || name.startsWith(QLatin1String("Quadro")))
        name.prepend(QLatin1String("NVIDIA "));

    // The same rule the service has (partName): a name by a maker of such parts, with nothing in it that could be a
    // serial number or an address.
    static const QRegularExpression shape(QStringLiteral("^[A-Za-z][A-Za-z0-9 .+()/-]{2,59}$"));
    static const QRegularExpression number(QStringLiteral("\\d{6}|[0-9a-f]{12}|(?:[0-9a-f]{2}-){3}"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression maker(
        QStringLiteral("^(?:AMD|ATI|Intel|Pentium|Celeron|Core|NVIDIA|Apple|Qualcomm|Snapdragon|Adreno|ARM|Cortex|Neoverse|Ampere|Mali|Broadcom|"
                       "VideoCore|VIA|Zhaoxin|Hygon|Loongson|MediaTek|Rockchip|Samsung|Imagination|PowerVR|Moore Threads|Matrox|S3|VMware|"
                       "VirtualBox|Virtio|Red Hat|QEMU|Parallels|Microsoft)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    return shape.match(name).hasMatch() && !number.match(name).hasMatch() && maker.match(name).hasMatch() ? name : QString();
}

QList<GraphicsCard> cardsOfLinux(const QString& sys, const QString& proc, const QStringList& amdLists, const QStringList& pciLists)
{
    QList<GraphicsCard> out;
    const QDir devices(QDir(sys).filePath(QStringLiteral("bus/pci/devices")));
    for (const QString& slot : devices.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QDir one(devices.filePath(slot));
        // 0x03xxxx is a display controller
        if ((hexIn(one.filePath(QStringLiteral("class"))) >> 16) != 0x03)
            continue;
        const int vendor = hexIn(one.filePath(QStringLiteral("vendor")));
        const int device = hexIn(one.filePath(QStringLiteral("device")));
        QString name;
        if (vendor == 0x10de)
            name = firstLineWith(QDir(proc).filePath(QStringLiteral("driver/nvidia/gpus/%1/information").arg(slot)), QStringLiteral("Model:"));
        else if (vendor == 0x1002)
            name = fromAmdList(amdLists, device, hexIn(one.filePath(QStringLiteral("revision"))));
        if (name.isEmpty()) {
            name = fromPciList(pciLists, vendor, device);
            if (!name.isEmpty() && !name.startsWith(makerOf(vendor)))
                name.prepend(makerOf(vendor));
        }
        out.append({ plainPart(name), slot });
    }
    return out;
}

QString adapterOf(const QString& instance)
{
    static const QRegularExpression luid(QStringLiteral("_luid_0x([0-9a-f]{1,8})_0x([0-9a-f]{1,8})(?:_|$)"), QRegularExpression::CaseInsensitiveOption);
    const auto match = luid.match(instance);
    if (!match.hasMatch())
        return {};
    return QString::number((match.captured(1).toULongLong(nullptr, 16) << 32) | match.captured(2).toULongLong(nullptr, 16), 16);
}

PcParts partsOfThisPc()
{
    PcParts out;
    out.cpu = plainPart(HardwareInfo::cpuInfo());
#if defined(Q_OS_WIN)
    Runtime::DxgiAdapters adapters;
    QSet<QString> seen;
    for (const Runtime::GpuAdapter& one : adapters.adapters()) {
        const QString at = QString::number(one.luid, 16);
        if (Runtime::classifyAdapter(one) == Runtime::AdapterKind::Software || seen.contains(at))
            continue;
        seen.insert(at);
        out.cards.append({ plainPart(one.name), at });
    }
#elif defined(Q_OS_LINUX)
    out.cards = cardsOfLinux(QStringLiteral("/sys"), QStringLiteral("/proc"),
                             { QStringLiteral("/usr/share/libdrm/amdgpu.ids"), QStringLiteral("/run/host/usr/share/libdrm/amdgpu.ids") },
                             { QStringLiteral("/usr/share/hwdata/pci.ids"), QStringLiteral("/usr/share/misc/pci.ids"),
                               QStringLiteral("/run/host/usr/share/hwdata/pci.ids"), QStringLiteral("/run/host/usr/share/misc/pci.ids") });
#else
    for (QString name : HardwareInfo::gpuInfo()) {
        name = plainPart(name.remove(QStringLiteral("GPU:")).trimmed());
        if (!name.isEmpty())
            out.cards.append({ name, {} });
    }
#endif
    return out;
}

#if defined(Q_OS_WIN)

namespace {

// Where the process has its graphics memory: Windows counts it for each process and adapter (since Windows 10 1709).
QString adapterWithMost(qint64 pid)
{
    PDH_HQUERY query = nullptr;
    if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS)
        return {};
    QString out;
    PDH_HCOUNTER counter = nullptr;
    const std::wstring path = QStringLiteral("\\GPU Process Memory(pid_%1_*)\\Total Committed").arg(pid).toStdWString();
    if (PdhAddEnglishCounterW(query, path.c_str(), 0, &counter) == ERROR_SUCCESS && PdhCollectQueryData(query) == ERROR_SUCCESS) {
        DWORD bytes = 0;
        DWORD count = 0;
        if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &bytes, &count, nullptr) == static_cast<PDH_STATUS>(PDH_MORE_DATA) && bytes > 0) {
            std::vector<char> buffer(bytes);
            auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
            if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &bytes, &count, items) == ERROR_SUCCESS) {
                // A game that draws has far more than this; the card that only shows its window has less.
                LONGLONG most = 64LL * 1024 * 1024;
                for (DWORD i = 0; i < count; ++i) {
                    if (items[i].FmtValue.CStatus <= PDH_CSTATUS_NEW_DATA && items[i].FmtValue.largeValue > most) {
                        most = items[i].FmtValue.largeValue;
                        out = adapterOf(QString::fromWCharArray(items[i].szName));
                    }
                }
            }
        }
    }
    PdhCloseQuery(query);
    return out;
}

}  // namespace

#elif defined(Q_OS_LINUX)

namespace {

// The cards the process has open: /dev/dri/renderD129, or /dev/nvidia0 with NVIDIA's own driver.
QSet<QString> slotsOpen(qint64 pid)
{
    QSet<QString> out;
    static const QRegularExpression node(QStringLiteral("^/dev/dri/((?:renderD|card)\\d+)$"));
    static const QRegularExpression nvidia(QStringLiteral("^/dev/nvidia(\\d+)$"));
    QHash<QString, QString> minors;
    const QDir gpus(QStringLiteral("/proc/driver/nvidia/gpus"));
    for (const QString& slot : gpus.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        minors.insert(firstLineWith(gpus.filePath(slot + QStringLiteral("/information")), QStringLiteral("Device Minor:")), slot);
    const QDir open(QStringLiteral("/proc/%1/fd").arg(pid));
    for (const QFileInfo& file : open.entryInfoList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot)) {
        const QString target = file.symLinkTarget();
        if (const auto match = node.match(target); match.hasMatch())
            out.insert(QFileInfo(QFileInfo(QStringLiteral("/sys/class/drm/%1/device").arg(match.captured(1))).canonicalFilePath()).fileName());
        else if (const auto own = nvidia.match(target); own.hasMatch())
            out.insert(minors.value(own.captured(1)));
    }
    out.remove(QString());
    return out;
}

}  // namespace

#endif

QString cardOfGame(qint64 pid, const QList<GraphicsCard>& cards)
{
    if (cards.size() == 1)
        return cards.first().name;
    if (cards.isEmpty() || pid <= 0)
        return {};
    QString at;
#if defined(Q_OS_WIN)
    at = adapterWithMost(pid);
#elif defined(Q_OS_LINUX)
    const QSet<QString> open = slotsOpen(pid);
    if (open.size() == 1)
        at = *open.constBegin();
#endif
    if (!at.isEmpty()) {
        for (const GraphicsCard& card : cards) {
            if (card.at == at)
                return card.name;
        }
    }
    return {};
}

}  // namespace PortalAccount
