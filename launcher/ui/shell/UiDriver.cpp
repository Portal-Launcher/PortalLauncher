// SPDX-License-Identifier: GPL-3.0-only
#include "UiDriver.h"

#include "UiHeap.h"
#include "ShellSleep.h"

#include "Application.h"
#include "InstanceList.h"
#include "minecraft/MinecraftInstance.h"
#include "translations/TranslationsModel.h"
#include "ui/classic/SkinHistoryDialog.h"
#include "ui/shell/ChatBackend.h"
#include "ui/shell/ShellWindow.h"

#include <QAbstractNativeEventFilter>
#include <QAction>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QGuiApplication>
#include <QMutexLocker>
#include <QJsonDocument>
#include <QKeySequence>
#include <QPoint>
#include <QQmlDebuggingEnabler>
#include <QQmlContext>
#include <QUrl>
#include <private/qqmldata_p.h>
#include <private/qquickitem_p.h>
#include <private/qquickwindow_p.h>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QWidget>
#include <QApplication>
#include <QtTest/qtestkeyboard.h>
#include <QtTest/qtestmouse.h>
#include <QtCore/private/qhooks_p.h>
#include <qpa/qwindowsysteminterface.h>
#include <QDateTime>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h, which they need.
#include <dbghelp.h>
#include <psapi.h>
#include <tlhelp32.h>
#pragma comment(lib, "dbghelp.lib")
#endif

namespace Portal {

namespace {

// Widgets that open during a scripted run are rendered but never put on the screen.
class WidgetGuard : public QObject {
   public:
    using QObject::QObject;

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        // Polish comes before the window is created, which is the last moment this attribute counts.
        if (event->type() == QEvent::Polish && watched->isWidgetType()) {
            auto* widget = static_cast<QWidget*>(watched);
            if (widget->isWindow() && !widget->testAttribute(Qt::WA_DontShowOnScreen)) {
                widget->setAttribute(Qt::WA_DontShowOnScreen);
                qWarning() << "UI driver: kept a widget window off the screen:" << widget->metaObject()->className();
            }
        }
        return QObject::eventFilter(watched, event);
    }
};

// Milliseconds since the operating system created this process.
qint64 processAgeMs()
{
#ifdef Q_OS_WIN
    FILETIME created{};
    FILETIME exited{};
    FILETIME kernel{};
    FILETIME user{};
    FILETIME now{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return 0;
    GetSystemTimePreciseAsFileTime(&now);
    ULARGE_INTEGER a;
    ULARGE_INTEGER b;
    a.LowPart = created.dwLowDateTime;
    a.HighPart = created.dwHighDateTime;
    b.LowPart = now.dwLowDateTime;
    b.HighPart = now.dwHighDateTime;
    return static_cast<qint64>((b.QuadPart - a.QuadPart) / 10000);  // 100 ns units
#else
    return 0;
#endif
}

std::atomic<bool> g_finished{ false };

// Every QObject made and let go, through the hooks Qt keeps for tools like this one. A count
// says what a click built whatever else the machine is doing, which a frame time does not.
std::atomic<qint64> g_made{ 0 };
std::atomic<qint64> g_gone{ 0 };
QHooks::AddQObjectCallback g_nextMade = nullptr;
QHooks::RemoveQObjectCallback g_nextGone = nullptr;

// While a "trace" step runs, where each object on the window's thread was made: the native
// stack above its constructor, and, for one still there when the step ends, the QML file
// whose component made it. Nothing is asked of the script engine while an object is being
// made: doing that from inside the constructor brought the engine down.
std::atomic<bool> g_tracing{ false };
struct Origin {
    QObject* object = nullptr;
    void* frames[24];
    unsigned short count = 0;
};
QMutex g_originLock;
std::vector<Origin> g_origins;
QSet<QObject*> g_traced;

void noteOrigin(QObject* object)
{
    Origin origin;
    origin.object = object;
#ifdef Q_OS_WIN
    origin.count = RtlCaptureStackBackTrace(2, 24, origin.frames, nullptr);
#endif
    QMutexLocker lock(&g_originLock);
    if (g_origins.size() < 200000) {
        g_origins.push_back(origin);
        g_traced.insert(object);
    }
}

// With PORTAL_UI_ALLOBJECTS, every live object, so a run can count them by kind and by owner.
std::atomic<bool> g_trackAll{ false };
QMutex g_allLock;
QSet<QObject*> g_all;

void objectMade(QObject* object)
{
    g_made.fetch_add(1, std::memory_order_relaxed);
    if (g_trackAll.load(std::memory_order_relaxed)) {
        QMutexLocker lock(&g_allLock);
        g_all.insert(object);
    }
    if (g_tracing.load(std::memory_order_relaxed) && QThread::isMainThread())
        noteOrigin(object);
    if (g_nextMade)
        g_nextMade(object);
}

void objectGone(QObject* object)
{
    g_gone.fetch_add(1, std::memory_order_relaxed);
    if (g_trackAll.load(std::memory_order_relaxed)) {
        QMutexLocker lock(&g_allLock);
        g_all.remove(object);
    }
    // From any thread: an object made on the window's thread can be handed to another and end there.
    if (g_tracing.load(std::memory_order_relaxed)) {
        QMutexLocker lock(&g_originLock);
        g_traced.remove(object);
    }
    if (g_nextGone)
        g_nextGone(object);
}

void countObjects()
{
    static bool counting = false;
    if (counting)
        return;
    counting = true;
    g_trackAll = !qEnvironmentVariableIsEmpty("PORTAL_UI_ALLOBJECTS");
    // With PORTAL_UI_ORIGINS the trace runs from the very start, so a "wakes" step can say where a timer was made.
    g_tracing = !qEnvironmentVariableIsEmpty("PORTAL_UI_ORIGINS");
    g_nextMade =reinterpret_cast<QHooks::AddQObjectCallback>(qtHookData[QHooks::AddQObject]);
    g_nextGone = reinterpret_cast<QHooks::RemoveQObjectCallback>(qtHookData[QHooks::RemoveQObject]);
    qtHookData[QHooks::AddQObject] = reinterpret_cast<quintptr>(&objectMade);
    qtHookData[QHooks::RemoveQObject] = reinterpret_cast<quintptr>(&objectGone);
}

#ifdef Q_OS_WIN
double milliseconds(const FILETIME& time)
{
    ULARGE_INTEGER value;
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    return static_cast<double>(value.QuadPart) / 10000.0;
}

double threadCpuMs(HANDLE thread)
{
    FILETIME created{};
    FILETIME exited{};
    FILETIME kernel{};
    FILETIME user{};
    if (!thread || !GetThreadTimes(thread, &created, &exited, &kernel, &user))
        return 0;
    return milliseconds(kernel) + milliseconds(user);
}
#endif

double processCpuMs()
{
#ifdef Q_OS_WIN
    FILETIME created{};
    FILETIME exited{};
    FILETIME kernel{};
    FILETIME user{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return 0;
    return milliseconds(kernel) + milliseconds(user);
#else
    return 0;
#endif
}

// "HomeQuickRow_QMLTYPE_12" and "HomeQuickRow_QML_3" are the same kind of thing.
QString kindOf(const QObject* object)
{
    static const QRegularExpression made(QStringLiteral("_QML(TYPE)?_\\d+$"));
    return QString::fromLatin1(object->metaObject()->className()).remove(made);
}

#ifdef Q_OS_WIN
// A return address as module!function, or module+offset where there is no name for it
// (the launcher's own code carries no symbols in a release build).
QString frameName(void* address)
{
    static bool ready = false;
    const HANDLE process = GetCurrentProcess();
    if (!ready) {
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        SymInitialize(process, nullptr, TRUE);
        ready = true;
    }
    char path[MAX_PATH] = "?";
    HMODULE module = nullptr;
    DWORD64 base = 0;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCSTR>(address), &module) &&
        module) {
        GetModuleFileNameA(module, path, MAX_PATH);
        base = reinterpret_cast<DWORD64>(module);
    }
    const char* file = strrchr(path, '\\');
    const QString name = QFileInfo(QString::fromLocal8Bit(file ? file + 1 : path)).completeBaseName();
    alignas(SYMBOL_INFOW) char buffer[sizeof(SYMBOL_INFOW) + 256 * sizeof(wchar_t)] = {};
    auto* symbol = reinterpret_cast<SYMBOL_INFOW*>(buffer);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFOW);
    symbol->MaxNameLen = 255;
    DWORD64 displacement = 0;
    if (SymFromAddrW(process, reinterpret_cast<DWORD64>(address), &displacement, symbol))
        return name + QLatin1Char('!') + QString::fromWCharArray(symbol->Name);
    return name + QStringLiteral("+0x") + QString::number(reinterpret_cast<DWORD64>(address) - base, 16);
}
#endif

