// SPDX-License-Identifier: GPL-3.0-only
// SHA-256 through BCrypt (it uses the CPU's SHA instructions where there are any), and hashing a file through a
// memory mapping, so its bytes are read once and never copied.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace portal::update::detail {

using Digest = std::array<uint8_t, 32>;

class Sha256 {
   public:
    Sha256();
    ~Sha256();
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;

    void update(const void* data, size_t size);
    /// For bytes in a mapped view: false, not a crash, when the disk cannot deliver them.
    bool updateMapped(const void* data, size_t size) noexcept;
    Digest finish();

   private:
    void* m_hash = nullptr;
};

std::string toHex(const Digest& digest);
bool fromHex(std::string_view hex, Digest& out);
Digest sha256(const void* data, size_t size);

struct FileHash {
    bool ok = false;
    uint32_t error = 0;  ///< the Windows error when !ok
    uint64_t size = 0;
    uint64_t mtime = 0;  ///< last write time, read from the same open handle
    Digest sha{};
    uint32_t crc = 0;  ///< only when asked for
};

/// Copies bytes out of a mapped view; false when the disk cannot deliver them.
bool copyMapped(void* to, const void* from, size_t size) noexcept;

/// zlib's inflate() over input in a mapped view; Z_DATA_ERROR when the disk cannot deliver it. `stream` is a
/// z_stream*, kept opaque here so this header needs no zlib.
int inflateMapped(void* stream) noexcept;

/// Hashes a whole file. `progress` (optional) is advanced by every byte hashed, from any thread.
FileHash hashFile(const std::filesystem::path& path, bool withCrc, std::atomic<uint64_t>* progress = nullptr);

}  // namespace portal::update::detail
