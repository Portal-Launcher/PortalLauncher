// SPDX-License-Identifier: GPL-3.0-only
#include "BoxRights.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

#include <aclapi.h>
#include <sddl.h>
#include <userenv.h>

namespace Sandbox::Rights {

namespace {

constexpr DWORD kRead = FILE_GENERIC_READ | FILE_GENERIC_EXECUTE;
constexpr DWORD kChangeFile = kRead | FILE_GENERIC_WRITE | DELETE;
// Deleting what is in a folder belongs to the folder, so a mod updater can also replace a file it may only read.
constexpr DWORD kChangeFolder = kChangeFile | FILE_DELETE_CHILD;
constexpr DWORD kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

// Lists longer than this are somebody else's experiment, and are left alone.
constexpr DWORD kLongestList = 32 * 1024;

const wchar_t* const kSharedName = L"portalLauncher.gameFiles";
const wchar_t* const kPointerName = L"portalLauncher.pointer";

QByteArray bytesOf(PSID sid)
{
    return sid && IsValidSid(sid) ? QByteArray(static_cast<const char*>(sid), static_cast<qsizetype>(GetLengthSid(sid))) : QByteArray();
}

PSID sidIn(const QByteArray& bytes)
{
    return const_cast<char*>(bytes.constData());
}

// Not in every import library, and there since Windows 10.
QByteArray capabilityNamed(const wchar_t* name)
{
    using Derive = BOOL(WINAPI*)(LPCWSTR, PSID**, DWORD*, PSID**, DWORD*);
    static const auto derive = reinterpret_cast<Derive>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "DeriveCapabilitySidsFromName")));
    if (!derive)
        return {};
    PSID* groups = nullptr;
    PSID* sids = nullptr;
    DWORD groupCount = 0;
    DWORD sidCount = 0;
    if (!derive(name, &groups, &groupCount, &sids, &sidCount))
        return {};
    const QByteArray out = sidCount > 0 ? bytesOf(sids[0]) : QByteArray();
    for (DWORD i = 0; i < groupCount; i++)
        LocalFree(groups[i]);
    for (DWORD i = 0; i < sidCount; i++)
        LocalFree(sids[i]);
    LocalFree(groups);
    LocalFree(sids);
    return out;
}

std::wstring longPath(const QString& path)
{
    const QString native = QDir::toNativeSeparators(QDir::cleanPath(path));
    if (native.startsWith(QLatin1String("\\\\?\\")))
        return native.toStdWString();
    if (native.startsWith(QLatin1String("\\\\")))
        return (QStringLiteral("\\\\?\\UNC") + native.mid(1)).toStdWString();
    return (QStringLiteral("\\\\?\\") + native).toStdWString();
}

QString shortPath(const std::wstring& path)
{
    QString out = QString::fromStdWString(path);
    if (out.startsWith(QLatin1String("\\\\?\\UNC\\")))
        out = QLatin1Char('\\') + out.mid(7);
    else if (out.startsWith(QLatin1String("\\\\?\\")))
        out = out.mid(4);
    return QDir::fromNativeSeparators(out);
}

struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE handle) : value(handle) {}
    ~Handle()
    {
        if (good())
            CloseHandle(value);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    bool good() const { return value != INVALID_HANDLE_VALUE && value != nullptr; }
};

// What is to be done to each thing on the walk.
struct Job {
    bool taking = false;
    Right right = Right::Read;
    QByteArray sid;
    QByteArray shared;
    // Everybody whose entries are ours to remove.
    QList<QByteArray> ours;
    qint64 since = 0;
    std::vector<std::wstring> except;
};

// Jars and packs are what Portal links between instances, and a second name given to a file does not always show as a change here.
bool mayBeShared(const std::wstring& name)
{
    const auto ends = [&name](const wchar_t* tail) {
        const size_t length = wcslen(tail);
        return name.size() > length && _wcsicmp(name.c_str() + name.size() - length, tail) == 0;
    };
    return ends(L".jar") || ends(L".zip");
}

