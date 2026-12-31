// SPDX-License-Identifier: GPL-3.0-only
#define CERT_CHAIN_PARA_HAS_EXTRA_FIELDS  // CERT_CHAIN_PARA's dwUrlRetrievalTimeout
#include "http.h"

#include "engine.h"
#include "internal.h"
#include "win.h"

#include <wincrypt.h>
#include <winhttp.h>

#include <atomic>
#include <charconv>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif

namespace portal::update::detail {

namespace {

struct Url {
    bool secure = true;
    std::wstring host;
    INTERNET_PORT port = 0;
    std::wstring path;
};

std::optional<Url> crack(const std::string& address, bool allowLoopbackHttp)
{
    const std::wstring wide = win::widen(address);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwSchemeLength = DWORD(-1);
    parts.dwHostNameLength = DWORD(-1);
    parts.dwUrlPathLength = DWORD(-1);
    parts.dwExtraInfoLength = DWORD(-1);
    if (wide.empty() || !WinHttpCrackUrl(wide.c_str(), static_cast<DWORD>(wide.size()), 0, &parts))
        return std::nullopt;
    Url url;
    url.host.assign(parts.lpszHostName, parts.dwHostNameLength);
    url.port = parts.nPort;
    url.path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.lpszExtraInfo)
        url.path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    if (url.path.empty())
        url.path = L"/";
    if (parts.nScheme == INTERNET_SCHEME_HTTPS)
        url.secure = true;
    else if (parts.nScheme == INTERNET_SCHEME_HTTP && allowLoopbackHttp && url.host == L"127.0.0.1")
        url.secure = false;
    else
        return std::nullopt;
    return url;
}

std::unexpected<Error> lineFailure(DWORD error, bool stopped)
{
    const std::string detail = win::describe(error);
    if (stopped || error == ERROR_WINHTTP_OPERATION_CANCELLED)
        return failure(codes::cancelled, "Stopped.", false, detail);
    switch (error) {
        case ERROR_WINHTTP_TIMEOUT:
            return failure(codes::timeout, "The server stopped answering. Try again in a moment.", true, detail);
        case ERROR_WINHTTP_SECURE_FAILURE:
        case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
        case ERROR_WINHTTP_SECURE_INVALID_CA:
        case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID:
        case ERROR_WINHTTP_SECURE_CERT_CN_INVALID:
        case ERROR_WINHTTP_SECURE_INVALID_CERT:
        case ERROR_WINHTTP_SECURE_CERT_REVOKED:
        case ERROR_WINHTTP_SECURE_CERT_REV_FAILED:
            return failure(codes::tls,
                           "A secure connection could not be made. Check that the computer's date and time are right, then try again.",
                           true, detail);
        default:
            return failure(codes::offline, "Portal could not reach the internet. Check the connection and try again.", true, detail);
    }
}

}  // namespace

Revocation revocationVerdict(unsigned long trustErrors) noexcept
{
    if (trustErrors & CERT_TRUST_IS_REVOKED)
        return Revocation::Revoked;
    if (trustErrors & (CERT_TRUST_REVOCATION_STATUS_UNKNOWN | CERT_TRUST_IS_OFFLINE_REVOCATION | CERT_TRUST_IS_PARTIAL_CHAIN))
        return Revocation::Unknown;
    return Revocation::Good;
}

