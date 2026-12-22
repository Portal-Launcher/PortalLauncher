// SPDX-License-Identifier: GPL-3.0-only
#include "CrashGuard.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <exception>

#include <QDir>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h first: these need its types.
#include <dbghelp.h>
#include <tlhelp32.h>
#include <csignal>
#pragma comment(lib, "dbghelp.lib")
#else
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#if __has_include(<execinfo.h>)
#include <execinfo.h>
#define PORTAL_HAS_BACKTRACE 1
#endif
#endif

namespace CrashGuard {

namespace {

// The report's format, so the reader of an older or newer one knows what it holds.
constexpr int kFormat = 1;

// The last lines of the log, written in turn into the slot after the last one.
constexpr int kRingLines = 80;
constexpr int kRingWidth = 400;
char g_ring[kRingLines][kRingWidth];
std::atomic<unsigned> g_ringNext{ 0 };

char g_facts[2048];
char g_reason[1024];
std::atomic<bool> g_done{ false };
std::atomic<void (*)(unsigned long)> g_lastWord{ nullptr };

#if defined(Q_OS_WIN)
// Whose crash is being written, who writes it, and that it is done.
std::atomic<unsigned long> g_reporter{ 0 };
std::atomic<unsigned long> g_writer{ 0 };
std::atomic<bool> g_written{ false };

void lastWord(unsigned long code)
{
    if (auto* said = g_lastWord.load())
        said(code);
}
#endif

// A line built in place, without the heap.
struct Line {
    char text[2048];
    size_t size = 0;

    void add(const char* s)
    {
        while (s && *s && size < sizeof(text) - 1)
            text[size++] = *s++;
        text[size] = 0;
    }
    template <typename... Args>
    void format(const char* pattern, Args... args)
    {
        const int wrote = std::snprintf(text + size, sizeof(text) - size, pattern, args...);
        if (wrote > 0)
            size = std::min(sizeof(text) - 1, size + static_cast<size_t>(wrote));
    }
    void clear()
    {
        size = 0;
        text[0] = 0;
    }
};

// What an exception code means, by the name Windows gives it; a person sees the plain words the reader makes of it.
const char* codeName(unsigned long code)
{
    switch (code) {
        case 0xC0000005: return "EXCEPTION_ACCESS_VIOLATION";
        case 0xC00000FD: return "EXCEPTION_STACK_OVERFLOW";
        case 0xC0000094: return "EXCEPTION_INT_DIVIDE_BY_ZERO";
        case 0xC000001D: return "EXCEPTION_ILLEGAL_INSTRUCTION";
        case 0xC0000096: return "EXCEPTION_PRIV_INSTRUCTION";
        case 0xC0000006: return "EXCEPTION_IN_PAGE_ERROR";
        case 0xC0000017: return "STATUS_NO_MEMORY";
        case 0xC0000409: return "STATUS_STACK_BUFFER_OVERRUN";
        case 0xC0000374: return "STATUS_HEAP_CORRUPTION";
        case 0xC0000602: return "STATUS_FAIL_FAST_EXCEPTION";
        case 0xE06D7363: return "CPP_EXCEPTION";
        case 0x80000003: return "EXCEPTION_BREAKPOINT";
        case 0xC000008C: return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
        case 0xC000008E: return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
        case 0xC0000025: return "EXCEPTION_NONCONTINUABLE_EXCEPTION";
        // Not Windows' own: the ways out that are not an exception, given codes of their own here.
        case 0xE0000001: return "UNCAUGHT_EXCEPTION";
        case 0xE0000002: return "PURE_VIRTUAL_CALL";
        case 0xE0000003: return "INVALID_PARAMETER";
        case 0xE0000004: return "ABORT";
        case 0xE0000005: return "SIGSEGV";
        case 0xE0000006: return "SIGBUS";
        case 0xE0000007: return "SIGFPE";
        case 0xE0000008: return "SIGILL";
        case 0xE0000009: return "FATAL_ERROR";
        default: return "UNKNOWN";
    }
}

void copyInto(char* to, size_t size, const QByteArray& from)
{
    const size_t n = std::min(size - 1, static_cast<size_t>(from.size()));
    std::memcpy(to, from.constData(), n);
    to[n] = 0;
}

#if defined(Q_OS_WIN)

const char* baseName(const char* path)
{
    const char* name = path;
    for (const char* p = path; *p; p++) {
        if (*p == '\\' || *p == '/')
            name = p + 1;
    }
    return name;
}

wchar_t g_folder[MAX_PATH * 2];
// Which symbol file this build's addresses belong to: "portallauncher.pdb 3F2A...1", as a symbol server names it.
char g_symbols[160];
ULONGLONG g_startTick = 0;
DWORD g_mainThread = 0;

HANDLE g_out = INVALID_HANDLE_VALUE;

void put(const char* text, size_t size)
{
    if (g_out == INVALID_HANDLE_VALUE || size == 0)
        return;
    DWORD wrote = 0;
    WriteFile(g_out, text, static_cast<DWORD>(size), &wrote, nullptr);
}
void put(const Line& line)
{
    put(line.text, line.size);
}
void put(const char* text)
{
    put(text, std::strlen(text));
}

// The module an address is in, by file name, and how far into it.
void describe(HANDLE process, DWORD64 address, Line& line)
{
    char module[MAX_PATH] = "?";
    DWORD64 base = 0;
    HMODULE handle = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(static_cast<uintptr_t>(address)), &handle) &&
        handle) {
        GetModuleFileNameA(handle, module, MAX_PATH);
        base = static_cast<DWORD64>(reinterpret_cast<uintptr_t>(handle));
    }
    line.format("%s+0x%llx", baseName(module), static_cast<unsigned long long>(address - base));

    alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256] = {};
    auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 255;
    DWORD64 displacement = 0;
    if (SymFromAddr(process, address, &displacement, symbol))
        line.format("  %s+0x%llx", symbol->Name, static_cast<unsigned long long>(displacement));
    IMAGEHLP_LINE64 source = {};
    source.SizeOfStruct = sizeof(source);
    DWORD column = 0;
    if (SymGetLineFromAddr64(process, address, &column, &source) && source.FileName)
        line.format("  (%s:%lu)", baseName(source.FileName), source.LineNumber);
}

struct Job {
    unsigned long code = 0;
    EXCEPTION_POINTERS* pointers = nullptr;
    CONTEXT context = {};
    bool haveContext = false;
    DWORD thread = 0;
};
Job g_job;

void writeStack(HANDLE process, HANDLE thread, const CONTEXT* from)
{
    // StackWalk64 changes the context as it goes, so it gets a copy.
    CONTEXT context = *from;
    STACKFRAME64 frame = {};
    DWORD machine = 0;
#if defined(_M_X64)
    machine = IMAGE_FILE_MACHINE_AMD64;
    frame.AddrPC.Offset = context.Rip;
    frame.AddrFrame.Offset = context.Rbp;
    frame.AddrStack.Offset = context.Rsp;
#elif defined(_M_ARM64)
    machine = IMAGE_FILE_MACHINE_ARM64;
    frame.AddrPC.Offset = context.Pc;
    frame.AddrFrame.Offset = context.Fp;
    frame.AddrStack.Offset = context.Sp;
#elif defined(_M_IX86)
    machine = IMAGE_FILE_MACHINE_I386;
    frame.AddrPC.Offset = context.Eip;
    frame.AddrFrame.Offset = context.Ebp;
    frame.AddrStack.Offset = context.Esp;
#endif
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Mode = AddrModeFlat;
    if (machine == 0)
        return;

    Line line;
    for (int depth = 0; depth < 64; depth++) {
        if (!StackWalk64(machine, process, thread, &frame, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr))
            break;
        if (frame.AddrPC.Offset == 0)
            break;
        line.clear();
        line.add("  ");
        describe(process, frame.AddrPC.Offset, line);
        line.add("\n");
        put(line);
    }
}