// What the trace saw, the most common places first.
QJsonArray origins(int top)
{
    std::vector<Origin> taken;
    QSet<QObject*> alive;
    {
        QMutexLocker lock(&g_originLock);
        taken.swap(g_origins);
        alive.swap(g_traced);
    }
    // A constructor on the way down only says that an object was made, not who made it.
    static const QRegularExpression constructor(QStringLiteral("!(\\w+)::\\1$"));
    QHash<void*, QString> names;
    QHash<QString, int> counts;
    for (const Origin& origin : taken) {
        QStringList parts;
#ifdef Q_OS_WIN
        // Qt Core's own frames (the object, its private part, a timer) say nothing about the caller.
        for (int i = 0; i < origin.count && parts.size() < 5; i++) {
            auto known = names.constFind(origin.frames[i]);
            const QString name = known != names.cend() ? *known : *names.insert(origin.frames[i], frameName(origin.frames[i]));
            if (!constructor.match(name).hasMatch() && !name.startsWith(QLatin1String("Qt6Core!")))
                parts.append(name);
        }
#endif
        // One that is still there says which QML file's component it belongs to, and what it is.
        QString made;
        if (alive.contains(origin.object)) {
            const QQmlContext* context = qmlContext(origin.object);
            const QQmlData* data = QQmlData::get(origin.object);
            QString place;
            if (context)
                place = context->baseUrl().fileName() + (data && data->lineNumber ? QLatin1Char(':') + QString::number(data->lineNumber) : QString()) + QLatin1Char(' ');
            made = place + kindOf(origin.object);
        } else {
            made = QStringLiteral("(gone again)");
        }
        counts[made + QStringLiteral(" | ") + parts.join(QStringLiteral(" < "))]++;
    }
    QList<QPair<int, QString>> sorted;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        sorted.append({ it.value(), it.key() });
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    QJsonArray out;
    for (qsizetype i = 0; i < std::min<qsizetype>(sorted.size(), top); i++)
        out.append(QJsonObject{ { "count", sorted[i].first }, { "where", sorted[i].second } });
    return out;
}

// Where a traced object was made, the nearest callers first. Nothing when it was not traced.
QString madeAt([[maybe_unused]] const QObject* object)
{
    QStringList parts;
#ifdef Q_OS_WIN
    Origin origin;
    {
        QMutexLocker lock(&g_originLock);
        // The last one: an address is used again once an object is gone.
        const auto found = std::find_if(g_origins.crbegin(), g_origins.crend(), [object](const Origin& one) { return one.object == object; });
        if (found == g_origins.crend())
            return {};
        origin = *found;
    }
    for (int i = 0; i < origin.count && parts.size() < 8; i++) {
        const QString name = frameName(origin.frames[i]);
        if (!name.startsWith(QLatin1String("Qt6Core!")))
            parts.append(name);
    }
#endif
    return parts.join(QStringLiteral(" < "));
}

// What wakes the window's thread while a "wakes" step runs: timer events by who gets them,
// queued calls and other events by kind, and the messages Windows sends.
QString whoIs(const QObject* object)
{
    if (!object)
        return QStringLiteral("?");
    QString name = kindOf(object);
    if (!object->objectName().isEmpty())
        name += QLatin1Char('"') + object->objectName() + QLatin1Char('"');
    if (const QQmlContext* context = qmlContext(object)) {
        const QQmlData* data = QQmlData::get(object);
        name += QLatin1Char(' ') + context->baseUrl().fileName() + (data && data->lineNumber ? QLatin1Char(':') + QString::number(data->lineNumber) : QString());
    } else if (object->parent()) {
        name += QStringLiteral(" in ") + kindOf(object->parent());
    } else if (const auto* timer = qobject_cast<const QTimer*>(object)) {
        // A member of its owner has no parent: whoever listens to it says whose it is.
        const QObjectList listening = QObjectPrivate::get(const_cast<QTimer*>(timer))->receiverList("timeout()");
        name += QStringLiteral(" every %1 ms").arg(timer->interval());
        for (const QObject* one : listening)
            name += QStringLiteral(" for ") + kindOf(one);
        if (listening.isEmpty()) {
            static QHash<const QObject*, QString> known;  // the stack is only named once, a busy timer asks often
            auto place = known.constFind(object);
            if (place == known.cend())
                place = known.insert(object, madeAt(object));
            if (!place->isEmpty())
                name += QStringLiteral(" made at ") + *place;
        }
    }
    return name;
}

class WakeCounter : public QObject, public QAbstractNativeEventFilter {
   public:
    QHash<QString, int> timers;
    QHash<int, int> events;
    QHash<unsigned, int> messages;

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (QThread::currentThread() != thread())
            return false;
        if (event->type() == QEvent::Timer)
            timers[whoIs(watched)]++;
        else
            events[int(event->type())]++;
        return false;
    }
    bool nativeEventFilter(const QByteArray& type, void* message, qintptr*) override
    {
#ifdef Q_OS_WIN
        if (type == "windows_generic_MSG" || type == "windows_dispatcher_MSG")
            messages[static_cast<MSG*>(message)->message]++;
#else
        Q_UNUSED(type)
        Q_UNUSED(message)
#endif
        return false;
    }
};

// Processor time of every thread of the process by its id, with a name for it: its own, or where it began.
QHash<quint32, QPair<double, QString>> threadTimes()
{
    QHash<quint32, QPair<double, QString>> out;
#ifdef Q_OS_WIN
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return out;
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID != GetCurrentProcessId())
            continue;
        const HANDLE thread = OpenThread(THREAD_QUERY_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID);
        if (!thread)
            continue;
        QString name;
        PWSTR description = nullptr;
        if (SUCCEEDED(GetThreadDescription(thread, &description)) && description) {
            name = QString::fromWCharArray(description);
            LocalFree(description);
        }
        if (entry.th32ThreadID == GetCurrentThreadId())
            name = QStringLiteral("gui");
        if (name.isEmpty()) {
            using QueryThread = LONG(WINAPI*)(HANDLE, int, PVOID, ULONG, PULONG);
            static const auto query = reinterpret_cast<QueryThread>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread"));
            void* start = nullptr;
            if (query && query(thread, 9, &start, sizeof(start), nullptr) == 0 && start)
                name = QStringLiteral("@") + frameName(start);
        }
        out.insert(entry.th32ThreadID, { threadCpuMs(thread), name });
        CloseHandle(thread);
    }
    CloseHandle(snapshot);
#endif
    return out;
}

// QML timers and animations that are running anywhere under `root`.
void running(QObject* root, QSet<QObject*>& seen, QJsonArray& out)
{
    if (!root || seen.contains(root))
        return;
    seen.insert(root);
    const QMetaObject* meta = root->metaObject();
    bool animation = false;
    for (const QMetaObject* m = meta; m; m = m->superClass()) {
        if (qstrcmp(m->className(), "QQuickAbstractAnimation") == 0 || qstrcmp(m->className(), "QQmlTimer") == 0) {
            animation = true;
            break;
        }
    }
    if (animation && root->property("running").toBool()) {
        QString what = whoIs(root);
        if (root->property("repeat").isValid())
            what += QStringLiteral(" every %1 ms").arg(root->property("interval").toInt());
        out.append(what);
    }
    for (QObject* child : root->children())
        running(child, seen, out);
    if (auto* item = qobject_cast<QQuickItem*>(root)) {
        for (QQuickItem* child : item->childItems())
            running(child, seen, out);
    }
}

// Every object under `root`, by its QObject children and by its child items, each once.
void tally(QObject* root, QSet<QObject*>& seen, QHash<QString, int>& kinds)
{
    if (!root || seen.contains(root))
        return;
    seen.insert(root);
    kinds[kindOf(root)]++;
    for (QObject* child : root->children())
        tally(child, seen, kinds);
    if (auto* item = qobject_cast<QQuickItem*>(root)) {
        for (QQuickItem* child : item->childItems())
            tally(child, seen, kinds);
    }
}