namespace {

std::unexpected<Error> badAddress()
{
    return failure(codes::internal, "That address cannot be used.", false, "not an https address");
}

int64_t steadyMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

constexpr int64_t kRevocationOffMs = 10 * 60 * 1000;
constexpr DWORD kRevocationWaitMs = 5000;
constexpr int64_t kSlowCheckMs = 1000;

/// Whether the certificate of the server `request` is talking to, or one above it, is revoked. Each certificate an
/// Http meets is looked up once.
///
/// The engine checks, not WinHTTP: WinHTTP's own check waits as long as Windows' chain engine likes for revocation
/// servers that never answer (75 s a process, measured, on a network that drops their traffic without a word), and
/// no WinHTTP timeout reaches that wait. Here every lookup of one chain together gets 5 s
/// (CERT_CHAIN_REVOCATION_ACCUMULATIVE_TIMEOUT); a chain whose answer did not come in that time is taken, as
/// browsers take it, and no chain is checked for the next ten minutes.
bool revoked(HINTERNET request, RevocationState& state)
{
    PCCERT_CONTEXT certificate = nullptr;
    DWORD size = sizeof certificate;
    if (!WinHttpQueryOption(request, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &certificate, &size) || !certificate)
        return false;  // plain http, to the tests' server
    const std::unique_ptr<const CERT_CONTEXT, decltype(&CertFreeCertificateContext)> owned(certificate, &CertFreeCertificateContext);
    const std::string key(reinterpret_cast<const char*>(certificate->pbCertEncoded), certificate->cbCertEncoded);
    const std::lock_guard lock(state.lock);
    if (const auto it = state.known.find(key); it != state.known.end())
        return it->second;
    if (steadyMs() < state.offUntil.load())
        return false;
    CERT_CHAIN_PARA para{};
    para.cbSize = sizeof para;
    para.dwUrlRetrievalTimeout = kRevocationWaitMs;
    PCCERT_CHAIN_CONTEXT chain = nullptr;
    [[maybe_unused]] const int64_t began = steadyMs();
    // the certificates the server sent with its own (certificate->hCertStore) complete the chain, as in the handshake
    const bool built = CertGetCertificateChain(nullptr, certificate, nullptr, certificate->hCertStore, &para,
                                               CERT_CHAIN_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT | CERT_CHAIN_REVOCATION_ACCUMULATIVE_TIMEOUT,
                                               nullptr, &chain) != FALSE;
    const Revocation verdict = built && chain ? revocationVerdict(chain->TrustStatus.dwErrorStatus) : Revocation::Unknown;
    if (chain)
        CertFreeCertificateChain(chain);
#ifdef PORTAL_UPDATE_TEST_HOOKS
    testHooks().revocationChecks.fetch_add(1);
    if (verdict == Revocation::Unknown)
        testHooks().revocationUnknown.fetch_add(1);
    testHooks().revocationWaitMs.fetch_add(steadyMs() - began);
#endif
    if (verdict == Revocation::Unknown) {
        state.offUntil.store(steadyMs() + kRevocationOffMs);
        return false;
    }
    state.known.emplace(key, verdict == Revocation::Revoked);
    return verdict == Revocation::Revoked;
}

/// One request. The stop token closes the request handle, which makes a blocking WinHTTP call return at once.
///
/// The certificate of every server on the way, each redirect's too, is checked against its issuer's revocation
/// list before a request goes to it, so one withdrawn after a key leaked is refused (revoked above). A revocation
/// server that cannot be reached (a captive portal, a firewall that lets only GitHub through and drops the rest
/// without a word, the issuer's own outage) does not stop an install. Only a certificate the issuer says is
/// revoked is refused.
class Call {
   public:
    Call(HINTERNET session,
         const Url& url,
         bool followRedirects,
         std::stop_token stop,
         const ProxySignIn& proxySignIn,
         RevocationState& revocation)
        : m_stop(stop), m_url(url), m_followRedirects(followRedirects), m_proxySignIn(proxySignIn), m_revocation(revocation)
    {
        m_connect = WinHttpConnect(session, url.host.c_str(), url.port, 0);
        if (!m_connect)
            return;
        open();
        m_callback.emplace(m_stop, [this] { close(); });
    }

    ~Call()
    {
        m_callback.reset();
        close();
        if (m_connect)
            WinHttpCloseHandle(m_connect);
    }

    Call(const Call&) = delete;
    Call& operator=(const Call&) = delete;

    HINTERNET handle() const noexcept { return m_request.load(); }
    bool stopped() const noexcept { return m_stop.stop_requested(); }

    void header(const std::wstring& line)
    {
        m_headers.push_back(line);
        if (HINTERNET h = handle())
            addHeader(h, line);
    }

    void decompress()
    {
        m_decompress = true;
        if (HINTERNET h = handle())
            setDecompression(h);
    }