// The exe names its symbol file in its own debug directory (the "RSDS" record the linker writes). Read once at
// start, so a report can say exactly which release's symbols turn its addresses into functions and lines.
void readSymbolsId()
{
    const auto* base = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    if (!base)
        return;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
        return;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE)
        return;
    const IMAGE_DATA_DIRECTORY& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    if (!directory.VirtualAddress || directory.Size < sizeof(IMAGE_DEBUG_DIRECTORY))
        return;
    const auto* entries = reinterpret_cast<const IMAGE_DEBUG_DIRECTORY*>(base + directory.VirtualAddress);
    const DWORD count = directory.Size / sizeof(IMAGE_DEBUG_DIRECTORY);
    for (DWORD i = 0; i < count; i++) {
        const IMAGE_DEBUG_DIRECTORY& entry = entries[i];
        if (entry.Type != IMAGE_DEBUG_TYPE_CODEVIEW || !entry.AddressOfRawData || entry.SizeOfData < 25)
            continue;
        const unsigned char* record = base + entry.AddressOfRawData;
        if (std::memcmp(record, "RSDS", 4) != 0)
            continue;
        GUID guid;
        DWORD age = 0;
        std::memcpy(&guid, record + 4, sizeof(guid));
        std::memcpy(&age, record + 20, sizeof(age));
        // The path is written in full unless the build asked for the name only; either way only the name is kept.
        char path[MAX_PATH] = {};
        const size_t room = std::min<size_t>(entry.SizeOfData - 24, sizeof(path) - 1);
        std::memcpy(path, record + 24, room);
        Line line;
        line.format("%s %08lX%04X%04X", baseName(path), static_cast<unsigned long>(guid.Data1), static_cast<unsigned>(guid.Data2),
                    static_cast<unsigned>(guid.Data3));
        for (const unsigned char byte : guid.Data4)
            line.format("%02X", static_cast<unsigned>(byte));
        line.format("%lX", static_cast<unsigned long>(age));
        copyInto(g_symbols, sizeof(g_symbols), QByteArray(line.text, static_cast<qsizetype>(line.size)));
        return;
    }
}

void writeModules()
{
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snapshot == INVALID_HANDLE_VALUE)
        return;
    MODULEENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    Line line;
    for (BOOL more = Module32FirstW(snapshot, &entry); more; more = Module32NextW(snapshot, &entry)) {
        line.clear();
        // The name alone: the folder a module came from would name the person's account.
        char name[MAX_PATH] = {};
        WideCharToMultiByte(CP_UTF8, 0, entry.szModule, -1, name, sizeof(name), nullptr, nullptr);
        line.format("  %s  0x%llx  %lu\n", name, static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(entry.modBaseAddr)),
                    static_cast<unsigned long>(entry.modBaseSize));
        put(line);
    }
    CloseHandle(snapshot);
}

void writeRing()
{
    const unsigned next = g_ringNext.load();
    const unsigned count = std::min<unsigned>(next, kRingLines);
    for (unsigned i = next - count; i != next; i++) {
        const char* text = g_ring[i % kRingLines];
        put("  ");
        put(text);
        put("\n");
    }
}