#ifdef Q_OS_WIN
// A hidden run that crashes leaves nothing to look at: no window, no dialog, and
// on a machine without a debugger no dump either. This writes where it died into
// crash.txt next to the results: the fault, then the stack, each frame as module,
// offset into it and the nearest name the system can find (the launcher has no
// symbols of its own in a release build, so its frames are offsets to look up in
// a linker map).
LONG WINAPI writeCrash(EXCEPTION_POINTERS* info)
{
    static std::atomic<bool> once{ false };
    if (once.exchange(true))
        return EXCEPTION_CONTINUE_SEARCH;

    const QByteArray path = QDir(qEnvironmentVariable("PORTAL_UI_OUT")).filePath(QStringLiteral("crash.txt")).toLocal8Bit();
    FILE* out = nullptr;
    if (fopen_s(&out, path.constData(), "w") != 0 || !out)
        out = stderr;

    const HANDLE process = GetCurrentProcess();
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize(process, nullptr, TRUE);

    auto describe = [process, out](DWORD64 address) {
        char module[MAX_PATH] = "?";
        HMODULE handle = nullptr;
        DWORD64 base = 0;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(address), &handle) &&
            handle) {
            GetModuleFileNameA(handle, module, MAX_PATH);
            base = reinterpret_cast<DWORD64>(handle);
        }
        const char* name = strrchr(module, '\\');
        char buffer[sizeof(SYMBOL_INFO) + 512] = {};
        auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = 511;
        DWORD64 displacement = 0;
        if (SymFromAddr(process, address, &displacement, symbol))
            fprintf(out, "  %s+0x%llx  %s+0x%llx\n", name ? name + 1 : module, address - base, symbol->Name, displacement);
        else
            fprintf(out, "  %s+0x%llx\n", name ? name + 1 : module, address - base);
    };

    const EXCEPTION_RECORD* record = info->ExceptionRecord;
    fprintf(out, "exception 0x%08lx at\n", record->ExceptionCode);
    describe(reinterpret_cast<DWORD64>(record->ExceptionAddress));
    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
        fprintf(out, "%s address 0x%llx\n", record->ExceptionInformation[0] == 1 ? "writing" : "reading",
                static_cast<unsigned long long>(record->ExceptionInformation[1]));
    fprintf(out, "thread %lu (the main thread is %s)\nstack\n", GetCurrentThreadId(),
            QCoreApplication::instance() && QThread::currentThread() == QCoreApplication::instance()->thread() ? "this one" : "another");

#ifdef _M_X64
    CONTEXT context = *info->ContextRecord;
    STACKFRAME64 frame = {};
    frame.AddrPC.Offset = context.Rip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = context.Rbp;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Offset = context.Rsp;
    frame.AddrStack.Mode = AddrModeFlat;
    for (int i = 0; i < 48; i++) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, GetCurrentThread(), &frame, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr))
            break;
        if (frame.AddrPC.Offset == 0)
            break;
        describe(frame.AddrPC.Offset);
    }
#endif
    fflush(out);
    if (out != stderr)
        fclose(out);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

// Leaves at once, whatever the other threads are doing. A plain _Exit still runs
// every library's unload code on Windows, and that can wait for ever on a lock held
// by a thread that was stopped in the middle of its work (the render thread, an
// image loader), which is how a run that was over used to hang now and then.
[[noreturn]] void leaveNow(int code)
{
#ifdef Q_OS_WIN
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
#endif
    std::_Exit(code);
}

// The same from a thread of its own, so it does not depend on an event loop that
// may never run again (the program is on its way out) or is stuck in a dialog.
void leaveAfter(int ms, int code)
{
    std::thread([ms, code] {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        leaveNow(code);
    }).detach();
}

int timeoutSeconds()
{
    bool ok = false;
    const int seconds = qEnvironmentVariable("PORTAL_UI_TIMEOUT").toInt(&ok);
    return ok && seconds > 0 ? seconds : 150;
}

void writeResultsFile(const QJsonObject& doc)
{
    QDir().mkpath(qEnvironmentVariable("PORTAL_UI_OUT"));
    QFile file(QDir(qEnvironmentVariable("PORTAL_UI_OUT")).filePath(QStringLiteral("results.json")));
    if (file.open(QIODevice::WriteOnly))
        file.write(QJsonDocument(doc).toJson());
}

}  // namespace

void UiDriver::FrameLog::begin(bool withEdges)
{
    QMutexLocker lock(&mutex);
    stamps.clear();
    recording = true;
    edges = withEdges;
    began = clock.nsecsElapsed();
}

int UiDriver::FrameLog::count()
{
    QMutexLocker lock(&mutex);
    recording = false;
    return static_cast<int>(stamps.size());
}

QJsonObject UiDriver::FrameLog::end(double refreshHz)
{
    std::vector<qint64> copy;
    {
        QMutexLocker lock(&mutex);
        recording = false;
        if (edges) {
            copy.reserve(stamps.size() + 2);
            copy.push_back(began);
            copy.insert(copy.end(), stamps.begin(), stamps.end());
            copy.push_back(clock.nsecsElapsed());
        } else {
            copy = stamps;
        }
    }
    QJsonObject out;
    if (copy.size() < 3)
        return out;

    std::vector<double> gaps;
    gaps.reserve(copy.size() - 1);
    for (size_t i = 1; i < copy.size(); i++)
        gaps.push_back(static_cast<double>(copy[i] - copy[i - 1]) / 1e6);

    std::vector<double> sorted = gaps;
    std::sort(sorted.begin(), sorted.end());
    auto pct = [&sorted](double p) { return sorted[std::min(sorted.size() - 1, static_cast<size_t>(p * static_cast<double>(sorted.size())))]; };
    double total = 0;
    for (double gap : gaps)
        total += gap;

    const double budget = 1000.0 / refreshHz;
    int late = 0;
    int over16 = 0;
    // The first few long frames and when they happened, so a stall can be matched to what was going on.
    QJsonArray slow;
    double at = 0;
    for (double gap : gaps) {
        at += gap;
        if (gap > budget * 1.5)
            late++;
        if (gap > 16.7) {
            over16++;
            if (slow.size() < 10)
                slow.append(QJsonObject{ { "atMs", std::round(at) }, { "ms", std::round(gap * 10) / 10 } });
        }
    }

    out["frames"] = static_cast<int>(gaps.size());
    out["avgMs"] = total / static_cast<double>(gaps.size());
    out["p50Ms"] = pct(0.50);
    out["p95Ms"] = pct(0.95);
    out["p99Ms"] = pct(0.99);
    out["maxMs"] = sorted.back();
    // The next one down: a single stall (a call into the system, say) is told apart from a page that keeps being slow.
    out["secondMs"] = sorted[sorted.size() - 2];
    out["fps"] = 1000.0 * static_cast<double>(gaps.size()) / total;
    out["refreshHz"] = refreshHz;
    out["lateFrames"] = late;
    out["over16ms"] = over16;
    if (!slow.isEmpty())
        out["slow"] = slow;
    return out;
}

bool UiDriver::requested()
{
    return !qEnvironmentVariable("PORTAL_UI_SCRIPT").isEmpty() && !qEnvironmentVariable("PORTAL_UI_OUT").isEmpty();
}

void UiDriver::guardWidgets(QObject* application)
{
    application->installEventFilter(new WidgetGuard(application));
    countObjects();
    // PORTAL_QML_PROFILE lets Qt's QML profiler attach (with -qmljsdebugger on the command
    // line), to see what building a page spends its time on. Never in a normal start.
    if (!qEnvironmentVariableIsEmpty("PORTAL_QML_PROFILE"))
        QQmlDebuggingEnabler::enableDebugging(false);
#ifdef Q_OS_WIN
    SetUnhandledExceptionFilter(writeCrash);
#endif

    // The driver's own timeout only starts once the window has loaded. Until then a
    // dialog nobody can answer (a wizard, a message box) would hold the run forever,
    // so there is a watchdog from the very start. It lets the driver end a run
    // that is merely slow, and ends the process itself when even that did not work.
    const int seconds = timeoutSeconds();
    QTimer::singleShot((seconds + 5) * 1000, application, [] {
        if (g_finished.exchange(true))
            return;
        QJsonArray windows;
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (widget->isVisible() || widget->testAttribute(Qt::WA_DontShowOnScreen))
                windows.append(QString::fromLatin1(widget->metaObject()->className()) + QStringLiteral(": ") + widget->windowTitle());
        }
        writeResultsFile(QJsonObject{ { "steps", QJsonArray() },
                                      { "shell", QStringLiteral("launcher") },
                                      { "timedOut", true },
                                      { "qmlWarnings", QJsonArray{ QStringLiteral("The run did not finish in time; the window had not loaded or a dialog was waiting for an answer.") } },
                                      { "openWindows", windows } });
        leaveNow(2);
    });
    // Should the event loop itself be stuck, a thread ends the process. A run that
    // finishes is gone long before it wakes up.
    leaveAfter((seconds + 20) * 1000, 2);
}

void UiDriver::finishAfterFallback(const QString& reason)
{
    if (g_finished.exchange(true))
        return;
    writeResultsFile(QJsonObject{ { "steps", QJsonArray() },
                                  { "shell", QStringLiteral("classic") },
                                  { "fellBack", reason },
                                  { "qmlWarnings", QJsonArray() } });
    // From inside the event loop, so it also works when the fall back happens before the loop has started.
    // The classic window can be holding a dialog nobody will answer, which a plain exit does not get
    // out of, and once the loop has returned no timer of ours fires any more, so a script that is
    // over leaves for good a moment later from a thread of its own.
    QTimer::singleShot(0, qApp, [] { QCoreApplication::exit(3); });
    leaveAfter(1500, 3);
}