    /// Sends the request and reads the status line and headers. A proxy that asks who is there (407) is answered
    /// once for each address on the way (a redirect to another server asks again) with the name and password set for
    /// it, else with the signed-in user's own Windows sign-in (Negotiate or NTLM), as a browser does. One that wants a
    /// name and password nobody gave Portal is left as the 407 it is.
    std::expected<int, Error> send()
    {
        HINTERNET h = handle();
        if (!h)
            return lineFailure(GetLastError(), stopped());
        bool again = false;
        std::string signedInFor;
        for (int attempt = 0;; ++attempt) {
            m_revoked = false;
            m_waited = false;
            const bool done = WinHttpSendRequest(h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                              WinHttpReceiveResponse(h, nullptr);
            const DWORD error = done ? ERROR_SUCCESS : GetLastError();
            if (m_revoked || error == ERROR_WINHTTP_SECURE_CERT_REVOKED)
                return failure(codes::tls, "The server's security certificate was withdrawn by its issuer, so Portal will not use it.",
                               true, "certificate revoked");
            if (!done && m_waited && !again && !stopped()) {
                // the revocation check waited, and the server gave up on the connection meanwhile (GitHub's API does
                // after about 5 s): once more, on a new connection, where the answer is known and nothing waits
                again = true;
                signedInFor.clear();  // a new request knows of no sign-in
                open();
                h = handle();
                if (!h)
                    return lineFailure(ERROR_WINHTTP_OPERATION_CANCELLED, true);
                --attempt;
                continue;
            }
            if (!done)
                return lineFailure(error, stopped());
            DWORD status = 0, size = sizeof status;
            if (!WinHttpQueryHeaders(h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                     WINHTTP_NO_HEADER_INDEX))
                return lineFailure(GetLastError(), stopped());
            if (status != 407 || attempt > 4)
                return static_cast<int>(status);
            // the same address asks again: the sign-in was refused
            std::string at = finalUrl();
            if (attempt > 0 && at == signedInFor)
                return static_cast<int>(status);
            signedInFor = std::move(at);
            DWORD schemes = 0, first = 0, target = 0;
            if (!WinHttpQueryAuthSchemes(h, &schemes, &first, &target) || target != WINHTTP_AUTH_TARGET_PROXY)
                return static_cast<int>(status);
            const bool byName = !m_proxySignIn.user.empty();
            const DWORD scheme = (schemes & WINHTTP_AUTH_SCHEME_NEGOTIATE)          ? WINHTTP_AUTH_SCHEME_NEGOTIATE
                                 : (schemes & WINHTTP_AUTH_SCHEME_NTLM)             ? WINHTTP_AUTH_SCHEME_NTLM
                                 : byName && (schemes & WINHTTP_AUTH_SCHEME_DIGEST) ? WINHTTP_AUTH_SCHEME_DIGEST
                                 : byName && (schemes & WINHTTP_AUTH_SCHEME_BASIC)  ? WINHTTP_AUTH_SCHEME_BASIC
                                                                                    : 0;
            if (byName) {
                if (!scheme || !WinHttpSetCredentials(h, WINHTTP_AUTH_TARGET_PROXY, scheme, m_proxySignIn.user.c_str(),
                                                      m_proxySignIn.password.c_str(), nullptr))
                    return static_cast<int>(status);
                continue;
            }
            DWORD policy = WINHTTP_AUTOLOGON_SECURITY_LEVEL_LOW;  // the proxy is not the internet: it may know who this is
            if (!scheme || !WinHttpSetOption(h, WINHTTP_OPTION_AUTOLOGON_POLICY, &policy, sizeof policy) ||
                !WinHttpSetCredentials(h, WINHTTP_AUTH_TARGET_PROXY, scheme, nullptr, nullptr, nullptr))
                return static_cast<int>(status);
        }
    }

    std::string headerValue(const wchar_t* name)
    {
        HINTERNET h = handle();
        DWORD size = 0;
        if (!h)
            return {};
        WinHttpQueryHeaders(h, WINHTTP_QUERY_CUSTOM, name, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0)
            return {};
        std::wstring value(size / sizeof(wchar_t) + 1, L'\0');
        if (!WinHttpQueryHeaders(h, WINHTTP_QUERY_CUSTOM, name, value.data(), &size, WINHTTP_NO_HEADER_INDEX))
            return {};
        value.resize(size / sizeof(wchar_t));
        return win::narrow(value);
    }

    std::string finalUrl()
    {
        HINTERNET h = handle();
        DWORD size = 0;
        if (!h)
            return {};
        WinHttpQueryOption(h, WINHTTP_OPTION_URL, nullptr, &size);
        if (size == 0)
            return {};
        std::wstring value(size / sizeof(wchar_t) + 1, L'\0');
        if (!WinHttpQueryOption(h, WINHTTP_OPTION_URL, value.data(), &size))
            return {};
        value.resize(size / sizeof(wchar_t));
        while (!value.empty() && value.back() == L'\0')
            value.pop_back();
        return win::narrow(value);
    }

    /// Reads the body into the sink until it ends. Returns the bytes read, or an error.
    std::expected<uint64_t, Error> read(const Http::Sink& sink, uint64_t limit)
    {
        thread_local std::vector<uint8_t> buffer(size_t(256) << 10);
        uint64_t total = 0;
        for (;;) {
            HINTERNET h = handle();
            if (!h || stopped())
                return lineFailure(ERROR_WINHTTP_OPERATION_CANCELLED, true);
            DWORD got = 0;
            if (!WinHttpReadData(h, buffer.data(), static_cast<DWORD>(buffer.size()), &got))
                return lineFailure(GetLastError(), stopped());
            if (got == 0)
                return total;
            total += got;
            if (total > limit)
                return failure(codes::httpStatus, "The server sent more than it should have.", true, "body too long");
            if (!sink(buffer.data(), got))
                return failure(codes::cancelled, "Stopped.", false);
        }
    }

   private:
    static void addHeader(HINTERNET h, const std::wstring& line)
    {
        WinHttpAddRequestHeaders(h, line.c_str(), static_cast<DWORD>(line.size()), WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    static void setDecompression(HINTERNET h)
    {
        DWORD flags = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(h, WINHTTP_OPTION_DECOMPRESSION, &flags, sizeof flags);
    }

    /// From WinHTTP itself, on this thread (the handles are synchronous), once the handshake with a server is done and
    /// before the request goes to it: the first server's, and each redirect's (GitHub sends every download on to
    /// its blob store).
    static void CALLBACK onStatus(HINTERNET request, DWORD_PTR context, DWORD status, LPVOID, DWORD)
    {
        auto* self = reinterpret_cast<Call*>(context);
        if (!self || status != WINHTTP_CALLBACK_STATUS_SENDING_REQUEST)
            return;
#ifdef PORTAL_UPDATE_TEST_HOOKS
        testHooks().sendingSeen.fetch_add(1);
#endif
        if (!self->m_url.secure || self->m_revoked)
            return;
        const int64_t began = steadyMs();
        if (revoked(request, self->m_revocation))
            self->m_revoked = true;  // send() refuses it: nothing the server sends is read
        if (steadyMs() - began >= kSlowCheckMs)
            self->m_waited = true;  // for a revocation server, or for another request's check of the same chain
    }

    /// The request handle.
    void open()
    {
        close();
        HINTERNET request = WinHttpOpenRequest(m_connect, L"GET", m_url.path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                               WINHTTP_DEFAULT_ACCEPT_TYPES, m_url.secure ? WINHTTP_FLAG_SECURE : 0);
        if (!request)
            return;
        if (!m_followRedirects) {
            DWORD feature = WINHTTP_DISABLE_REDIRECTS;
            WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &feature, sizeof feature);
        }
        // WinHTTP's own revocation check (WINHTTP_ENABLE_SSL_REVOCATION) stays off: onStatus checks, with a time limit
        DWORD_PTR self = reinterpret_cast<DWORD_PTR>(this);
        WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &self, sizeof self);
        WinHttpSetStatusCallback(request, &Call::onStatus, WINHTTP_CALLBACK_FLAG_SEND_REQUEST, 0);
        if (m_decompress)
            setDecompression(request);
        for (const auto& line : m_headers)
            addHeader(request, line);
        m_request.store(request);
        if (m_stop.stop_requested())
            close();  // the stop came while this was made: its callback closed the one before
    }

    void close() noexcept
    {
        if (HINTERNET h = m_request.exchange(nullptr))
            WinHttpCloseHandle(h);
    }

    std::stop_token m_stop;
    Url m_url;
    bool m_followRedirects = true;
    bool m_decompress = false;
    const ProxySignIn& m_proxySignIn;
    RevocationState& m_revocation;
    bool m_revoked = false;
    bool m_waited = false;
    std::vector<std::wstring> m_headers;
    HINTERNET m_connect = nullptr;
    std::atomic<HINTERNET> m_request{ nullptr };
    std::optional<std::stop_callback<std::function<void()>>> m_callback;
};

/// "bytes 10-19/100"
bool parseContentRange(const std::string& value, uint64_t& first, uint64_t& last, uint64_t& total)
{
    const std::string_view v(value);
    if (!v.starts_with("bytes "))
        return false;
    const size_t dash = v.find('-', 6), slash = v.find('/', 6);
    if (dash == std::string_view::npos || slash == std::string_view::npos || dash > slash)
        return false;
    const auto number = [](std::string_view s, uint64_t& out) {
        const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
        return ec == std::errc() && end == s.data() + s.size() && !s.empty();
    };
    return number(v.substr(6, dash - 6), first) && number(v.substr(dash + 1, slash - dash - 1), last) && number(v.substr(slash + 1), total);
}

}  // namespace

Http::Http(const Options& options)
    : m_allowLoopbackHttp(options.allowLoopbackHttp), m_proxySignIn{ win::widen(options.proxyUser), win::widen(options.proxyPassword) }
{
    const std::wstring agent = L"PortalLauncher-Update/" + win::widen(engineVersion());
    const std::wstring proxy = win::widen(options.proxy);
    HINTERNET session =
        proxy.empty() ? WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)
                      : WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_NAMED_PROXY, proxy.c_str(), WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session && proxy.empty())
        session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
        return;
    WinHttpSetTimeouts(session, 15000, 15000, 30000, 30000);
    // TLS versions are Windows' own choice (WINHTTP_OPTION_SECURE_PROTOCOLS left alone): the installer is never
    // rebuilt, so a version that comes later must work without it, and one Windows retires must go without it
    DWORD connections = 16;
    WinHttpSetOption(session, WINHTTP_OPTION_MAX_CONNS_PER_SERVER, &connections, sizeof connections);
    m_session = session;
}

