// SPDX-License-Identifier: GPL-3.0-only
// HTTP over WinHTTP: small documents (the release list, a manifest) and byte ranges of a release's zip, streamed
// to the caller as they arrive. HTTPS only, except plain http to 127.0.0.1 for the tests.
#pragma once

#include "portal/update.h"

#include <atomic>
#include <cstdint>
#include <expected>
#include <functional>
#include <mutex>
#include <span>
#include <stop_token>
#include <string>
#include <unordered_map>

namespace portal::update::detail {

/// What the revocation check of a server's certificate chain found out.
enum class Revocation {
    Good,     ///< none of its certificates is revoked
    Revoked,  ///< its issuer says one is: refused
    Unknown,  ///< it could not be found out (no revocation server answered in time): taken, as browsers do
};

/// The verdict for a chain Windows built with the revocation check, from its CERT_TRUST_* error bits. Anything
/// else wrong with the chain is not the check's business: WinHTTP has already refused it before the check runs.
Revocation revocationVerdict(unsigned long trustErrors) noexcept;

/// What the requests of one Http have found out about revocation (http.cpp).
struct RevocationState {
    std::mutex lock;                              ///< held while a chain is checked, so the requests that need the same answer wait for it
    std::unordered_map<std::string, bool> known;  ///< by the certificate's bytes: whether it is revoked
    /// Until when no chain is checked (steady clock, ms): ten minutes after one could not be, so a network that
    /// drops revocation traffic costs one wait, not one per request.
    std::atomic<int64_t> offUntil{ 0 };
};

/// The name and password for a proxy set by hand; empty: the signed-in user's Windows sign-in.
struct ProxySignIn {
    std::wstring user, password;
};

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
    ProxySignIn m_proxySignIn;
    RevocationState m_revocation;
};

}  // namespace portal::update::detail