UiDriver::UiDriver(QQmlEngine* engine, QObject* parent) : QObject(parent)
{
    m_clock.start();
    m_startedAt = processAgeMs();
#ifdef Q_OS_WIN
    m_guiThread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentThreadId());
#endif
    m_out = qEnvironmentVariable("PORTAL_UI_OUT");
    QDir().mkpath(m_out);

    // Anything QML complains about is a bug, so it goes into the results too.
    connect(engine, &QQmlEngine::warnings, this, [this](const QList<QQmlError>& errors) {
        for (const QQmlError& error : errors)
            m_warnings.append(error.toString());
    });

    // A script that stalls must not leave an invisible window running.
    QTimer::singleShot(timeoutSeconds() * 1000, this, [this] {
        m_warnings.append(QStringLiteral("The script did not finish in time."));
        finish(true);
    });

    m_follow = qEnvironmentVariable("PORTAL_UI_FOLLOW");

    QFile script(qEnvironmentVariable("PORTAL_UI_SCRIPT"));
    if (script.open(QIODevice::ReadOnly))
        m_steps = QJsonDocument::fromJson(script.readAll()).array();
    else
        m_warnings.append(QStringLiteral("The script could not be read: ") + script.fileName());
}

UiDriver::~UiDriver()
{
#ifdef Q_OS_WIN
    if (m_guiThread)
        CloseHandle(static_cast<HANDLE>(m_guiThread));
#endif
}

UiDriver::Cost UiDriver::cost() const
{
    Cost now;
    now.made = g_made.load(std::memory_order_relaxed);
    now.gone = g_gone.load(std::memory_order_relaxed);
    now.cpuMs = processCpuMs();
#ifdef Q_OS_WIN
    now.guiCpuMs = threadCpuMs(static_cast<HANDLE>(m_guiThread));
#endif
    return now;
}

QJsonObject UiDriver::spentSince(const Cost& before) const
{
    const Cost now = cost();
    return QJsonObject{ { "made", static_cast<double>(now.made - before.made) },
                        { "gone", static_cast<double>(now.gone - before.gone) },
                        { "cpuMs", std::round((now.cpuMs - before.cpuMs) * 10) / 10 },
                        { "guiCpuMs", std::round((now.guiCpuMs - before.guiCpuMs) * 10) / 10 } };
}

QJsonObject UiDriver::stats(const QJsonObject& step) const
{
    const Cost now = cost();
    QJsonObject out{ { "made", static_cast<double>(now.made) },
                     { "alive", static_cast<double>(now.made - now.gone) },
                     { "cpuMs", std::round(now.cpuMs) },
                     { "guiCpuMs", std::round(now.guiCpuMs) },
                     // Converts the window's own clock (Date.now() in QML) to time since the process began.
                     { "epochAtStart", static_cast<double>(QDateTime::currentMSecsSinceEpoch() - sinceProcessStart()) } };
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX memory{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory))) {
        out["workingMB"] = std::round(static_cast<double>(memory.WorkingSetSize) / 104857.6) / 10;
        out["privateMB"] = std::round(static_cast<double>(memory.PrivateUsage) / 104857.6) / 10;
        out["peakWorkingMB"] = std::round(static_cast<double>(memory.PeakWorkingSetSize) / 104857.6) / 10;
    }
    // What the heaps hold, and what they keep of what was let go of.
    HANDLE heaps[256];
    const DWORD heapCount = std::min<DWORD>(GetProcessHeaps(256, heaps), 256);
    double used = 0;
    double kept = 0;
    for (DWORD i = 0; i < heapCount; i++) {
        HEAP_SUMMARY summary{};
        summary.cb = sizeof(summary);
        if (HeapSummary(heaps[i], 0, &summary)) {
            used += static_cast<double>(summary.cbAllocated);
            kept += static_cast<double>(summary.cbCommitted - summary.cbAllocated);
        }
    }
    out["heapUsedMB"] = std::round(used / 104857.6) / 10;
    out["heapKeptMB"] = std::round(kept / 104857.6) / 10;
    // Kernel handles, and the window manager and drawing objects that ran out once.
    DWORD handles = 0;
    if (GetProcessHandleCount(GetCurrentProcess(), &handles))
        out["handles"] = static_cast<double>(handles);
    out["userObjects"] = static_cast<double>(GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS));
    out["gdiObjects"] = static_cast<double>(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS));
    // The threads, and with `threads` the busiest of them by name, to say who spends the processor at rest.
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot != INVALID_HANDLE_VALUE) {
        THREADENTRY32 entry{};
        entry.dwSize = sizeof(entry);
        int count = 0;
        QList<QPair<double, QString>> busy;
        for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
            if (entry.th32OwnerProcessID != GetCurrentProcessId())
                continue;
            count++;
            if (!step["threads"].toBool())
                continue;
            const HANDLE thread = OpenThread(THREAD_QUERY_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID);
            if (!thread)
                continue;
            QString name;
            PWSTR description = nullptr;
            if (SUCCEEDED(GetThreadDescription(thread, &description)) && description) {
                name = QString::fromWCharArray(description);
                LocalFree(description);
            }
            if (entry.th32ThreadID == GetCurrentThreadId())
                name = QStringLiteral("gui");
            // A thread without a name is told by where it began.
            if (name.isEmpty()) {
                using QueryThread = LONG(WINAPI*)(HANDLE, int, PVOID, ULONG, PULONG);
                static const auto query = reinterpret_cast<QueryThread>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread"));
                void* start = nullptr;
                // 9 is ThreadQuerySetWin32StartAddress.
                if (query && query(thread, 9, &start, sizeof(start), nullptr) == 0 && start)
                    name = QStringLiteral("@") + frameName(start);
            }
            busy.append({ threadCpuMs(thread), name.isEmpty() ? QStringLiteral("?") : name });
            CloseHandle(thread);
        }
        CloseHandle(snapshot);
        out["threads"] = count;
        if (!busy.isEmpty()) {
            // How many of each kind, which says who keeps them.
            QHash<QString, int> kinds;
            for (const auto& thread : std::as_const(busy))
                kinds[thread.second]++;
            QJsonObject byKind;
            for (auto it = kinds.cbegin(); it != kinds.cend(); ++it)
                byKind[it.key()] = it.value();
            out["threadKinds"] = byKind;
            std::sort(busy.begin(), busy.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            QJsonArray top;
            for (qsizetype i = 0; i < std::min<qsizetype>(busy.size(), 14); i++)
                top.append(QJsonObject{ { "name", busy[i].second }, { "cpuMs", std::round(busy[i].first) } });
            out["busiestThreads"] = top;
        }
    }
#endif
    // Every live object of the window's thread by kind, and for `owners` (a class name) who holds each.
    if (step["allKinds"].toBool() && g_trackAll) {
        QHash<QString, int> kinds;
        QHash<QString, int> owners;
        const QString ownersOf = step["owners"].toString();
        {
            QMutexLocker lock(&g_allLock);
            for (QObject* object : std::as_const(g_all)) {
                if (object->thread() != QThread::currentThread())
                    continue;
                const QString kind = kindOf(object);
                kinds[kind]++;
                if (!ownersOf.isEmpty() && kind == ownersOf) {
                    const QObject* parent = object->parent();
                    owners[parent ? kindOf(parent) : QStringLiteral("none: ") + whoIs(object)]++;
                }
            }
        }
        QJsonObject top;
        for (auto it = kinds.cbegin(); it != kinds.cend(); ++it)
            top[it.key()] = it.value();
        out["allKinds"] = top;
        QJsonObject held;
        for (auto it = owners.cbegin(); it != owners.cend(); ++it)
            held[it.key()] = it.value();
        out["owners"] = held;
    }
    if (step["census"].toBool() && m_window) {
        // Under one object (a page's slot, by its object name), or the whole window.
        QObject* root = m_window->contentItem();
        if (step.contains("under")) {
            root = m_window->contentItem()->findChild<QObject*>(step["under"].toString());
        }
        QSet<QObject*> seen;
        QHash<QString, int> kinds;
        tally(root, seen, kinds);
        QList<QPair<int, QString>> sorted;
        for (auto it = kinds.cbegin(); it != kinds.cend(); ++it)
            sorted.append({ it.value(), it.key() });
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        QJsonObject top;
        for (qsizetype i = 0; i < std::min<qsizetype>(sorted.size(), step["top"].toInt(30)); i++)
            top[sorted[i].second] = sorted[i].first;
        out["objects"] = static_cast<int>(seen.size());
        out["kinds"] = top;
        // Each page's share, by the object names the shell gives its slots.
        QJsonObject pages;
        for (QObject* object : seen) {
            const QString name = object->objectName();
            if (!name.startsWith(QLatin1String("pageSlot-")))
                continue;
            QSet<QObject*> under;
            QHash<QString, int> ignored;
            tally(object, under, ignored);
            pages[name.mid(9)] = static_cast<int>(under.size());
        }
        out["pages"] = pages;
    }
    return out;
}