Http::~Http()
{
    if (m_session)
        WinHttpCloseHandle(static_cast<HINTERNET>(m_session));
}

std::expected<Http::Reply, Error> Http::get(const std::string& address, size_t limit, std::stop_token stop, bool json)
{
    const auto url = crack(address, m_allowLoopbackHttp);
    if (!url)
        return badAddress();
    if (!m_session)
        return lineFailure(ERROR_WINHTTP_INTERNAL_ERROR, false);
    Call call(static_cast<HINTERNET>(m_session), *url, true, stop, m_proxySignIn, m_revocation);
    call.decompress();
    if (json) {
        // no X-GitHub-Api-Version: a dated version is retired one day, and the installer is never rebuilt for it.
        // The fields read (tag_name, draft, prerelease, published_at, html_url, body, assets) are the default's.
        call.header(L"Accept: application/vnd.github+json");
    }
    const auto status = call.send();
    if (!status)
        return std::unexpected(status.error());
    Reply reply;
    reply.status = *status;
    reply.finalUrl = call.finalUrl();
    reply.rateLimited = reply.status == 429 || (reply.status == 403 && call.headerValue(L"X-RateLimit-Remaining") == "0");
    if (reply.status != 200)
        return reply;
    const auto read = call.read(
        [&](const uint8_t* data, size_t size) {
            reply.body.append(reinterpret_cast<const char*>(data), size);
            return true;
        },
        limit);
    if (!read)
        return std::unexpected(read.error());
    return reply;
}

