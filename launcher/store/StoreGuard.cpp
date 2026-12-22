// SPDX-License-Identifier: GPL-3.0-only
#include "StoreGuard.h"

#include <QDir>
#include <QFile>

#include <atomic>
#include <string>

#include "StoreFiles.h"

#ifdef Q_OS_WIN
#include <windows.h>

#include <aclapi.h>
#else
#include <sys/stat.h>
#endif

namespace StoreGuard {

namespace {

std::atomic_bool s_refusing{ false };

#ifdef Q_OS_WIN

// Writing into the file and adding to it, and nothing else: refusing "write" as a whole would also stop reading and links.
constexpr DWORD WRITING = FILE_WRITE_DATA | FILE_APPEND_DATA;

struct Everyone {
    alignas(SID) BYTE bytes[SECURITY_MAX_SID_SIZE];
    bool good = false;
    Everyone()
    {
        DWORD size = sizeof(bytes);
        good = CreateWellKnownSid(WinWorldSid, nullptr, bytes, &size) != 0;
    }
    PSID sid() { return bytes; }
};

// The place of Portal's own entry in a file's list, or -1.
int ourEntry(PACL list, Everyone& everyone)
{
    if (!list || !everyone.good)
        return -1;
    for (DWORD i = 0; i < list->AceCount; i++) {
        void* entry = nullptr;
        if (!GetAce(list, i, &entry))
            return -1;
        const auto* head = static_cast<const ACE_HEADER*>(entry);
        if (head->AceType != ACCESS_DENIED_ACE_TYPE || (head->AceFlags & INHERITED_ACE) != 0)
            continue;
        auto* deny = static_cast<ACCESS_DENIED_ACE*>(entry);
        if (deny->Mask == WRITING && EqualSid(&deny->SidStart, everyone.sid()))
            return static_cast<int>(i);
    }
    return -1;
}

struct Rights {
    std::wstring path;
    PSECURITY_DESCRIPTOR whole = nullptr;
    PACL list = nullptr;
    bool good = false;

    explicit Rights(const QString& of) : path(QDir::toNativeSeparators(of).toStdWString())
    {
        good = GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &list, nullptr, &whole) == ERROR_SUCCESS;
    }
    ~Rights()
    {
        if (whole)
            LocalFree(whole);
    }
    Rights(const Rights&) = delete;
    Rights& operator=(const Rights&) = delete;

    bool set(PACL to) { return SetNamedSecurityInfoW(path.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, to, nullptr) == ERROR_SUCCESS; }
};

#endif

}  // namespace

#ifdef Q_OS_WIN

bool isClosed(const QString& path)
{
    Everyone everyone;
    const Rights rights(path);
    return rights.good && ourEntry(rights.list, everyone) >= 0;
}

bool close(const QString& path)
{
    if (s_refusing)
        return false;
    Everyone everyone;
    Rights rights(path);
    // No list at all means the drive keeps none, or everything is allowed to everyone; neither is something to build on.
    if (!rights.good || !rights.list || !everyone.good)
        return false;
    if (ourEntry(rights.list, everyone) >= 0)
        return true;
    EXPLICIT_ACCESSW entry{};
    entry.grfAccessPermissions = WRITING;
    entry.grfAccessMode = DENY_ACCESS;
    entry.grfInheritance = NO_INHERITANCE;
    entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    entry.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    entry.Trustee.ptstrName = static_cast<LPWSTR>(everyone.sid());
    PACL with = nullptr;
    if (SetEntriesInAclW(1, &entry, rights.list, &with) != ERROR_SUCCESS)
        return false;
    const bool set = rights.set(with);
    LocalFree(with);
    // Asked again: some drives say yes and keep nothing.
    return set && isClosed(path);
}

bool open(const QString& path)
{
    Everyone everyone;
    Rights rights(path);
    if (!rights.good)
        return false;
    bool found = false;
    for (int at = ourEntry(rights.list, everyone); at >= 0; at = ourEntry(rights.list, everyone)) {
        if (!DeleteAce(rights.list, static_cast<DWORD>(at)))
            return false;
        found = true;
    }
    return !found || rights.set(rights.list);
}

#else

namespace {

constexpr mode_t WRITING = S_IWUSR | S_IWGRP | S_IWOTH;

}  // namespace

bool isClosed(const QString& path)
{
    struct stat now{};
    return ::stat(QFile::encodeName(path).constData(), &now) == 0 && (now.st_mode & WRITING) == 0;
}

bool close(const QString& path)
{
    if (s_refusing)
        return false;
    const QByteArray name = QFile::encodeName(path);
    struct stat now{};
    if (::stat(name.constData(), &now) != 0)
        return false;
    if ((now.st_mode & WRITING) == 0)
        return true;
    return ::chmod(name.constData(), now.st_mode & 07777 & ~WRITING) == 0 && isClosed(path);
}

bool open(const QString& path)
{
    const QByteArray name = QFile::encodeName(path);
    struct stat now{};
    if (::stat(name.constData(), &now) != 0)
        return false;
    if ((now.st_mode & WRITING) != 0)
        return true;
    return ::chmod(name.constData(), (now.st_mode & 07777) | S_IWUSR) == 0;
}

#endif

bool settle(const QString& path, quint32 alone)
{
    const auto id = StoreFiles::identity(path);
    if (!id)
        return true;
    if (id->links > alone)
        return close(path);
    // One that cannot be opened again only stays as careful as it was.
    if (isClosed(path))
        open(path);
    return true;
}

bool letGo(const QString& path)
{
    const auto id = StoreFiles::identity(path);
    if (!id || !isClosed(path))
        return true;
    if (id->links <= 1)
        return open(path);
    return StoreFiles::copyInto(path, path);
}

void setRefusing(bool refuse)
{
    s_refusing = refuse;
}

}  // namespace StoreGuard
