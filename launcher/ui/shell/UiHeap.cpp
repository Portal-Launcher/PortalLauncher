// SPDX-License-Identifier: GPL-3.0-only
#include "UiHeap.h"

#include <QFile>
#include <QHash>
#include <QTextStream>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dbghelp.h>
#include <timeapi.h>
#include <tlhelp32.h>

#include <array>
#include <atomic>
#include <utility>
#pragma comment(lib, "winmm.lib")
#endif

namespace Portal::UiHeap {

#ifdef Q_OS_WIN
namespace {

constexpr int kDepth = 40;

struct Sample {
    void* block;  // null: free, 1: was used
    size_t bytes;
    USHORT depth;
    void* stack[kDepth];
};

// A table of its own, outside the heap it watches.
constexpr size_t kSlots = 1 << 17;
Sample* s_samples = nullptr;
size_t s_every = 32768;
SRWLOCK s_lock = SRWLOCK_INIT;
thread_local size_t t_left = 0;
thread_local bool t_inside = false;

using Alloc = LPVOID(WINAPI*)(HANDLE, DWORD, SIZE_T);
using ReAlloc = LPVOID(WINAPI*)(HANDLE, DWORD, LPVOID, SIZE_T);
using Free = BOOL(WINAPI*)(HANDLE, DWORD, LPVOID);
Alloc s_alloc = nullptr;
ReAlloc s_realloc = nullptr;
Free s_free = nullptr;

size_t slotOf(const void* block)
{
    return ((reinterpret_cast<size_t>(block) >> 4) * 0x9E3779B97F4A7C15ull) >> 47;
}

void took(void* block, size_t bytes)
{
    if (!block || t_inside)
        return;
    if (t_left > bytes) {
        t_left -= bytes;
        return;
    }
    t_left = s_every;
    t_inside = true;
    Sample sample{};
    sample.block = block;
    sample.bytes = bytes > s_every ? bytes : s_every;
    sample.depth = RtlCaptureStackBackTrace(2, kDepth, sample.stack, nullptr);
    AcquireSRWLockExclusive(&s_lock);
    size_t at = slotOf(block);
    for (int i = 0; i < 4096; i++, at = (at + 1) % kSlots) {
        if (reinterpret_cast<size_t>(s_samples[at].block) <= 1) {
            s_samples[at] = sample;
            break;
        }
    }
    ReleaseSRWLockExclusive(&s_lock);
    t_inside = false;
}

void gave(const void* block)
{
    if (!block || t_inside)
        return;
    AcquireSRWLockExclusive(&s_lock);
    size_t at = slotOf(block);
    for (int i = 0; i < 4096 && s_samples[at].block; i++, at = (at + 1) % kSlots) {
        if (s_samples[at].block == block) {
            s_samples[at].block = reinterpret_cast<void*>(1);
            break;
        }
    }
    ReleaseSRWLockExclusive(&s_lock);
}

LPVOID WINAPI onAlloc(HANDLE heap, DWORD flags, SIZE_T bytes)
{
    void* block = s_alloc(heap, flags, bytes);
    took(block, bytes);
    return block;
}

LPVOID WINAPI onReAlloc(HANDLE heap, DWORD flags, LPVOID old, SIZE_T bytes)
{
    gave(old);
    void* block = s_realloc(heap, flags, old, bytes);
    took(block, bytes);
    return block;
}

BOOL WINAPI onFree(HANDLE heap, DWORD flags, LPVOID block)
{
    gave(block);
    return s_free(heap, flags, block);
}

// Every malloc and new in the process ends in the C runtime's calls to these three.
template <typename F>
void swap(HMODULE module, const char* name, F with, F& was)
{
    was = reinterpret_cast<F>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), name));
    auto* base = reinterpret_cast<BYTE*>(module);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto* from = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); from->Name; from++) {
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + from->OriginalFirstThunk);
        auto* calls = reinterpret_cast<IMAGE_THUNK_DATA*>(base + from->FirstThunk);
        for (; names->u1.AddressOfData; names++, calls++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) ||
                strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name, name) != 0)
                continue;
            DWORD old = 0;
            VirtualProtect(&calls->u1.Function, sizeof(void*), PAGE_READWRITE, &old);
            was = reinterpret_cast<F>(calls->u1.Function);
            calls->u1.Function = reinterpret_cast<ULONGLONG>(with);
            VirtualProtect(&calls->u1.Function, sizeof(void*), old, &old);
        }
    }
}