bool isOneOf(PSID sid, const QList<QByteArray>& of)
{
    for (const QByteArray& one : of) {
        if (EqualSid(sid, sidIn(one)))
            return true;
    }
    return false;
}

PSID sidOf(const ACE_HEADER* head)
{
    if (head->AceType == ACCESS_ALLOWED_ACE_TYPE)
        return const_cast<DWORD*>(&reinterpret_cast<const ACCESS_ALLOWED_ACE*>(head)->SidStart);
    if (head->AceType == ACCESS_DENIED_ACE_TYPE)
        return const_cast<DWORD*>(&reinterpret_cast<const ACCESS_DENIED_ACE*>(head)->SidStart);
    return nullptr;
}

enum class Did { Nothing, Changed, Failed };

// One file or folder, and nothing below it. `top` is where the walk began: its entry is its own, those below are handed down from
// it, and are marked that way so that Windows treats them as it treats its own.
Did settle(const std::wstring& path, bool folder, bool top, const Job& job, DWORD* error)
{
    const Handle file(CreateFileW(path.c_str(), READ_CONTROL | WRITE_DAC, kShareAll, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file.good()) {
        *error = GetLastError();
        return *error == ERROR_FILE_NOT_FOUND || *error == ERROR_PATH_NOT_FOUND ? Did::Nothing : Did::Failed;
    }

    QByteArray sid = job.sid;
    DWORD mask = 0;
    BYTE flags = 0;
    if (!job.taking) {
        bool change = job.right == Right::Change;
        flags = top ? 0 : INHERITED_ACE;
        if (change && !folder) {
            BY_HANDLE_FILE_INFORMATION info{};
            if (!GetFileInformationByHandle(file.value, &info)) {
                *error = GetLastError();
                return Did::Failed;
            }
            if (info.nNumberOfLinks > 1) {
                change = false;
                sid = job.shared;
                flags = 0;
            }
        }
        mask = !change ? kRead : folder ? kChangeFolder : kChangeFile;
        if (folder)
            flags |= OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE;
    }

    alignas(8) BYTE first[4096];
    std::vector<BYTE> more;
    BYTE* descriptor = first;
    DWORD needed = 0;
    if (!GetKernelObjectSecurity(file.value, DACL_SECURITY_INFORMATION, first, sizeof(first), &needed)) {
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || needed > kLongestList) {
            *error = GetLastError();
            return Did::Failed;
        }
        more.resize(needed);
        descriptor = more.data();
        if (!GetKernelObjectSecurity(file.value, DACL_SECURITY_INFORMATION, descriptor, needed, &needed)) {
            *error = GetLastError();
            return Did::Failed;
        }
    }
    BOOL present = FALSE;
    BOOL defaulted = FALSE;
    PACL list = nullptr;
    if (!GetSecurityDescriptorDacl(descriptor, &present, &list, &defaulted) || !present || !list) {
        // No list means everybody may do everything. That is a drive that keeps no rights, or a folder set up that way on purpose.
        *error = ERROR_NO_SECURITY_ON_OBJECT;
        return job.taking ? Did::Nothing : Did::Failed;
    }

    bool there = false;
    std::vector<DWORD> leaving;
    for (DWORD i = 0; i < list->AceCount; i++) {
        void* entry = nullptr;
        if (!GetAce(list, i, &entry))
            continue;
        const auto* head = static_cast<const ACE_HEADER*>(entry);
        const PSID whose = sidOf(head);
        if (!whose)
            continue;
        if (!job.taking && !there && head->AceType == ACCESS_ALLOWED_ACE_TYPE && EqualSid(whose, sidIn(sid)) && ((head->AceFlags ^ flags) & ~INHERITED_ACE) == 0 &&
            reinterpret_cast<const ACCESS_ALLOWED_ACE*>(head)->Mask == mask) {
            there = true;
            continue;
        }
        if (isOneOf(whose, job.ours))
            leaving.push_back(i);
    }
    if (leaving.empty() && (job.taking || there))
        return Did::Nothing;

    for (auto it = leaving.rbegin(); it != leaving.rend(); ++it)
        DeleteAce(list, *it);

    PACL outgoing = list;
    std::vector<BYTE> longer;
    if (!job.taking && !there) {
        ACL_SIZE_INFORMATION size{};
        GetAclInformation(list, &size, sizeof(size), AclSizeInformation);
        const DWORD total = size.AclBytesInUse + static_cast<DWORD>(sizeof(ACCESS_ALLOWED_ACE)) + GetLengthSid(sidIn(sid));
        if (total > 0xFFF0) {
            *error = ERROR_INSUFFICIENT_BUFFER;
            return Did::Failed;
        }
        longer.resize((total + 3) & ~3u);
        outgoing = reinterpret_cast<PACL>(longer.data());
        InitializeAcl(outgoing, static_cast<DWORD>(longer.size()), list->AclRevision);
        // Windows keeps a file's own entries before the ones handed down, and wants to find them that way.
        bool placed = false;
        const auto place = [&] {
            placed = true;
            return AddAccessAllowedAceEx(outgoing, list->AclRevision, flags, mask, sidIn(sid)) != 0;
        };
        for (DWORD i = 0; i < list->AceCount; i++) {
            void* entry = nullptr;
            if (!GetAce(list, i, &entry))
                continue;
            const auto* head = static_cast<const ACE_HEADER*>(entry);
            if (!placed && (flags & INHERITED_ACE) == 0 && (head->AceFlags & INHERITED_ACE) != 0 && !place()) {
                *error = GetLastError();
                return Did::Failed;
            }
            if (!AddAce(outgoing, list->AclRevision, MAXDWORD, entry, head->AceSize)) {
                *error = GetLastError();
                return Did::Failed;
            }
        }
        if (!placed && !place()) {
            *error = GetLastError();
            return Did::Failed;
        }
    }

    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    GetSecurityDescriptorControl(descriptor, &control, &revision);
    SECURITY_DESCRIPTOR put;
    InitializeSecurityDescriptor(&put, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorDacl(&put, TRUE, outgoing, FALSE);
    // Without asking, Windows forgets that the folder passes rights on, or that it was told not to take any.
    const auto keep = static_cast<SECURITY_DESCRIPTOR_CONTROL>(control & (SE_DACL_AUTO_INHERITED | SE_DACL_PROTECTED));
    SetSecurityDescriptorControl(&put, SE_DACL_AUTO_INHERITED | SE_DACL_PROTECTED | SE_DACL_AUTO_INHERIT_REQ,
                                 static_cast<SECURITY_DESCRIPTOR_CONTROL>(keep | ((keep & SE_DACL_AUTO_INHERITED) != 0 ? SE_DACL_AUTO_INHERIT_REQ : 0)));
    // Unlike SetNamedSecurityInfo this touches the one thing and never walks down from it, through links and all.
    if (!SetKernelObjectSecurity(file.value, DACL_SECURITY_INFORMATION, &put)) {
        *error = GetLastError();
        return Did::Failed;
    }
    return Did::Changed;
}

class Walk {
   public:
    Walk(const Job& job, const std::atomic_bool& stop) : m_job(job), m_stop(stop) {}

    Tally run(const std::wstring& top)
    {
        FILETIME began;
        GetSystemTimeAsFileTime(&began);
        const DWORD attributes = GetFileAttributesW(top.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            m_tally.failed = shortPath(top);
            m_tally.error = GetLastError();
            return m_tally;
        }
        const bool folder = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        m_tally.seen = 1;
        DWORD error = 0;
        const Did did = settle(top, folder, true, m_job, &error);
        if (did == Did::Failed) {
            note(top, error);
            return m_tally;
        }
        m_tally.changed += did == Did::Changed;
        if (folder && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0) {
            // A folder that had no entry says nothing about what is in it.
            m_todo.push_back({ top, m_job.since == 0 || did == Did::Changed });
            const unsigned hands = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
            std::vector<std::thread> others;
            for (unsigned i = 1; i < hands; i++)
                others.emplace_back([this] { work(); });
            work();
            for (std::thread& one : others)
                one.join();
        }
        // What changed while it walked counts as changed the next time.
        if (!m_stop && m_tally.failed.isEmpty())
            m_tally.when = (static_cast<qint64>(began.dwHighDateTime) << 32) | began.dwLowDateTime;
        return m_tally;
    }

   private:
    struct Folder {
        std::wstring path;
        bool everything = false;
    };

    static const FILE_ID_BOTH_DIR_INFO* next(const FILE_ID_BOTH_DIR_INFO* entry)
    {
        return reinterpret_cast<const FILE_ID_BOTH_DIR_INFO*>(reinterpret_cast<const BYTE*>(entry) + entry->NextEntryOffset);
    }

    bool isExcept(const std::wstring& path) const
    {
        return std::any_of(m_job.except.begin(), m_job.except.end(), [&path](const std::wstring& one) { return _wcsicmp(one.c_str(), path.c_str()) == 0; });
    }

    void note(const std::wstring& path, DWORD error)
    {
        const std::scoped_lock lock(m_lock);
        if (m_tally.failed.isEmpty()) {
            m_tally.failed = shortPath(path);
            m_tally.error = error;
        }
    }

    void work()
    {
        for (;;) {
            Folder folder;
            {
                std::unique_lock lock(m_lock);
                m_wake.wait(lock, [this] { return !m_todo.empty() || m_busy == 0; });
                if (m_todo.empty())
                    return;
                folder = std::move(m_todo.back());
                m_todo.pop_back();
                m_busy++;
            }
            if (!m_stop)
                read(folder);
            const std::scoped_lock lock(m_lock);
            m_busy--;
            if (m_stop)
                m_todo.clear();
            if (m_busy == 0)
                m_wake.notify_all();
        }
    }

    void read(const Folder& folder)
    {
        const Handle dir(CreateFileW(folder.path.c_str(), FILE_LIST_DIRECTORY, kShareAll, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (!dir.good()) {
            const DWORD error = GetLastError();
            if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)
                note(folder.path, error);
            return;
        }
        qint64 seen = 0;
        qint64 changed = 0;
        QStringList links;
        std::vector<Folder> below;
        alignas(8) thread_local BYTE buffer[64 * 1024];
        while (!m_stop && GetFileInformationByHandleEx(dir.value, FileIdBothDirectoryInfo, buffer, sizeof(buffer))) {
            const auto* entry = reinterpret_cast<const FILE_ID_BOTH_DIR_INFO*>(buffer);
            for (;;) {
                const std::wstring name(entry->FileName, entry->FileNameLength / sizeof(wchar_t));
                if (name != L"." && name != L"..") {
                    seen++;
                    const bool isFolder = (entry->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    const bool link = (entry->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 && (entry->EaSize == IO_REPARSE_TAG_SYMLINK || entry->EaSize == IO_REPARSE_TAG_MOUNT_POINT);
                    const std::wstring path = folder.path + L'\\' + name;
                    if (isFolder && isExcept(path)) {
                        if (entry->NextEntryOffset == 0)
                            break;
                        entry = next(entry);
                        continue;
                    }
                    bool everything = folder.everything;
                    if (everything || entry->ChangeTime.QuadPart > m_job.since || (!isFolder && !m_job.taking && m_job.right == Right::Change && mayBeShared(name))) {
                        DWORD error = 0;
                        const Did did = settle(path, isFolder, false, m_job, &error);
                        if (did == Did::Failed)
                            note(path, error);
                        changed += did == Did::Changed;
                        everything = everything || did == Did::Changed;
                    }
                    if (link)
                        links.append(shortPath(path));
                    else if (isFolder)
                        below.push_back({ path, everything });
                }
                if (entry->NextEntryOffset == 0)
                    break;
                entry = next(entry);
            }
        }
        const std::scoped_lock lock(m_lock);
        m_tally.seen += seen;
        m_tally.changed += changed;
        m_tally.links += links;
        for (Folder& one : below)
            m_todo.push_back(std::move(one));
        m_wake.notify_all();
    }

    const Job& m_job;
    const std::atomic_bool& m_stop;
    std::mutex m_lock;
    std::condition_variable m_wake;
    std::vector<Folder> m_todo;
    int m_busy = 0;
    Tally m_tally;
};

}  // namespace

QByteArray sidOfBox(const QString& box)
{
    PSID sid = nullptr;
    if (FAILED(DeriveAppContainerSidFromAppContainerName(box.toStdWString().c_str(), &sid)))
        return {};
    const QByteArray out = bytesOf(sid);
    FreeSid(sid);
    return out;
}

QByteArray sharedSid()
{
    static const QByteArray sid = capabilityNamed(kSharedName);
    return sid;
}

QList<QByteArray> capabilities()
{
    static const QList<QByteArray> all = [] {
        QList<QByteArray> out;
        for (const wchar_t* name : { kSharedName, kPointerName, L"internetClient", L"internetClientServer", L"privateNetworkClientServer", L"microphone" }) {
            if (const QByteArray one = capabilityNamed(name); !one.isEmpty())
                out.append(one);
        }
        return out;
    }();
    return all;
}

QString asText(const QByteArray& sid)
{
    LPWSTR text = nullptr;
    if (sid.isEmpty() || !ConvertSidToStringSidW(sidIn(sid), &text))
        return {};
    const QString out = QString::fromWCharArray(text);
    LocalFree(text);
    return out;
}

QString makeBox(const QString& box, QString* why)
{
    const std::wstring name = box.toStdWString();
    PSID sid = nullptr;
    HRESULT made = CreateAppContainerProfile(name.c_str(), L"Portal Launcher", L"A Minecraft instance in Portal's sandbox", nullptr, 0, &sid);
    if (made == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS))
        made = DeriveAppContainerSidFromAppContainerName(name.c_str(), &sid);
    if (FAILED(made)) {
        if (why)
            *why = qt_error_string(static_cast<int>(made));
        return {};
    }
    LPWSTR text = nullptr;
    PWSTR folder = nullptr;
    QString out;
    if (ConvertSidToStringSidW(sid, &text)) {
        const HRESULT found = GetAppContainerFolderPath(text, &folder);
        if (SUCCEEDED(found) && folder)
            out = QDir::fromNativeSeparators(QString::fromWCharArray(folder));
        else if (why)
            *why = qt_error_string(static_cast<int>(found));
        CoTaskMemFree(folder);
        LocalFree(text);
    }
    FreeSid(sid);
    return out;
}

bool dropBox(const QString& box)
{
    return SUCCEEDED(DeleteAppContainerProfile(box.toStdWString().c_str()));
}

Tally give(const QString& path, Right right, const QByteArray& sid, const QList<QByteArray>& strangers, qint64 since, const std::atomic_bool& stop,
           const QStringList& except)
{
    Job job;
    job.right = right;
    job.sid = sid;
    job.shared = sharedSid();
    job.ours = strangers;
    // Its own too: an entry with the other right is replaced.
    job.ours.append(sid);
    if (right == Right::Change && sid != job.shared)
        job.ours.append(job.shared);
    for (const QString& one : except)
        job.except.push_back(longPath(one));
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    // A clock that was put back would hide what changed since.
    job.since = since > ((static_cast<qint64>(now.dwHighDateTime) << 32) | now.dwLowDateTime) ? 0 : since;
    return Walk(job, stop).run(longPath(path));
}

Tally take(const QString& path, const QList<QByteArray>& sids, const std::atomic_bool& stop)
{
    Job job;
    job.taking = true;
    job.ours = sids;
    return Walk(job, stop).run(longPath(path));
}

Visitor::Visitor(const QString& box)
{
    using CreateLowBox = LONG(NTAPI*)(HANDLE*, HANDLE, ACCESS_MASK, void*, PSID, ULONG, SID_AND_ATTRIBUTES*, ULONG, HANDLE*);
    static const auto create = reinterpret_cast<CreateLowBox>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateLowBoxToken")));
    const QByteArray sid = sidOfBox(box);
    if (!create || sid.isEmpty())
        return;
    HANDLE mine = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT, &mine))
        return;
    const Handle own(mine);
    const QList<QByteArray> caps = capabilities();
    std::vector<SID_AND_ATTRIBUTES> listed;
    for (const QByteArray& one : caps)
        listed.push_back({ sidIn(one), SE_GROUP_ENABLED });
    HANDLE boxed = nullptr;
    if (create(&boxed, mine, TOKEN_ALL_ACCESS, nullptr, sidIn(sid), static_cast<ULONG>(listed.size()), listed.data(), 0, nullptr) < 0)
        return;
    const Handle primary(boxed);
    HANDLE wearable = nullptr;
    if (DuplicateTokenEx(boxed, TOKEN_ALL_ACCESS, nullptr, SecurityImpersonation, TokenImpersonation, &wearable))
        m_token = wearable;
}