std::expected<Http::Outcome, Error> Http::range(const std::string& address,
                                                uint64_t start,
                                                uint64_t end,
                                                uint64_t total,
                                                const Sink& sink,
                                                std::stop_token stop)
{
    const auto url = crack(address, m_allowLoopbackHttp);
    if (!url)
        return badAddress();
    if (!m_session)
        return lineFailure(ERROR_WINHTTP_INTERNAL_ERROR, false);
    Call call(static_cast<HINTERNET>(m_session), *url, true, stop, m_proxySignIn, m_revocation);
    call.header(L"Range: bytes=" + std::to_wstring(start) + L"-" + std::to_wstring(end - 1));
    const auto status = call.send();
    if (!status)
        return std::unexpected(status.error());
    switch (*status) {
        case 206:
            break;
        case 200:
            if (start != 0 || end != total)
                return Outcome::Refused;
            break;
        case 401:
        case 403:
        case 404:
        case 410:
            return Outcome::Expired;
        case 416:
            return Outcome::Changed;
        default:
            return failure(codes::httpStatus, "The server could not send the update. Try again in a moment.",
                           *status == 429 || *status >= 500, "status " + std::to_string(*status));
    }
    if (*status == 206) {
        uint64_t first = 0, last = 0, size = 0;
        if (!parseContentRange(call.headerValue(L"Content-Range"), first, last, size) || first != start || last != end - 1 ||
            (total && size != total))
            return Outcome::Changed;
    }
    uint64_t got = 0;
    const auto read = call.read(
        [&](const uint8_t* data, size_t size) {
            got += size;
            return sink(data, size);
        },
        end - start);
    if (!read)
        return std::unexpected(read.error());
    if (got != end - start)
        return failure(codes::offline, "The connection was cut. Portal will carry on from where it stopped.", true, "short range");
    return Outcome::Ok;
}