QString nameOf(void* address, QHash<void*, QString>& known)
{
    if (const auto it = known.constFind(address); it != known.cend())
        return *it;
    QString name;
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(address), &module);
    wchar_t file[MAX_PATH] = L"?";
    if (module)
        GetModuleFileNameW(module, file, MAX_PATH);
    name = QString::fromWCharArray(file).section(QLatin1Char('\\'), -1);
    alignas(SYMBOL_INFOW) char room[sizeof(SYMBOL_INFOW) + 1024]{};
    auto* symbol = reinterpret_cast<SYMBOL_INFOW*>(room);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFOW);
    symbol->MaxNameLen = 500;
    DWORD64 off = 0;
    if (SymFromAddrW(GetCurrentProcess(), reinterpret_cast<DWORD64>(address), &off, symbol))
        name += QLatin1Char('!') + QString::fromWCharArray(symbol->Name).replace(QLatin1Char(';'), QLatin1Char(','));
    known.insert(address, name);
    return name;
}

// ---- where the time goes

struct Look {
    DWORD at;
    DWORD thread;
    int depth;
    void* stack[kDepth * 2];
};
constexpr int kLooks = 60000;
Look* s_looks = nullptr;
std::atomic<int> s_looked{ 0 };
DWORD s_start = 0;

void look(HANDLE thread, DWORD id)
{
    if (s_looked >= kLooks || SuspendThread(thread) == DWORD(-1))
        return;
    Look& look = s_looks[s_looked];
    CONTEXT context{};
    context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    look.depth = 0;
    look.thread = id;
    look.at = GetTickCount() - s_start;
    if (GetThreadContext(thread, &context)) {
        while (context.Rip && look.depth < kDepth * 2) {
            look.stack[look.depth++] = reinterpret_cast<void*>(context.Rip);
            DWORD64 base = 0;
            PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &base, nullptr);
            if (!function) {
                // Nothing was pushed by a function without an entry but the way back.
                if (look.depth > 1)
                    break;
                context.Rip = *reinterpret_cast<DWORD64*>(context.Rsp);
                context.Rsp += 8;
                continue;
            }
            void* handler = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &handler, &frame, nullptr);
        }
    }
    ResumeThread(thread);
    s_looked++;
}

// The window's thread every time, and with 2 the other threads as well: for who it is waiting for.
DWORD WINAPI watch(LPVOID main)
{
    const bool all = qEnvironmentVariableIntValue("PORTAL_UI_CPU") == 2;
    const DWORD mainId = GetThreadId(main);
    std::array<std::pair<HANDLE, DWORD>, 128> others{};
    size_t count = 0;
    timeBeginPeriod(1);
    for (int round = 0; s_looked < kLooks; round++) {
        Sleep(1);
        look(main, mainId);
        if (!all)
            continue;
        if (round % 10 == 0) {
            for (size_t i = 0; i < count; i++)
                CloseHandle(others[i].first);
            count = 0;
            HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            THREADENTRY32 entry{};
            entry.dwSize = sizeof(entry);
            for (BOOL more = Thread32First(list, &entry); more && count < others.size(); more = Thread32Next(list, &entry)) {
                if (entry.th32OwnerProcessID != GetCurrentProcessId() || entry.th32ThreadID == mainId || entry.th32ThreadID == GetCurrentThreadId())
                    continue;
                if (HANDLE thread = OpenThread(THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME | THREAD_QUERY_INFORMATION, FALSE, entry.th32ThreadID))
                    others[count++] = { thread, entry.th32ThreadID };
            }
            CloseHandle(list);
        }
        for (size_t i = 0; i < count; i++)
            look(others[i].first, others[i].second);
    }
    return 0;
}

}  // namespace
#endif