DWORD WINAPI writeReport(LPVOID)
{
    const Job& job = g_job;
    SYSTEMTIME now;
    GetLocalTime(&now);

    wchar_t stem[MAX_PATH * 2 + 64];
    const unsigned year = now.wYear, month = now.wMonth, day = now.wDay, hour = now.wHour, minute = now.wMinute, second = now.wSecond;
    swprintf(stem, sizeof(stem) / sizeof(stem[0]), L"%ls\\portal-%04u-%02u-%02u_%02u-%02u-%02u", g_folder, year, month, day, hour, minute,
             second);
    wchar_t path[MAX_PATH * 2 + 80];
    // Written under a name of its own until it is whole, so the next start never reads half a report.
    swprintf(path, sizeof(path) / sizeof(path[0]), L"%ls.txt.part", stem);
    g_out = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    const HANDLE process = GetCurrentProcess();
    HANDLE thread = OpenThread(THREAD_ALL_ACCESS, FALSE, job.thread);

    Line line;
    line.format("Portal Launcher crash report\nformat: %d\n", kFormat);
    line.format("when: %04u-%02u-%02uT%02u:%02u:%02u\n", year, month, day, hour, minute, second);
    line.format("uptime: %llu\n", static_cast<unsigned long long>((GetTickCount64() - g_startTick) / 1000));
    line.format("what: %s (0x%08lx)\n", codeName(job.code), job.code);
    line.format("thread: %s\n", job.thread == g_mainThread ? "main" : "other");
    put(line);

    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS);
    // Only the symbols beside the program: never a symbol server, which would send who-knows-what over the network.
    wchar_t own[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, own, MAX_PATH);
    if (wchar_t* slash = wcsrchr(own, L'\\'))
        *slash = 0;
    SymInitializeW(process, own, TRUE);

    DWORD64 at = 0;
    if (job.pointers && job.pointers->ExceptionRecord)
        at = static_cast<DWORD64>(reinterpret_cast<uintptr_t>(job.pointers->ExceptionRecord->ExceptionAddress));
    else if (job.haveContext) {
#if defined(_M_X64)
        at = job.context.Rip;
#elif defined(_M_ARM64)
        at = job.context.Pc;
#elif defined(_M_IX86)
        at = job.context.Eip;
#endif
    }
    if (at != 0) {
        line.clear();
        line.add("where: ");
        describe(process, at, line);
        line.add("\n");
        put(line);
    }
    if (job.pointers && job.pointers->ExceptionRecord) {
        const EXCEPTION_RECORD* record = job.pointers->ExceptionRecord;
        if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2) {
            line.clear();
            const ULONG_PTR kind = record->ExceptionInformation[0];
            line.format("access: %s 0x%llx\n", kind == 1 ? "writing" : kind == 8 ? "executing" : "reading",
                        static_cast<unsigned long long>(record->ExceptionInformation[1]));
            put(line);
        }
    }
    if (g_reason[0]) {
        put("reason: ");
        put(g_reason);
        put("\n");
    }
    put(g_facts);
    if (g_symbols[0]) {
        put("symbols: ");
        put(g_symbols);
        put("\n");
    }

    put("\nstack:\n");
    if (job.pointers && job.pointers->ContextRecord)
        writeStack(process, thread ? thread : GetCurrentThread(), job.pointers->ContextRecord);
    else if (job.haveContext)
        writeStack(process, thread ? thread : GetCurrentThread(), &job.context);

    put("\nmodules:\n");
    writeModules();

    put("\nlog:\n");
    writeRing();

    CloseHandle(g_out);
    g_out = INVALID_HANDLE_VALUE;
    wchar_t finished[MAX_PATH * 2 + 80];
    swprintf(finished, sizeof(finished) / sizeof(finished[0]), L"%ls.txt", stem);
    MoveFileExW(path, finished, MOVEFILE_REPLACE_EXISTING);

    // A small dump of the threads' stacks, for a developer with the build's symbols. It is left on this PC.
    swprintf(path, sizeof(path) / sizeof(path[0]), L"%ls.dmp", stem);
    const HANDLE dump = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (dump != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION exception = {};
        exception.ThreadId = job.thread;
        exception.ExceptionPointers = job.pointers;
        exception.ClientPointers = FALSE;
        MiniDumpWriteDump(process, GetCurrentProcessId(), dump,
                          static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules),
                          job.pointers ? &exception : nullptr, nullptr, nullptr);
        CloseHandle(dump);
    }

    SymCleanup(process);
    if (thread)
        CloseHandle(thread);
    return 0;
}

// The report is written on a thread of its own: the one that failed may have no stack left.
void report(unsigned long code, EXCEPTION_POINTERS* pointers, const CONTEXT* context)
{
    if (g_done.exchange(true)) {
        // Another thread is having its report written, and coming back from here ends the process under it. The two
        // that write it do not wait for themselves.
        const DWORD self = GetCurrentThreadId();
        for (int i = 0; i < 60 * 50 && !g_written && self != g_reporter && self != g_writer; i++)
            Sleep(20);
        return;
    }
    g_reporter = GetCurrentThreadId();
    g_job.code = code;
    g_job.pointers = pointers;
    g_job.thread = GetCurrentThreadId();
    if (context) {
        g_job.context = *context;
        g_job.haveContext = true;
    }
    DWORD writerId = 0;
    const HANDLE writer = CreateThread(nullptr, 1024 * 1024, writeReport, nullptr, CREATE_SUSPENDED, &writerId);
    if (writer) {
        g_writer = writerId;
        ResumeThread(writer);
        WaitForSingleObject(writer, 60 * 1000);
        CloseHandle(writer);
    } else {
        writeReport(nullptr);
    }
    g_written = true;
}

// A way out that is no exception: the stack is the one of the caller, as it is now.
[[noreturn]] void reportHereAndStop(unsigned long code)
{
    CONTEXT context = {};
    RtlCaptureContext(&context);
    report(code, nullptr, &context);
    lastWord(code);
    TerminateProcess(GetCurrentProcess(), 3);
    for (;;) {
    }
}

LONG WINAPI onException(EXCEPTION_POINTERS* pointers)
{
    const unsigned long code = pointers && pointers->ExceptionRecord ? pointers->ExceptionRecord->ExceptionCode : 0;
    // A debugger's own stop is not a crash.
    if (code == EXCEPTION_BREAKPOINT && IsDebuggerPresent())
        return EXCEPTION_CONTINUE_SEARCH;
    report(code, pointers, nullptr);
    // Portal ends here, without Windows' own box: the next start says what happened, in Portal's words.
    return EXCEPTION_EXECUTE_HANDLER;
}