std::expected<Http::Probe, Error> Http::probe(const std::string& address, std::stop_token stop)
{
    const auto url = crack(address, m_allowLoopbackHttp);
    if (!url)
        return badAddress();
    if (!m_session)
        return lineFailure(ERROR_WINHTTP_INTERNAL_ERROR, false);
    Call call(static_cast<HINTERNET>(m_session), *url, true, stop, m_proxySignIn, m_revocation);
    call.header(L"Range: bytes=0-0");
    const auto status = call.send();
    if (!status)
        return std::unexpected(status.error());
    Probe probe;
    probe.url = call.finalUrl();
    if (probe.url.empty() || !crack(probe.url, m_allowLoopbackHttp))
        return failure(codes::httpStatus, "The server sent the download somewhere Portal does not go.", false, "redirected off https");
    if (*status == 206) {
        uint64_t first = 0, last = 0;
        probe.ranges = parseContentRange(call.headerValue(L"Content-Range"), first, last, probe.total) && first == 0 && last == 0;
        return probe;
    }
    if (*status == 200) {
        const std::string length = call.headerValue(L"Content-Length");
        std::from_chars(length.data(), length.data() + length.size(), probe.total);
        return probe;
    }
    if (*status == 404 || *status == 410)
        return failure(codes::releaseNotFound, "That version's download is not there any more.", false,
                       "status " + std::to_string(*status));
    // storage that refuses a freshly signed address (a clock out, a key rolled over) is over in a moment, as is a busy one
    const bool passing = *status == 401 || *status == 403 || *status == 429 || *status >= 500;
    return failure(codes::httpStatus, "The server could not send the update. Try again in a moment.", passing,
                   "status " + std::to_string(*status));
}

std::expected<uint64_t, Error> Http::whole(const std::string& address, const Sink& sink, std::stop_token stop)
{
    const auto url = crack(address, m_allowLoopbackHttp);
    if (!url)
        return badAddress();
    if (!m_session)
        return lineFailure(ERROR_WINHTTP_INTERNAL_ERROR, false);
    Call call(static_cast<HINTERNET>(m_session), *url, true, stop, m_proxySignIn, m_revocation);
    const auto status = call.send();
    if (!status)
        return std::unexpected(status.error());
    if (*status != 200)
        return failure(codes::httpStatus, "The server could not send the update. Try again in a moment.", *status == 429 || *status >= 500,
                       "status " + std::to_string(*status));
    return call.read(sink, UINT64_MAX);
}

}  // namespace portal::update::detail