Visitor::~Visitor()
{
    if (m_token)
        CloseHandle(m_token);
}

bool Visitor::opens(const QString& path, quint32 access) const
{
    const std::wstring name = longPath(path);
    if (!SetThreadToken(nullptr, m_token))
        return false;
    const HANDLE file = CreateFileW(name.c_str(), access, kShareAll, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    const DWORD error = GetLastError();
    RevertToSelf();
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
        return true;
    }
    // Held by another program is not shut.
    return error == ERROR_SHARING_VIOLATION;
}

bool Visitor::canRead(const QString& path) const
{
    return opens(path, FILE_GENERIC_READ);
}

bool Visitor::canWriteIn(const QString& folder) const
{
    return opens(folder, FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY | FILE_LIST_DIRECTORY);
}

bool driveKeepsRights(const QString& path)
{
    wchar_t root[MAX_PATH + 1];
    if (!GetVolumePathNameW(QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()).toStdWString().c_str(), root, MAX_PATH))
        return false;
    DWORD flags = 0;
    return GetVolumeInformationW(root, nullptr, 0, nullptr, nullptr, &flags, nullptr, 0) && (flags & FILE_PERSISTENT_ACLS) != 0;
}

void allowPointer()
{
    static std::once_flag once;
    std::call_once(once, [] {
        QByteArray sid = capabilityNamed(kPointerName);
        const HWINSTA station = OpenWindowStationW(L"winsta0", FALSE, READ_CONTROL | WRITE_DAC);
        if (sid.isEmpty() || !station)
            return;
        PACL list = nullptr;
        PSECURITY_DESCRIPTOR whole = nullptr;
        if (GetSecurityInfo(station, SE_WINDOW_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &list, nullptr, &whole) == ERROR_SUCCESS) {
            EXPLICIT_ACCESSW entry{};
            entry.grfAccessPermissions = WINSTA_WRITEATTRIBUTES;
            entry.grfAccessMode = SET_ACCESS;
            entry.grfInheritance = NO_INHERITANCE;
            entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
            entry.Trustee.ptstrName = static_cast<LPWSTR>(sidIn(sid));
            PACL with = nullptr;
            if (SetEntriesInAclW(1, &entry, list, &with) == ERROR_SUCCESS) {
                SetSecurityInfo(station, SE_WINDOW_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, with, nullptr);
                LocalFree(with);
            }
            LocalFree(whole);
        }
        CloseWindowStation(station);
    });
}

}  // namespace Sandbox::Rights