void onTerminate()
{
    // The words of the exception nobody caught, when it says any.
    if (const std::exception_ptr current = std::current_exception()) {
        try {
            std::rethrow_exception(current);
        } catch (const std::exception& e) {
            if (!g_reason[0])
                copyInto(g_reason, sizeof(g_reason), QByteArray("uncaught exception: ") + e.what());
        } catch (...) {
            if (!g_reason[0])
                copyInto(g_reason, sizeof(g_reason), QByteArray("uncaught exception of an unknown type"));
        }
    }
    reportHereAndStop(0xE0000001);
}

void onPureCall()
{
    reportHereAndStop(0xE0000002);
}

void onInvalidParameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
{
    reportHereAndStop(0xE0000003);
}

void onAbort(int)
{
    reportHereAndStop(0xE0000004);
}

#else  // POSIX

char g_folder[4096];
std::time_t g_start = 0;

int g_fd = -1;

void put(const char* text, size_t size)
{
    while (g_fd >= 0 && size > 0) {
        const ssize_t wrote = ::write(g_fd, text, size);
        if (wrote <= 0)
            return;
        text += wrote;
        size -= static_cast<size_t>(wrote);
    }
}
void put(const char* text)
{
    put(text, std::strlen(text));
}
void put(const Line& line)
{
    put(line.text, line.size);
}

unsigned long codeOf(int signal)
{
    switch (signal) {
        case SIGSEGV: return 0xE0000005;
        case SIGBUS: return 0xE0000006;
        case SIGFPE: return 0xE0000007;
        case SIGILL: return 0xE0000008;
        case SIGABRT: return 0xE0000004;
        default: return 0;
    }
}

void writeReport(unsigned long code, void* address)
{
    const std::time_t now = std::time(nullptr);
    std::tm local = {};
    localtime_r(&now, &local);

    char stem[4200];
    std::snprintf(stem, sizeof(stem), "%s/portal-%04d-%02d-%02d_%02d-%02d-%02d", g_folder, local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                  local.tm_hour, local.tm_min, local.tm_sec);
    char path[4300];
    std::snprintf(path, sizeof(path), "%s.txt.part", stem);
    g_fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);

    Line line;
    line.format("Portal Launcher crash report\nformat: %d\n", kFormat);
    line.format("when: %04d-%02d-%02dT%02d:%02d:%02d\n", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min,
                local.tm_sec);
    line.format("uptime: %lld\n", static_cast<long long>(now - g_start));
    line.format("what: %s (0x%08lx)\n", codeName(code), code);
    if (address)
        line.format("access: reading 0x%llx\n", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(address)));
    put(line);
    if (g_reason[0]) {
        put("reason: ");
        put(g_reason);
        put("\n");
    }
    put(g_facts);

    put("\nstack:\n");
#ifdef PORTAL_HAS_BACKTRACE
    void* frames[64];
    const int count = backtrace(frames, 64);
    // Each frame as the system names it; a developer can turn the offsets into lines with the build's symbols.
    backtrace_symbols_fd(frames, count, g_fd);
#endif

    put("\nlog:\n");
    const unsigned next = g_ringNext.load();
    const unsigned count2 = std::min<unsigned>(next, kRingLines);
    for (unsigned i = next - count2; i != next; i++) {
        put("  ");
        put(g_ring[i % kRingLines]);
        put("\n");
    }
    ::close(g_fd);
    g_fd = -1;
    char finished[4300];
    std::snprintf(finished, sizeof(finished), "%s.txt", stem);
    ::rename(path, finished);
}

void onSignal(int signal, siginfo_t* info, void*)
{
    if (!g_done.exchange(true))
        writeReport(codeOf(signal), signal == SIGABRT ? nullptr : (info ? info->si_addr : nullptr));
    // The system's own ending after that, so a core dump or the system's crash reporter still sees it.
    struct sigaction plain = {};
    plain.sa_handler = SIG_DFL;
    sigemptyset(&plain.sa_mask);
    sigaction(signal, &plain, nullptr);
    raise(signal);
}

void onTerminate()
{
    if (const std::exception_ptr current = std::current_exception()) {
        try {
            std::rethrow_exception(current);
        } catch (const std::exception& e) {
            if (!g_reason[0])
                copyInto(g_reason, sizeof(g_reason), QByteArray("uncaught exception: ") + e.what());
        } catch (...) {
            if (!g_reason[0])
                copyInto(g_reason, sizeof(g_reason), QByteArray("uncaught exception of an unknown type"));
        }
    }
    if (!g_done.exchange(true))
        writeReport(0xE0000001, nullptr);
    std::_Exit(3);
}

