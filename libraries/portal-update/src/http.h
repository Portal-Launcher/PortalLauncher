// SPDX-License-Identifier: GPL-3.0-only
// HTTP over WinHTTP: small documents (the release list, a manifest) and byte ranges of a release's zip, streamed
// to the caller as they arrive. HTTPS only, except plain http to 127.0.0.1 for the tests.
#pragma once

#include "portal/update.h"

#include <atomic>
#include <cstdint>
#include <expected>
#include <functional>
#include <span>
#include <stop_token>
#include <string>

namespace portal::update::detail {

/// Whether a request that failed with `error` failed only because whether its certificate is revoked could not be
/// found out: WinHTTP says so (`secureFlags` from its secure-failure notice, or its own error), or, with the check
/// on, the line stopped or broke after the connection was made and before the request went (`connected`, `sent`),
/// which is the TLS handshake, where the check runs: a revocation server whose traffic is dropped without a word
/// shows as that, not as a failed check. Such a request is made again without the check, as browsers do; a
/// certificate its issuer says is revoked is never taken.
bool revocationUnknown(unsigned long error, unsigned long secureFlags, bool connected, bool sent) noexcept;

class Http {
   public:
    Http(const Options& options);
    ~Http();
    Http(const Http&) = delete;
    Http& operator=(const Http&) = delete;

    struct Reply {
        int status = 0;
        std::string body;
        std::string finalUrl;  ///< after redirects
        bool rateLimited = false;
    };

    /// GETs a small document, at most `limit` bytes. Any status comes back as a reply; only a failure of the line
    /// is an error. `json` asks GitHub's API for its JSON.
    std::expected<Reply, Error> get(const std::string& url, size_t limit, std::stop_token stop, bool json = false);

    enum class Outcome {
        Ok,       ///< every byte of the range went to the sink
        Refused,  ///< the server sends whole files only (200 to a range)
        Expired,  ///< the signed address ran out (401, 403, 404, 410): resolve the release address again
        Changed,  ///< the file on the server is not the size it should be (416, or another Content-Range)
    };

    using Sink = std::function<bool(const uint8_t* data, size_t size)>;

    /// GETs bytes [start, end) of a file `total` bytes long, handing each piece to `sink` as it lands. A sink that
    /// returns false stops the transfer (codes::cancelled). A transfer cut short is an error with retry set; the
    /// sink has had every byte that came, so the caller asks again from there.
    std::expected<Outcome, Error> range(const std::string& url,
                                        uint64_t start,
                                        uint64_t end,
                                        uint64_t total,
                                        const Sink& sink,
                                        std::stop_token stop);

    /// Where an address ends up after its redirects, and whether that server answers ranges: one request for the
    /// first byte. `total` is the size the server gives.
    struct Probe {
        std::string url;
        bool ranges = false;
        uint64_t total = 0;
    };
    std::expected<Probe, Error> probe(const std::string& url, std::stop_token stop);

    /// GETs a whole file, for a server that refuses ranges.
    std::expected<uint64_t, Error> whole(const std::string& url, const Sink& sink, std::stop_token stop);

   private:
    void* m_session = nullptr;
    bool m_allowLoopbackHttp = false;
    /// Until when requests skip the revocation check (steady clock, ms): ten minutes after one found it could not
    /// be done, so the hundreds of ranges of a download do not each wait for a revocation server that never answers.
    std::atomic<int64_t> m_revocationOffUntil{ 0 };
};

}  // namespace portal::update::detail