void UiDriver::act(const QJsonObject& then)
{
    const QString what = then["do"].toString();
    if (what == "key") {
        QTest::keySequence(m_window, QKeySequence(then["keys"].toString()));
    } else if (what == "click") {
        const QPoint pos = target(then);
        if (pos.x() >= 0) {
            QTest::mouseMove(m_window, pos);
            QTest::mouseClick(m_window, Qt::LeftButton, {}, pos);
        }
    } else if (what == "wheel") {
        // `repeat` turns `every` milliseconds apart, the way a fast hand scrolls.
        const QPoint pos = target(then);
        const int dy = then["dy"].toInt(-120);
        const int repeat = std::max(1, then["repeat"].toInt(1));
        const int every = then["every"].toInt(30);
        for (int i = 0; i < repeat; i++) {
            QTimer::singleShot(i * every, m_window, [this, pos, dy] {
                QWheelEvent event(pos, m_window->mapToGlobal(pos), QPoint(), QPoint(0, dy), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(m_window, &event);
            });
        }
    } else {
        QVariant ret;
        QMetaObject::invokeMethod(m_window, "lab", Q_RETURN_ARG(QVariant, ret), Q_ARG(QVariant, then.toVariantMap()));
    }
}

qint64 UiDriver::sinceProcessStart() const
{
    return m_startedAt + m_clock.elapsed();
}

void UiDriver::attach(QQuickWindow* window)
{
    m_window = window;
    m_loadedAt = sinceProcessStart();
    m_frames.clock.start();
    connect(
        window, &QQuickWindow::frameSwapped, this,
        [this] {
            if (m_firstFrameAt < 0)
                m_firstFrameAt = sinceProcessStart();
            QMutexLocker lock(&m_frames.mutex);
            if (m_frames.recording)
                m_frames.stamps.push_back(m_frames.clock.nsecsElapsed());
        },
        Qt::DirectConnection);
}

// Just inside the bottom-right corner, see-through, never focused, ignoring the real mouse: the person using this PC
// never sees it.
void UiDriver::park(QQuickWindow* window)
{
    window->setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
    window->setOpacity(0.02);
    const QRect screen = QGuiApplication::primaryScreen()->geometry();
    window->setPosition(screen.x() + screen.width() - 2, screen.y() + screen.height() - 2);
}

void UiDriver::show()
{
    park(m_window);
    m_window->show();

    // Qt is told this is the focus window without asking the system to focus it.
    QTimer::singleShot(350, m_window, [this] {
        QWindowSystemInterface::handleFocusWindowChanged(m_window, Qt::ActiveWindowFocusReason);
        QCoreApplication::processEvents();
        run();
    });
}

void UiDriver::run()
{
    next();
}

void UiDriver::follow()
{
    QJsonArray warnings;
    for (const QString& warning : std::as_const(m_warnings))
        warnings.append(warning);
    const QJsonObject doc{ { "steps", m_results }, { "qmlWarnings", warnings }, { "loaded", m_window != nullptr } };
    // Under another name first: whoever waits for it never reads half of it.
    const QString part = QDir(m_out).filePath(QStringLiteral("results.part"));
    const QString whole = QDir(m_out).filePath(QStringLiteral("results.json"));
    QFile file(part);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(doc).toJson());
        file.close();
        QFile::remove(whole);
        QFile::rename(part, whole);
    }
    m_results = {};
    m_warnings.clear();
    m_steps = {};
    m_index = 0;

    auto* poll = new QTimer(this);
    poll->setInterval(150);
    connect(poll, &QTimer::timeout, this, [this, poll] {
        const QString path = QDir(m_follow).filePath(QStringLiteral("next.json"));
        QFile next(path);
        if (!next.exists() || !next.open(QIODevice::ReadOnly))
            return;
        const QJsonObject list = QJsonDocument::fromJson(next.readAll()).object();
        next.close();
        // Without both it is still being written; it is read again in a moment.
        if (!list.contains("out") || !list.contains("steps") || !QFile::remove(path))
            return;
        poll->stop();
        poll->deleteLater();
        m_out = list["out"].toString();
        QDir().mkpath(m_out);
        m_steps = list["steps"].toArray();
        // Without a window (the last files had a mistake in them) only a list that begins with "reload" can go on.
        if (!m_window && m_steps.first().toObject()["do"].toString() != QLatin1String("reload"))
            m_steps.prepend(QJsonObject{ { "do", "reload" } });
        this->next();
    });
    poll->start();
}

QQuickItem* UiDriver::find(QQuickItem* root, const QString& name) const
{
    if (!root)
        return nullptr;
    if (root->objectName() == name && root->isVisible())
        return root;
    const auto children = root->childItems();
    for (QQuickItem* child : children) {
        if (QQuickItem* hit = find(child, name))
            return hit;
    }
    return nullptr;
}

QPoint UiDriver::target(const QJsonObject& step) const
{
    if (step.contains("object")) {
        QQuickItem* item = find(m_window->contentItem(), step["object"].toString());
        if (!item)
            return { -1, -1 };
        const double fx = step["fx"].toDouble(0.5);
        const double fy = step["fy"].toDouble(0.5);
        return item->mapToScene(QPointF(item->width() * fx, item->height() * fy)).toPoint();
    }
    return { step["x"].toInt(), step["y"].toInt() };
}

double UiDriver::refresh() const
{
    const double hz = m_window->screen() ? m_window->screen()->refreshRate() : 60.0;
    return hz > 1 ? hz : 60.0;
}