#endif

}  // namespace

void install()
{
#if defined(Q_OS_WIN)
    g_startTick = GetTickCount64();
    g_mainThread = GetCurrentThreadId();
    readSymbolsId();
    wchar_t temp[MAX_PATH] = {};
    const DWORD length = GetTempPathW(MAX_PATH, temp);
    if (length > 0 && length < MAX_PATH) {
        swprintf(g_folder, sizeof(g_folder) / sizeof(g_folder[0]), L"%lsPortalLauncher-crashes", temp);
        CreateDirectoryW(g_folder, nullptr);
    }
    // Room on the main thread's stack for the handler, should it run out.
    ULONG guarantee = 64 * 1024;
    SetThreadStackGuarantee(&guarantee);
    SetUnhandledExceptionFilter(onException);
    std::set_terminate(onTerminate);
    _set_purecall_handler(onPureCall);
    _set_invalid_parameter_handler(onInvalidParameter);
    // abort() (Qt's qFatal ends in it) shows no box of its own and reaches the report.
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    std::signal(SIGABRT, onAbort);
#else
    g_start = std::time(nullptr);
    const QByteArray temp = QDir::tempPath().toUtf8() + "/PortalLauncher-crashes";
    copyInto(g_folder, sizeof(g_folder), temp);
    QDir().mkpath(QString::fromUtf8(temp));

    // A stack of its own for the handler, for a crash that ran out of it.
    static char alternate[64 * 1024];
    stack_t stack = {};
    stack.ss_sp = alternate;
    stack.ss_size = sizeof(alternate);
    sigaltstack(&stack, nullptr);

    struct sigaction action = {};
    action.sa_sigaction = onSignal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    for (const int signal : { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT })
        sigaction(signal, &action, nullptr);
    std::set_terminate(onTerminate);
#ifdef PORTAL_HAS_BACKTRACE
    // backtrace() loads what it needs on its first call; that should not happen inside a crash.
    void* warm[1];
    backtrace(warm, 1);
#endif
#endif
}

QString earlyFolder()
{
#if defined(Q_OS_WIN)
    wchar_t temp[MAX_PATH] = {};
    const DWORD length = GetTempPathW(MAX_PATH, temp);
    if (length == 0 || length >= MAX_PATH)
        return {};
    return QDir::cleanPath(QString::fromWCharArray(temp) + QStringLiteral("PortalLauncher-crashes"));
#else
    return QDir::tempPath() + QStringLiteral("/PortalLauncher-crashes");
#endif
}

void setFolder(const QString& folder)
{
#if defined(Q_OS_WIN)
    const std::wstring wide = QDir::toNativeSeparators(folder).toStdWString();
    const size_t n = std::min(wide.size(), sizeof(g_folder) / sizeof(g_folder[0]) - 1);
    // Not halfway through a crash: the handler only reads it after g_done.
    std::wmemcpy(g_folder, wide.c_str(), n);
    g_folder[n] = 0;
#else
    copyInto(g_folder, sizeof(g_folder), folder.toUtf8());
#endif
}

void setFacts(const QString& facts)
{
    QByteArray text = facts.toUtf8();
    if (!text.endsWith('\n'))
        text += '\n';
    copyInto(g_facts, sizeof(g_facts), text);
}

void remember(const QByteArray& line)
{
    const unsigned slot = g_ringNext.load(std::memory_order_relaxed) % kRingLines;
    QByteArray text = line;
    while (text.endsWith('\n') || text.endsWith('\r'))
        text.chop(1);
    copyInto(g_ring[slot], kRingWidth, text);
    g_ringNext.fetch_add(1, std::memory_order_release);
}

void setReason(const QByteArray& reason)
{
    copyInto(g_reason, sizeof(g_reason), reason);
}

void reportFatal(const QByteArray& reason)
{
    copyInto(g_reason, sizeof(g_reason), reason);
#if defined(Q_OS_WIN)
    CONTEXT context = {};
    RtlCaptureContext(&context);
    report(0xE0000009, nullptr, &context);
    lastWord(0xE0000009);
#else
    if (!g_done.exchange(true))
        writeReport(0xE0000009, nullptr);
#endif
}

void setLastWord(void (*said)(unsigned long code))
{
    g_lastWord = said;
}

}  // namespace CrashGuard
