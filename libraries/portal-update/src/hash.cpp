// SPDX-License-Identifier: GPL-3.0-only
#include "hash.h"

#include "win.h"

#include <bcrypt.h>
#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <memory>

namespace portal::update::detail {

namespace {

BCRYPT_ALG_HANDLE provider()
{
    // opened once for the whole process; BCrypt handles are safe to share between threads
    static const BCRYPT_ALG_HANDLE handle = [] {
        BCRYPT_ALG_HANDLE h = nullptr;
        if (BCryptOpenAlgorithmProvider(&h, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
            h = nullptr;
        return h;
    }();
    return handle;
}

constexpr size_t kSlice = size_t(4) << 20;      // hashed and counted at a time
constexpr uint64_t kView = uint64_t(64) << 20;  // mapped at a time
constexpr uint64_t kSmall = uint64_t(1) << 20;  // read, not mapped: a mapping costs more than it saves

uint32_t crcOf(uint32_t crc, const uint8_t* data, size_t size)
{
    while (size) {
        const uInt part = static_cast<uInt>(std::min<size_t>(size, 1u << 30));
        crc = static_cast<uint32_t>(crc32(crc, data, part));
        data += part;
        size -= part;
    }
    return crc;
}

// The bytes of a mapped view can fail to arrive (a disk error, a file cut short under us): that is an exception
// Windows raises on the read, caught here and turned into a failure. Nothing in here may need unwinding.
bool hashMapped(BCRYPT_HASH_HANDLE hash, const uint8_t* data, size_t size, uint32_t* crc, std::atomic<uint64_t>* progress)
{
    __try {
        while (size) {
            const size_t part = std::min(size, kSlice);
            if (BCryptHashData(hash, const_cast<PUCHAR>(data), static_cast<ULONG>(part), 0) != 0)
                return false;
            if (crc)
                *crc = crcOf(*crc, data, part);
            if (progress)
                progress->fetch_add(part, std::memory_order_relaxed);
            data += part;
            size -= part;
        }
        return true;
    } __except (GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

bool hashGuarded(BCRYPT_HASH_HANDLE hash, const uint8_t* data, size_t size) noexcept
{
    __try {
        while (size) {
            const size_t part = std::min<size_t>(size, size_t(1) << 30);
            if (BCryptHashData(hash, const_cast<PUCHAR>(data), static_cast<ULONG>(part), 0) != 0)
                return false;
            data += part;
            size -= part;
        }
        return true;
    } __except (GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

}  // namespace

bool copyMapped(void* to, const void* from, size_t size) noexcept
{
    __try {
        std::memcpy(to, from, size);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

int inflateMapped(void* stream) noexcept
{
    __try {
        return inflate(static_cast<z_streamp>(stream), Z_NO_FLUSH);
    } __except (GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return Z_DATA_ERROR;
    }
}

bool Sha256::updateMapped(const void* data, size_t size) noexcept
{
    return m_hash && hashGuarded(static_cast<BCRYPT_HASH_HANDLE>(m_hash), static_cast<const uint8_t*>(data), size);
}

Sha256::Sha256()
{
    BCRYPT_HASH_HANDLE h = nullptr;
    if (provider() && BCryptCreateHash(provider(), &h, nullptr, 0, nullptr, 0, 0) == 0)
        m_hash = h;
}

Sha256::~Sha256()
{
    if (m_hash)
        BCryptDestroyHash(static_cast<BCRYPT_HASH_HANDLE>(m_hash));
}

void Sha256::update(const void* data, size_t size)
{
    const auto* bytes = static_cast<const uint8_t*>(data);
    while (size && m_hash) {
        const ULONG part = static_cast<ULONG>(std::min<size_t>(size, 1u << 30));
        BCryptHashData(static_cast<BCRYPT_HASH_HANDLE>(m_hash), const_cast<PUCHAR>(bytes), part, 0);
        bytes += part;
        size -= part;
    }
}

Digest Sha256::finish()
{
    Digest out{};
    if (m_hash)
        BCryptFinishHash(static_cast<BCRYPT_HASH_HANDLE>(m_hash), out.data(), static_cast<ULONG>(out.size()), 0);
    return out;
}

Digest sha256(const void* data, size_t size)
{
    Sha256 h;
    h.update(data, size);
    return h.finish();
}

std::string toHex(const Digest& digest)
{
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out(64, '0');
    for (size_t i = 0; i < digest.size(); ++i) {
        out[2 * i] = kDigits[digest[i] >> 4];
        out[2 * i + 1] = kDigits[digest[i] & 15];
    }
    return out;
}

bool fromHex(std::string_view hex, Digest& out)
{
    if (hex.size() != 64)
        return false;
    for (size_t i = 0; i < 32; ++i) {
        int v = 0;
        for (int k = 0; k < 2; ++k) {
            const char c = hex[2 * i + static_cast<size_t>(k)];
            int d = 0;
            if (c >= '0' && c <= '9')
                d = c - '0';
            else if (c >= 'a' && c <= 'f')
                d = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F')
                d = c - 'A' + 10;
            else
                return false;
            v = v * 16 + d;
        }
        out[i] = static_cast<uint8_t>(v);
    }
    return true;
}

FileHash hashFile(const std::filesystem::path& path, bool withCrc, std::atomic<uint64_t>* progress)
{
    FileHash result;
    win::Handle file(CreateFileW(win::longPath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                 FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!file) {
        result.error = GetLastError();
        return result;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file.get(), &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        result.error = ERROR_DIRECTORY;
        return result;
    }
    result.size = (uint64_t(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    result.mtime = (uint64_t(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime;

    BCRYPT_HASH_HANDLE hash = nullptr;
    if (!provider() || BCryptCreateHash(provider(), &hash, nullptr, 0, nullptr, 0, 0) != 0) {
        result.error = ERROR_NOT_SUPPORTED;
        return result;
    }
    uint32_t crc = 0;
    bool ok = true;
    if (result.size < kSmall) {
        thread_local std::unique_ptr<uint8_t[]> buffer;
        if (!buffer)
            buffer = std::make_unique<uint8_t[]>(kSmall);
        uint64_t left = result.size;
        while (ok && left) {
            DWORD got = 0;
            if (!ReadFile(file.get(), buffer.get(), static_cast<DWORD>(left), &got, nullptr) || got == 0) {
                result.error = GetLastError();
                ok = false;
                break;
            }
            ok = BCryptHashData(hash, buffer.get(), got, 0) == 0;
            if (withCrc)
                crc = crcOf(crc, buffer.get(), got);
            if (progress)
                progress->fetch_add(got, std::memory_order_relaxed);
            left -= got;
        }
    } else {
        win::Handle mapping(CreateFileMappingW(file.get(), nullptr, PAGE_READONLY, 0, 0, nullptr));
        if (!mapping) {
            result.error = GetLastError();
            ok = false;
        }
        for (uint64_t at = 0; ok && at < result.size; at += kView) {
            const size_t length = static_cast<size_t>(std::min(kView, result.size - at));
            void* view = MapViewOfFile(mapping.get(), FILE_MAP_READ, DWORD(at >> 32), DWORD(at & 0xFFFFFFFFu), length);
            if (!view) {
                result.error = GetLastError();
                ok = false;
                break;
            }
            // ask for the whole view at once, so the disk reads in large pieces ahead of the hash
            WIN32_MEMORY_RANGE_ENTRY range{ view, length };
            PrefetchVirtualMemory(GetCurrentProcess(), 1, &range, 0);
            ok = hashMapped(hash, static_cast<const uint8_t*>(view), length, withCrc ? &crc : nullptr, progress);
            if (!ok)
                result.error = ERROR_READ_FAULT;
            UnmapViewOfFile(view);
        }
    }
    if (ok && BCryptFinishHash(hash, result.sha.data(), static_cast<ULONG>(result.sha.size()), 0) == 0) {
        result.ok = true;
        result.crc = crc;
    }
    BCryptDestroyHash(hash);
    return result;
}

}  // namespace portal::update::detail