void begin()
{
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsSet("PORTAL_UI_CPU") && !s_looks) {
        s_looks = static_cast<Look*>(VirtualAlloc(nullptr, kLooks * sizeof(Look), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        s_start = GetTickCount();
        HANDLE own = nullptr;
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &own, 0, FALSE, DUPLICATE_SAME_ACCESS);
        if (HANDLE thread = s_looks ? CreateThread(nullptr, 0, watch, own, 0, nullptr) : nullptr)
            CloseHandle(thread);
    }
    const int every = qEnvironmentVariableIntValue("PORTAL_UI_HEAP");
    HMODULE runtime = GetModuleHandleW(L"ucrtbase.dll");
    if (every <= 0 || s_samples || !runtime)
        return;
    s_every = static_cast<size_t>(every);
    s_samples = static_cast<Sample*>(VirtualAlloc(nullptr, kSlots * sizeof(Sample), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!s_samples)
        return;
    swap<Alloc>(runtime, "HeapAlloc", onAlloc, s_alloc);
    swap<ReAlloc>(runtime, "HeapReAlloc", onReAlloc, s_realloc);
    swap<Free>(runtime, "HeapFree", onFree, s_free);
#endif
}

bool running()
{
#ifdef Q_OS_WIN
    return s_samples != nullptr;
#else
    return false;
#endif
}

bool write(const QString& path)
{
#ifdef Q_OS_WIN
    if (!s_samples)
        return false;
    t_inside = true;
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize(GetCurrentProcess(), nullptr, TRUE);
    SymRefreshModuleList(GetCurrentProcess());
    QHash<void*, QString> known;
    QHash<QString, qint64> held;
    AcquireSRWLockShared(&s_lock);
    for (size_t i = 0; i < kSlots; i++) {
        const Sample& sample = s_samples[i];
        if (reinterpret_cast<size_t>(sample.block) <= 1)
            continue;
        QStringList stack;
        for (int f = sample.depth - 1; f >= 0; f--)
            stack << nameOf(sample.stack[f], known);
        held[stack.join(QLatin1Char(';'))] += static_cast<qint64>(sample.bytes);
    }
    ReleaseSRWLockShared(&s_lock);
    QFile file(path);
    const bool open = file.open(QIODevice::WriteOnly | QIODevice::Text);
    if (open) {
        QTextStream out(&file);
        for (auto it = held.cbegin(); it != held.cend(); ++it)
            out << it.key() << ' ' << it.value() << '\n';
    }
    t_inside = false;
    return open;
#else
    Q_UNUSED(path)
    return false;
#endif
}

bool writeBusy(const QString& path, int from, int to)
{
#ifdef Q_OS_WIN
    if (!s_looks)
        return false;
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize(GetCurrentProcess(), nullptr, TRUE);
    SymRefreshModuleList(GetCurrentProcess());
    QHash<void*, QString> known;
    QHash<QString, int> seen;
    const int looked = s_looked;
    for (int i = 0; i < looked; i++) {
        const Look& look = s_looks[i];
        if (int(look.at) < from || int(look.at) > to)
            continue;
        QStringList stack{ QString::number(look.thread) };
        for (int f = look.depth - 1; f >= 0; f--)
            stack << nameOf(look.stack[f], known);
        seen[stack.join(QLatin1Char(';'))]++;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    QTextStream out(&file);
    for (auto it = seen.cbegin(); it != seen.cend(); ++it)
        out << it.key() << ' ' << it.value() << '\n';
    return true;
#else
    Q_UNUSED(path)
    Q_UNUSED(from)
    Q_UNUSED(to)
    return false;
#endif
}

}  // namespace Portal::UiHeap