void UiDriver::next()
{
    // The window closed under the script.
    if (g_finished)
        return;
    if (m_index >= m_steps.size()) {
        if (m_follow.isEmpty())
            finish();
        else
            follow();
        return;
    }
    const QJsonObject step = m_steps.at(m_index++).toObject();
    const QString what = step["do"].toString();
    const int settle = step["settle"].toInt(0);
    // Any step that can close the window (a click on its close button, a key) can say so.
    if (step.contains("natural"))
        m_natural = step["natural"].toBool();
    if (!m_window && what != "reload" && what != "quit") {
        next();
        return;
    }
    auto proceed = [this, settle] { QTimer::singleShot(settle, m_window, [this] { next(); }); };

    if (what == "quit") {
        finish();
    } else if (what == "reload") {
        // `dir` is another folder of interface files, `lang` another language. The timers of steps belong to the window,
        // so this one belongs to the driver, which outlives it.
        QTimer::singleShot(0, this, [this, step] {
            if (step.contains("lang"))
                APPLICATION->translations()->selectLanguage(step["lang"].toString());
            QQuickWindow* window = m_reload ? m_reload(step["dir"].toString()) : nullptr;
            if (!window) {
                m_warnings.append(QStringLiteral("The interface did not load again."));
                m_window = nullptr;
                m_index = static_cast<int>(m_steps.size());
                if (m_follow.isEmpty())
                    finish();
                else
                    follow();
                return;
            }
            attach(window);
            show();
        });
    } else if (what == "busy") {
        note(step, { { "written", UiHeap::writeBusy(QDir(m_out).filePath(step["name"].toString("busy") + QStringLiteral(".txt")), step["from"].toInt(),
                                                    step["to"].toInt(60000)) } });
        proceed();
    } else if (what == "heap") {
        note(step, { { "written", UiHeap::write(QDir(m_out).filePath(step["name"].toString("heap") + QStringLiteral(".txt"))) } });
        proceed();
    } else if (what == "wait") {
        QTimer::singleShot(step["ms"].toInt(200), m_window, [this] { next(); });
    } else if (what == "stats") {
        note(step, stats(step));
        proceed();
    } else if (what == "trace") {
        // Where the objects made over `ms` came from (with `then` done a moment in, as in frames).
        {
            QMutexLocker lock(&g_originLock);
            g_origins.clear();
        }
        g_tracing = true;
        const Cost before = cost();
        if (step.contains("then")) {
            QTimer::singleShot(60, m_window, [this, then = step["then"].toObject()] { act(then); });
        }
        QTimer::singleShot(step["ms"].toInt(1000), m_window, [this, step, proceed, before] {
            g_tracing = false;
            note(step, { { "spent", spentSince(before) }, { "origins", origins(step["top"].toInt(25)) } });
            proceed();
        });
    } else if (what == "traceBegin" || what == "traceEnd") {
        // A trace over the steps between the two, for what a whole round trip leaves behind.
        if (what == "traceBegin") {
            {
                QMutexLocker lock(&g_originLock);
                g_origins.clear();
                g_traced.clear();
            }
            m_traceFrom = cost();
            g_tracing = true;
        } else {
            g_tracing = false;
            note(step, { { "spent", spentSince(m_traceFrom) }, { "origins", origins(step["top"].toInt(25)) } });
        }
        proceed();
    } else if (what == "shot" && step["window"].toString() == QLatin1String("chat")) {
        // The window with the messages, `wide` and `high` as somebody may have pulled it.
        QPointer<QQuickWindow> chat = ChatBackend::of(Window::active())->window();
        if (chat && step.contains("wide"))
            chat->resize(step["wide"].toInt(), step["high"].toInt(chat->height()));
        QTimer::singleShot(step["ms"].toInt(1500), this, [this, step, chat, proceed] {
            const QImage image = chat ? chat->grabWindow() : QImage();
            image.save(QDir(m_out).filePath(step["name"].toString("chat") + QStringLiteral(".png")));
            note(step, { { "w", image.width() }, { "h", image.height() } });
            proceed();
        });
        return;
    } else if (what == "shot") {
        // A run for pictures (a real-looking library, see run-ui-script.ps1) photographs a page once it is all
        // there, however slow the PC is today. `now` takes it as it is; `settled` asks for the wait anywhere.
        if (step["settled"].toBool(!qEnvironmentVariableIsEmpty("PORTAL_LAB_PICTURES")) && !step["now"].toBool()) {
            whenSettled(step["ms"].toInt(20000), [this, step, proceed](const QString& still) {
                shot(step["name"].toString("shot"));
                if (!still.isEmpty())
                    note(step, { { "unsettled", still } });
                proceed();
            });
            return;
        }
        shot(step["name"].toString("shot"));
        proceed();
    } else if (what == "until") {
        // Asks lab(call) every 200 ms until its JSON answer has `key` true, or `ms` runs out:
        // waiting for the window to be done with something instead of guessing how long it takes.
        const QVariant call = step["call"].toObject().toVariantMap();
        const QString key = step["key"].toString();
        const int limit = step["ms"].toInt(20000);
        auto waited = std::make_shared<QElapsedTimer>();
        waited->start();
        auto* poll = new QTimer(m_window);
        poll->setInterval(200);
        auto check = [this, call, key, limit, waited, poll, step, proceed] {
            QVariant ret;
            QMetaObject::invokeMethod(m_window, "lab", Q_RETURN_ARG(QVariant, ret), Q_ARG(QVariant, call));
            const bool reached = QJsonDocument::fromJson(ret.toString().toUtf8()).object().value(key).toBool();
            if (!reached && waited->elapsed() < limit)
                return;
            poll->stop();
            poll->deleteLater();
            note(step, { { "reached", reached }, { "waitedMs", static_cast<double>(waited->elapsed()) } });
            proceed();
        };
        connect(poll, &QTimer::timeout, m_window, check);
        poll->start();
    } else if (what == "close") {
        // As the close button does it. A window that asks first stays, and the script goes on with the question up.
        // With `natural` the launcher is left to end the process the way it does for a person, so a run can
        // see whether it does. `how` "system" closes it the way Alt+F4 and the taskbar do, through Windows.
#ifdef Q_OS_WIN
        if (step["how"].toString() == QLatin1String("system")) {
            PostMessageW(reinterpret_cast<HWND>(m_window->winId()), WM_CLOSE, 0, 0);
            note(step, { { "posted", true } });
            proceed();
            return;
        }
#endif
        m_window->close();
        // A window that did close has ended the run, and nothing here is touched after that.
        if (g_finished)
            return;
        note(step, { { "closed", false } });
        proceed();
    } else if (what == "game") {
        // An instance that reads as having its game up, as HomeFeed's test hook does it, so a run can
        // see what the launcher costs beside a game without one being started.
        InstanceList* list = APPLICATION->instances();
        BaseInstance* instance = step.contains("id") ? list->getInstanceById(step["id"].toString()) : (list->count() > 0 ? list->at(0) : nullptr);
        const bool on = step["on"].toBool(true);
        if (instance) {
            instance->setRunning(on);
            instance->setMinecraftRunning(on);
        }
        note(step, { { "instance", instance ? instance->id() : QString() }, { "on", on } });
        proceed();
    } else if (what == "sleep") {
        if (Sleeper* sleeper = Window::active() ? Window::active()->sleeper() : nullptr)
            sleeper->look(true);
        proceed();
    } else if (what == "window") {
        // As a person leaves it: minimized from the taskbar, put back, or out of focus behind
        // another window (`state` inactive, which is what being covered changes for the window).
        // Minimizing for real would leave a minimized tool window's bar on the desktop, so it is
        // told what Windows tells it then: the new state, and that none of it can be seen.
        const QString state = step["state"].toString();
        if (state == QLatin1String("minimized")) {
            QWindowSystemInterface::handleFocusWindowChanged(nullptr, Qt::ActiveWindowFocusReason);
            QWindowSystemInterface::handleWindowStateChanged(m_window, Qt::WindowMinimized);
            QWindowSystemInterface::handleExposeEvent(m_window, QRegion());
#ifdef Q_OS_WIN
            // Out of sight for Windows as well, or the next paint it asks for says the window can be seen.
            ShowWindow(reinterpret_cast<HWND>(m_window->winId()), SW_HIDE);
            m_reallyHidden = true;
#endif
        } else if (state == QLatin1String("hidden")) {
            m_window->hide();
        } else if (state == QLatin1String("covered")) {
            // Another window in front that hides all of it, as a game does. It lies where this one is parked.
            QWindowSystemInterface::handleFocusWindowChanged(nullptr, Qt::ActiveWindowFocusReason);
            m_over = std::make_unique<QWindow>();
            m_over->setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
            m_over->setGeometry(m_window->geometry().marginsAdded(QMargins(20, 20, 20, 20)));
            m_over->show();
            m_over->raise();
        } else if (state == QLatin1String("inactive")) {
            QWindowSystemInterface::handleFocusWindowChanged(nullptr, Qt::ActiveWindowFocusReason);
        } else {
            m_over.reset();
            if (!m_window->isVisible())
                m_window->show();
#ifdef Q_OS_WIN
            if (std::exchange(m_reallyHidden, false))
                ShowWindow(reinterpret_cast<HWND>(m_window->winId()), SW_SHOWNA);
#endif
            QWindowSystemInterface::handleWindowStateChanged(m_window, Qt::WindowNoState);
            QWindowSystemInterface::handleExposeEvent(m_window, QRegion(QRect(QPoint(), m_window->size())));
            QWindowSystemInterface::handleFocusWindowChanged(m_window, Qt::ActiveWindowFocusReason);
        }
        QCoreApplication::processEvents();
        note(step, { { "visibility", static_cast<int>(m_window->visibility()) }, { "active", m_window->isActive() } });
        proceed();
    } else if (what == "resize") {
        m_window->resize(step["w"].toInt(1280), step["h"].toInt(800));
        proceed();
    } else if (what == "call") {
        // Calls lab(command) on the QML root; the QML side decides what a command means.
        QVariant ret;
        QElapsedTimer timer;
        timer.start();
        const bool called = QMetaObject::invokeMethod(m_window, "lab", Q_RETURN_ARG(QVariant, ret), Q_ARG(QVariant, step.toVariantMap()));
        QJsonObject data{ { "ms", static_cast<double>(timer.nsecsElapsed()) / 1e6 } };
        if (!called)
            data["error"] = QStringLiteral("the window has no lab() function");
        // A command that answers with more than true (probe) has its answer recorded.
        else if (ret.isValid() && ret.typeId() != QMetaType::Bool)
            data["value"] = QJsonValue::fromVariant(ret);
        note(step, data);
        proceed();
    } else if (what == "move" || what == "click" || what == "doubleclick" || what == "rightclick") {
        const QPoint pos = target(step);
        if (pos.x() < 0) {
            note(step, { { "error", "target not found" } });
        } else if (what == "move") {
            QTest::mouseMove(m_window, pos);
        } else if (what == "click") {
            QTest::mouseMove(m_window, pos);
            // "button": "back" or "forward", the two at the side of a mouse.
            const QString which = step["button"].toString();
            QTest::mouseClick(m_window, which == "back" ? Qt::BackButton : which == "forward" ? Qt::ForwardButton : Qt::LeftButton, {}, pos);
        } else if (what == "doubleclick") {
            QTest::mouseMove(m_window, pos);
            QTest::mouseDClick(m_window, Qt::LeftButton, {}, pos);
        } else {
            QTest::mouseMove(m_window, pos);
            QTest::mouseClick(m_window, Qt::RightButton, {}, pos);
        }
        // A click can close the window, and the run ends there: these calls handle events before they return.
        if (g_finished)
            return;
        proceed();
    } else if (what == "press" || what == "release") {
        const QPoint pos = target(step);
        if (what == "press")
            QTest::mousePress(m_window, Qt::LeftButton, {}, pos);
        else
            QTest::mouseRelease(m_window, Qt::LeftButton, {}, pos);
        proceed();
    } else if (what == "drag") {
        drag(step, proceed);
    } else if (what == "key") {
        const QKeySequence sequence(step["keys"].toString());
        if (!sequence.isEmpty())
            QTest::keySequence(m_window, sequence);
        proceed();
    } else if (what == "type") {
        const QString text = step["text"].toString();
        for (const QChar c : text)
            QTest::keyClick(m_window, c.toLatin1());
        proceed();
    } else if (what == "wheel") {
        const QPoint pos = target(step);
        QWheelEvent event(pos, m_window->mapToGlobal(pos), QPoint(), QPoint(0, step["dy"].toInt(-120)), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(m_window, &event);
        proceed();
    } else if (what == "animate") {
        animate(step, proceed);
    } else if (what == "tap" && step["window"].toString() == QLatin1String("chat")) {
        QQuickWindow* chat = ChatBackend::of(Window::active())->window();
        if (QQuickItem* item = chat ? find(chat->contentItem(), step["object"].toString()) : nullptr) {
            const QPoint pos = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
            QTest::mouseMove(chat, pos);
            QTest::mouseClick(chat, Qt::LeftButton, {}, pos);
        } else {
            note(step, { { "error", "target not found" } });
        }
        QTimer::singleShot(step["after"].toInt(1000), this, proceed);
        return;
    } else if (what == "tap") {
        // A click while frames are being forced, timed from a moment before it:
        // whatever the click makes the window do shows up as long frames.
        // `after` is how long to keep watching.
        m_frames.begin();
        m_window->update();
        auto* ticker = new QTimer(m_window);
        connect(ticker, &QTimer::timeout, m_window, [this] { m_window->update(); });
        ticker->start(1);
        const Cost before = cost();
        QTimer::singleShot(60, m_window, [this, step, ticker, proceed, before] {
            const QPoint pos = target(step);
            if (pos.x() < 0) {
                note(step, { { "error", "target not found" } });
            } else {
                QTest::mouseMove(m_window, pos);
                QTest::mouseClick(m_window, Qt::LeftButton, {}, pos);
            }
            QTimer::singleShot(step["after"].toInt(1000), m_window, [this, step, ticker, proceed, before] {
                ticker->deleteLater();
                QJsonObject row = m_frames.end(refresh());
                row["spent"] = spentSince(before);
                note(step, row);
                proceed();
            });
        });
    } else if (what == "idle") {
        // Frames the scene draws over `ms` with no repaint forced, which is how
        // a page that keeps animating gets caught.
        const int ms = step["ms"].toInt(1000);
        m_frames.begin();
        const Cost before = cost();
        QTimer::singleShot(ms, m_window, [this, step, ms, proceed, before] {
            note(step, { { "frames", m_frames.count() }, { "ms", ms }, { "spent", spentSince(before) } });
            proceed();
        });
    } else if (what == "spin") {
        // Says what Qt says when Windows will not make a window, as fast as the launcher once
        // made it say it, so a run can see the launcher give up instead of going on.
        for (int i = 0; i < step["times"].toInt(60); i++)
            qWarning("Failed to create platform window for a scripted check");
        note(step, { { "said", step["times"].toInt(60) } });
        proceed();
    } else if (what == "wakes") {
        // Like idle, and says what woke the process meanwhile: a settled window should need nothing.
        const int ms = step["ms"].toInt(10000);
        auto* counter = new WakeCounter;
        qApp->installEventFilter(counter);
        qApp->installNativeEventFilter(counter);
        m_frames.begin();
        const Cost before = cost();
        const auto threadsBefore = threadTimes();
        // The items that asked to be drawn again, read at each sync, while the window's thread waits.
        auto dirty = std::make_shared<QHash<QString, int>>();
        const QMetaObject::Connection syncing = connect(
            m_window, &QQuickWindow::beforeSynchronizing, this,
            [this, dirty] {
                for (QQuickItem* item = QQuickWindowPrivate::get(m_window)->dirtyItemList; item; item = QQuickItemPrivate::get(item)->nextDirtyItem)
                    (*dirty)[whoIs(item)]++;
            },
            Qt::DirectConnection);
        QTimer::singleShot(ms, m_window, [this, step, ms, proceed, before, counter, threadsBefore, dirty, syncing] {
            disconnect(syncing);
            qApp->removeNativeEventFilter(counter);
            qApp->removeEventFilter(counter);
            const int frames = m_frames.count();
            QJsonObject row{ { "frames", frames }, { "ms", ms }, { "spent", spentSince(before) } };
            // Which threads spent it, those that came and went meanwhile counted whole.
            QHash<QString, double> spentBy;
            const auto threadsAfter = threadTimes();
            for (auto it = threadsAfter.cbegin(); it != threadsAfter.cend(); ++it) {
                const double was = threadsBefore.contains(it.key()) ? threadsBefore.value(it.key()).first : 0;
                if (it.value().first - was > 0)
                    spentBy[it.value().second.isEmpty() ? QStringLiteral("?") : it.value().second] += it.value().first - was;
            }
            QJsonObject threads;
            for (auto it = spentBy.cbegin(); it != spentBy.cend(); ++it)
                threads[it.key()] = std::round(it.value() * 10) / 10;
            row["threadCpuMs"] = threads;
            row["threadsNow"] = static_cast<int>(threadsAfter.size());
            auto top = [](auto hash, auto name) {
                QList<QPair<int, QString>> sorted;
                for (auto it = hash.cbegin(); it != hash.cend(); ++it)
                    sorted.append({ it.value(), name(it.key()) });
                std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
                QJsonObject out;
                for (qsizetype i = 0; i < std::min<qsizetype>(sorted.size(), 20); i++)
                    out[sorted[i].second] = sorted[i].first;
                return out;
            };
            row["timers"] = top(counter->timers, [](const QString& key) { return key; });
            row["events"] = top(counter->events, [](int key) { return QString::number(key); });
            row["dirty"] = top(*dirty, [](const QString& key) { return key; });
            row["messages"] = top(counter->messages, [](unsigned key) { return QStringLiteral("0x%1").arg(key, 4, 16, QLatin1Char('0')); });
            QSet<QObject*> seen;
            QJsonArray live;
            running(m_window, seen, live);
            if (QQmlEngine* engine = qmlEngine(m_window->contentItem()))
                running(engine, seen, live);
            row["running"] = live;
            delete counter;
            note(step, row);
            proceed();
        });
    } else if (what == "frames") {
        // Frame pacing for `ms` of whatever is already moving.
        m_frames.begin(step.contains("then"));
        m_window->update();
        auto* ticker = new QTimer(m_window);
        connect(ticker, &QTimer::timeout, m_window, [this] { m_window->update(); });
        ticker->start(1);
        const Cost before = cost();
        // `then` is done a moment in (a key, a call, a click, wheel turns), so what it costs shows up as a long frame.
        if (step.contains("then")) {
            QTimer::singleShot(60, m_window, [this, then = step["then"].toObject()] { act(then); });
        }
        QTimer::singleShot(step["ms"].toInt(1000), m_window, [this, step, ticker, proceed, before] {
            ticker->deleteLater();
            QJsonObject row = m_frames.end(refresh());
            row["spent"] = spentSince(before);
            note(step, row);
            proceed();
        });
    } else if (what == "action") {
        // Beside the classic window: one of its menu entries, by its words or its object name.
        const QString wanted = step["text"].toString();
        QAction* found = nullptr;
        for (QWidget* window : QApplication::topLevelWidgets()) {
            for (QAction* action : window->findChildren<QAction*>()) {
                if (!found && (action->objectName() == wanted || QString(action->text()).remove(QLatin1Char('&')) == wanted))
                    found = action;
            }
        }
        if (found) {
            // It may open a dialog, which must not hold up the script.
            QTimer::singleShot(0, found, &QAction::trigger);
        } else {
            note(step, { { "error", "no such action" }, { "text", wanted } });
        }
        proceed();
    } else if (what == "open") {
        // A page behind the classic window, by the name the new interface has for it.
        const QString page = step["page"].toString();
        const QVariantMap args = step["args"].toObject().toVariantMap();
        QTimer::singleShot(0, this, [page, args] {
            Window* window = Window::active();
            if (window && page == QLatin1String("skin-history")) {
                // Sits behind the skin manager, which wants an account that is signed in.
                auto* dialog = new SkinHistoryDialog(window->wardrobe());
                dialog->setAttribute(Qt::WA_DeleteOnClose);
                dialog->show();
            } else if (window) {
                window->openPage(page, args);
            }
        });
        proceed();
    } else if (what == "lab") {
        // The stand-in of one of the parts behind the classic window, by its class.
        QObject* found = nullptr;
        const QByteArray kind = QByteArrayLiteral("Portal::") + step["of"].toString().toLatin1();
        for (QObject* part : Window::active() ? Window::active()->findChildren<QObject*>() : QObjectList()) {
            if (part->inherits(kind))
                found = part;
        }
        if (!found || !QMetaObject::invokeMethod(found, "lab", Qt::QueuedConnection, Q_ARG(QVariantMap, step["args"].toObject().toVariantMap())))
            note(step, { { "error", "no such part" } });
        proceed();
    } else if (what == "grab") {
        // A picture of a widget window, by its class.
        const QByteArray kind = step["class"].toString("MainWindow").toLatin1();
        QWidget* found = nullptr;
        for (QWidget* window : QApplication::topLevelWidgets()) {
            if (window->inherits(kind) && window->isVisible())
                found = window;
        }
        if (found) {
            if (step.contains("w"))
                found->resize(step["w"].toInt(), step["h"].toInt());
            if (step.contains("tab")) {
                for (QTabWidget* tabs : found->findChildren<QTabWidget*>()) {
                    if (tabs->isVisible())
                        tabs->setCurrentIndex(step["tab"].toInt());
                }
            }
            QCoreApplication::processEvents();
            const QString path = QDir(m_out).filePath(step["name"].toString("grab") + QStringLiteral(".png"));
            const bool saved = found->grab().save(path);
            note(step, { { "file", path }, { "saved", saved } });
        } else {
            note(step, { { "error", "no such window" } });
        }
        proceed();
    } else {
        note(step, { { "error", "unknown step" } });
        proceed();
    }
}

void UiDriver::drag(const QJsonObject& step, const std::function<void()>& proceed)
{
    const QPoint from = target(step);
    const QPoint to = from + QPoint(step["dx"].toInt(), step["dy"].toInt());
    const int ms = step["ms"].toInt(400);
    const bool release = step["release"].toBool(true);
    QTest::mouseMove(m_window, from);
    QTest::mousePress(m_window, Qt::LeftButton, {}, from);
    auto* animation = new QVariantAnimation(m_window);
    animation->setStartValue(QPointF(from));
    animation->setEndValue(QPointF(to));
    animation->setDuration(ms);
    if (step["ease"].toBool(false))
        animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(animation, &QVariantAnimation::valueChanged, m_window, [this](const QVariant& value) { QTest::mouseMove(m_window, value.toPointF().toPoint()); });
    m_frames.begin();
    const Cost before = cost();
    connect(animation, &QVariantAnimation::finished, m_window, [this, step, to, release, animation, proceed, before] {
        if (release)
            QTest::mouseRelease(m_window, Qt::LeftButton, {}, to);
        animation->deleteLater();
        // Keep measuring through the inertia that follows the release.
        QTimer::singleShot(step["after"].toInt(0), m_window, [this, step, proceed, before] {
            QJsonObject row = m_frames.end(refresh());
            row["spent"] = spentSince(before);
            note(step, row);
            proceed();
        });
    });
    animation->start();
}

void UiDriver::animate(const QJsonObject& step, const std::function<void()>& proceed)
{
    QQuickItem* item = find(m_window->contentItem(), step["object"].toString());
    if (!item) {
        note(step, { { "error", "target not found" } });
        proceed();
        return;
    }
    const QByteArray property = step["property"].toString("contentY").toLatin1();
    auto* animation = new QVariantAnimation(m_window);
    animation->setStartValue(step.contains("from") ? step["from"].toDouble() : item->property(property).toDouble());
    animation->setEndValue(step["to"].toDouble());
    animation->setDuration(step["ms"].toInt(2000));
    connect(animation, &QVariantAnimation::valueChanged, item, [item, property](const QVariant& value) { item->setProperty(property, value); });
    m_frames.begin();
    const Cost before = cost();
    connect(animation, &QVariantAnimation::finished, m_window, [this, step, animation, proceed, before] {
        animation->deleteLater();
        QJsonObject row = m_frames.end(refresh());
        row["spent"] = spentSince(before);
        note(step, row);
        proceed();
    });
    animation->start();
}

// The first thing on screen that is still on its way: a picture being read, a page being made, a grey placeholder.
static QString stillComing(const QQuickItem* item, const QRectF& window)
{
    if (!item->isVisible() || item->opacity() < 0.01)
        return {};
    const QString type = QString::fromLatin1(item->metaObject()->className());
    const bool onScreen = item->mapRectToScene(QRectF(0, 0, item->width(), item->height())).intersects(window);
    if (onScreen && type.contains(QLatin1String("Skeleton")))
        return type;
    // Image.Loading and Loader.Loading are both 2.
    if ((item->inherits("QQuickImageBase") && onScreen) || item->inherits("QQuickLoader")) {
        if (item->property("status").toInt() == 2)
            return type + QLatin1Char(' ') + item->property("source").toUrl().toDisplayString();
    }
    // A clipped list keeps rows ready above and below what it shows; those are nobody's business here.
    if (item->clip() && !onScreen)
        return {};
    const QList<QQuickItem*> children = item->childItems();
    for (const QQuickItem* child : children) {
        if (const QString still = stillComing(child, window); !still.isEmpty())
            return still;
    }
    return {};
}

void UiDriver::whenSettled(int limitMs, const std::function<void(const QString& still)>& then)
{
    auto waited = std::make_shared<QElapsedTimer>();
    auto calm = std::make_shared<QElapsedTimer>();
    auto stood = std::make_shared<QElapsedTimer>();
    auto last = std::make_shared<QImage>();
    waited->start();
    calm->start();
    auto* poll = new QTimer(m_window);
    poll->setInterval(100);
    connect(poll, &QTimer::timeout, m_window, [this, limitMs, waited, calm, stood, last, poll, then] {
        const QString still = stillComing(m_window->contentItem(), QRectF(0, 0, m_window->width(), m_window->height()));
        if (!still.isEmpty()) {
            calm->restart();
            poll->setProperty("alike", 0);
        }
        // Nearly a second with nothing on its way: one picture often asks for the next, and a cover fades in.
        const bool late = waited->elapsed() >= limitMs;
        if (calm->elapsed() < 900 && !late)
            return;
        // Then the picture itself has to stand still: a cover still fading in, a list whose files are being read.
        // Something that always moves, like the player in the wardrobe, is given eight seconds and then taken as it is.
        if (!late && calm->elapsed() < 8900) {
            if (stood->isValid() && stood->elapsed() < 500)
                return;
            const QImage image = m_window->grabWindow();
            const bool same = !last->isNull() && image == *last;
            *last = image;
            // The first look, or it changed: look again in half a second. Three alike in a row are enough.
            const int alike = same ? poll->property("alike").toInt() + 1 : 0;
            poll->setProperty("alike", alike);
            stood->restart();
            if (alike < 2)
                return;
        }
        poll->stop();
        poll->deleteLater();
        then(still);
    });
    poll->start();
}

void UiDriver::shot(const QString& name)
{
    const QImage image = m_window->grabWindow();
    const QString path = QDir(m_out).filePath(name + QStringLiteral(".png"));
    image.save(path);
    m_results.append(QJsonObject{ { "do", "shot" }, { "name", name }, { "file", path }, { "w", image.width() }, { "h", image.height() } });
}

void UiDriver::note(const QJsonObject& step, const QJsonObject& data)
{
    QJsonObject row = data;
    row["do"] = step["do"];
    row["atMs"] = static_cast<double>(sinceProcessStart());
    if (step.contains("name"))
        row["name"] = step["name"];
    if (step.contains("cmd"))
        row["cmd"] = step["cmd"];
    m_results.append(row);
}

void UiDriver::windowClosed()
{
    m_results.append(QJsonObject{ { "do", "closed" }, { "closed", true }, { "atMs", static_cast<double>(sinceProcessStart()) } });
    finish(false, !m_natural);
}

void UiDriver::finish(bool timedOut, bool leave)
{
    if (g_finished.exchange(true))
        return;

    QJsonObject doc;
    doc["steps"] = m_results;
    doc["shell"] = QStringLiteral("launcher");
    // From the moment the system created the process.
    doc["startupMs"] = static_cast<double>(m_loadedAt);
    doc["firstFrameMs"] = static_cast<double>(m_firstFrameAt);
    if (timedOut)
        doc["timedOut"] = true;
    QJsonArray warnings;
    for (const QString& warning : std::as_const(m_warnings))
        warnings.append(warning);
    doc["qmlWarnings"] = warnings;
    writeResultsFile(doc);
    // The scene is gone before the process ends, but a dialog that is open would
    // keep a plain quit from returning, so a run that timed out leaves for good.
    if (timedOut)
        leaveAfter(2000, 2);
    // The launcher ends itself, or the watchdog from guardWidgets does, and the caller sees which.
    if (!leave)
        return;
    // A turn later: this can be reached from inside the window's close, and leaving takes the
    // scene (and this driver) away at once.
    const int code = timedOut ? 2 : 0;
    QTimer::singleShot(0, qApp, [code] { QCoreApplication::exit(code); });
}

}  // namespace Portal
