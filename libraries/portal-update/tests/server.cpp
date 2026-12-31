// SPDX-License-Identifier: GPL-3.0-only
#include "server.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace portal::update::testing {

namespace {

double nowSeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool sendAll(SOCKET s, const char* data, size_t size)
{
    while (size) {
        const int n = send(s, data, static_cast<int>(std::min<size_t>(size, 1 << 20)), 0);
        if (n <= 0)
            return false;
        data += n;
        size -= static_cast<size_t>(n);
    }
    return true;
}

struct WinsockInit {
    WinsockInit()
    {
        WSADATA data;
        WSAStartup(MAKEWORD(2, 2), &data);
    }
};

}  // namespace

Server::Server()
{
    static WinsockInit init;
    const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET)
        throw std::runtime_error("socket");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (bind(s, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 || listen(s, 64) != 0)
        throw std::runtime_error("bind");
    int length = sizeof address;
    getsockname(s, reinterpret_cast<sockaddr*>(&address), &length);
    m_port = ntohs(address.sin_port);
    m_listen = s;
    m_acceptor = std::thread([this] { acceptLoop(); });
}

Server::~Server()
{
    m_closing = true;
    closesocket(static_cast<SOCKET>(m_listen));
    if (m_acceptor.joinable())
        m_acceptor.join();
    std::vector<std::thread> connections;
    {
        std::lock_guard guard(m_mutex);
        for (const auto s : m_sockets)
            shutdown(static_cast<SOCKET>(s), SD_BOTH);
        connections.swap(m_connections);
    }
    for (auto& t : connections) {
        if (t.joinable())
            t.join();
    }
}

void Server::put(const std::string& path, std::shared_ptr<const std::string> body)
{
    std::lock_guard guard(m_mutex);
    m_bodies[path] = std::move(body);
}

void Server::redirect(const std::string& path, const std::string& to)
{
    std::lock_guard guard(m_mutex);
    m_redirects[path] = to;
}

void Server::status(const std::string& path, int code, bool rateLimited)
{
    std::lock_guard guard(m_mutex);
    if (code == 0)
        m_statuses.erase(path);
    else
        m_statuses[path] = { code, rateLimited };
}

std::string Server::proxySignIn()
{
    std::lock_guard guard(m_mutex);
    return m_proxySignIn;
}

std::string Server::url(const std::string& path) const
{
    return "http://127.0.0.1:" + std::to_string(m_port) + path;
}

void Server::acceptLoop()
{
    for (;;) {
        const SOCKET c = accept(static_cast<SOCKET>(m_listen), nullptr, nullptr);
        if (c == INVALID_SOCKET) {
            if (m_closing)
                return;
            continue;
        }
        const int one = 1;
        setsockopt(c, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof one);
        std::lock_guard guard(m_mutex);
        m_sockets.push_back(c);
        m_connections.emplace_back([this, c] { serve(c); });
    }
}

void Server::pace(size_t bytes)
{
    const double rate = faults.bytesPerSecond.load();
    if (rate <= 0)
        return;
    double until = 0;
    {
        // Every connection shares one line: each piece takes its turn on it. A line whose sender woke a little late
        // still has those bytes in its buffers, so up to 10 ms of the line's own idling is made up, not lost.
        std::lock_guard guard(m_lineMutex);
        const double now = nowSeconds();
        m_lineFreeAt = std::max(m_lineFreeAt, now - 0.010) + static_cast<double>(bytes) / rate;
        until = m_lineFreeAt;
    }
    const double wait = until - nowSeconds();
    if (wait <= 0)
        return;
    // Sleep() is 15.6 ms coarse; a pace of a few milliseconds a piece needs the high-resolution timer
    thread_local HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    LARGE_INTEGER due{};
    due.QuadPart = -static_cast<LONGLONG>(wait * 1e7);
    if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
        WaitForSingleObject(timer, INFINITE);
    else
        std::this_thread::sleep_for(std::chrono::duration<double>(wait));
}

void Server::serve(uintptr_t socketValue)
{
    const SOCKET s = static_cast<SOCKET>(socketValue);
    std::string pending;
    char buffer[16384];
    for (;;) {
        // one request: the line and the headers
        size_t end = pending.find("\r\n\r\n");
        while (end == std::string::npos) {
            const int n = recv(s, buffer, sizeof buffer, 0);
            if (n <= 0) {
                closesocket(s);
                return;
            }
            pending.append(buffer, static_cast<size_t>(n));
            end = pending.find("\r\n\r\n");
        }
        const std::string head = pending.substr(0, end);
        pending.erase(0, end + 4);
        ++requests;
        if (nowSeconds() < m_downUntil.load()) {
            // the line is down: nothing comes back
            closesocket(s);
            return;
        }
        const size_t firstSpace = head.find(' '), secondSpace = head.find(' ', firstSpace + 1);
        std::string path = head.substr(firstSpace + 1, secondSpace - firstSpace - 1);
        int64_t signature = -1;
        if (const size_t question = path.find('?'); question != std::string::npos) {
            const std::string_view query = std::string_view(path).substr(question + 1);
            if (query.starts_with("se="))
                std::from_chars(query.data() + 3, query.data() + query.size(), signature);
            path.resize(question);
        }
        std::string range;
        for (size_t at = head.find("\r\n"); at != std::string::npos;) {
            const size_t next = head.find("\r\n", at + 2);
            const std::string line = head.substr(at + 2, next == std::string::npos ? std::string::npos : next - at - 2);
            if (line.size() > 6 && _strnicmp(line.c_str(), "Range:", 6) == 0) {
                range = line.substr(6);
                range.erase(0, range.find_first_not_of(' '));
            }
            if (line.size() > 21 && _strnicmp(line.c_str(), "Proxy-Authorization: ", 21) == 0) {
                std::lock_guard guard(m_mutex);
                m_proxySignIn = line.substr(21);
            }
            at = next;
        }
        if (const int latency = faults.latencyMs.load(); latency > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(latency));

        std::shared_ptr<const std::string> body;
        std::string location;
        std::pair<int, bool> forced{ 0, false };
        {
            std::lock_guard guard(m_mutex);
            if (const auto r = m_redirects.find(path); r != m_redirects.end())
                location = r->second;
            if (const auto st = m_statuses.find(path); st != m_statuses.end())
                forced = st->second;
            if (const auto b = m_bodies.find(path); b != m_bodies.end())
                body = b->second;
        }
        const bool blob = path.starts_with("/blob/");
        const auto answer = [&](int code, const char* reason, const std::string& headers, const char* data, size_t size) {
            std::string out = "HTTP/1.1 " + std::to_string(code) + " " + reason + "\r\nContent-Length: " + std::to_string(size) +
                              "\r\nConnection: keep-alive\r\n" + headers + "\r\n";
            if (!sendAll(s, out.data(), out.size()))
                return false;
            // the body, paced and maybe damaged or cut: by the next body long enough to be cut where asked
            int64_t dropAfter = -1;
            if (int64_t want = faults.dropAfter.load();
                blob && want >= 0 && size > static_cast<uint64_t>(want) && faults.dropAfter.compare_exchange_strong(want, -1))
                dropAfter = want;
            size_t sent = 0;
            while (sent < size) {
                size_t piece = std::min<size_t>(size - sent, 64 << 10);
                if (dropAfter >= 0 && sent + piece > static_cast<size_t>(dropAfter))
                    piece = static_cast<size_t>(dropAfter) - sent;
                if (piece == 0) {
                    if (const int outage = faults.outageMs.load(); outage > 0)
                        m_downUntil = nowSeconds() + outage / 1000.0;
                    shutdown(s, SD_BOTH);
                    return false;
                }
                if (nowSeconds() < m_downUntil.load()) {
                    shutdown(s, SD_BOTH);  // the line went down under this one too
                    return false;
                }
                pace(piece);
                if (!sendAll(s, data + sent, piece))
                    return false;
                sent += piece;
                if (blob)
                    bodyBytes += piece;
            }
            return true;
        };
        bool ok = true;
        if (!location.empty()) {
            const std::string signedTo = location + "?se=" + std::to_string(++signedSoFar);
            ok = answer(302, "Found", "Location: " + (location.starts_with("http") ? signedTo : url(signedTo)) + "\r\n", nullptr, 0);
        } else if (forced.first) {
            ok = answer(forced.first, "Forced",
                        forced.second         ? "X-RateLimit-Remaining: 0\r\n"
                        : forced.first == 407 ? "Proxy-Authenticate: Basic realm=\"tests\"\r\n"
                                              : "",
                        nullptr, 0);
        } else if (!body) {
            ok = answer(404, "Not Found", "", nullptr, 0);
        } else if (blob && signature >= 0 && signature <= faults.expireSigned.load()) {
            const char* why = "Signature not valid in the specified time frame";
            ok = answer(403, "Server failed to authenticate the request", "", why, std::strlen(why));
        } else {
            uint64_t first = 0, last = body->size() ? body->size() - 1 : 0;
            bool partial = false;
            if (!range.empty() && !faults.refuseRanges) {
                if (range.find(',') != std::string::npos) {
                    const char* why = "Unsupported client range";
                    ok = answer(501, why, "", why, std::strlen(why));
                    if (!ok)
                        break;
                    continue;
                }
                uint64_t a = 0, b = 0;
                const size_t dash = range.find('-');
                const bool parsed = range.starts_with("bytes=") && dash != std::string::npos &&
                                    std::from_chars(range.data() + 6, range.data() + dash, a).ec == std::errc() &&
                                    std::from_chars(range.data() + dash + 1, range.data() + range.size(), b).ec == std::errc();
                if (parsed && a <= b && b < body->size()) {
                    first = a;
                    last = b;
                    partial = true;
                } else {
                    ok =
                        answer(416, "Range Not Satisfiable", "Content-Range: bytes */" + std::to_string(body->size()) + "\r\n", nullptr, 0);
                    if (!ok)
                        break;
                    continue;
                }
            }
            const size_t size = body->size() ? static_cast<size_t>(last - first + 1) : 0;
            const char* data = body->data() + first;
            std::string damaged;
            const int64_t at = faults.corruptAt.load();
            if (blob && path.ends_with(".zip") && at >= 0 && static_cast<uint64_t>(at) >= first && static_cast<uint64_t>(at) <= last &&
                faults.corruptTimes.load() != 0) {
                if (faults.corruptTimes.load() > 0)
                    --faults.corruptTimes;
                damaged.assign(data, size);
                char& byte = damaged[static_cast<size_t>(at - static_cast<int64_t>(first))];
                byte = static_cast<char>(byte ^ 0x5A);
                data = damaged.data();
            }
            uint64_t saidFirst = first, saidLast = last, saidSize = body->size();
            if (int wrong = faults.wrongContentRange.load();
                partial && blob && last > first && wrong > 0 && faults.wrongContentRange.compare_exchange_strong(wrong, 0)) {
                if (wrong == 1) {
                    ++saidFirst;
                    ++saidLast;
                } else {
                    saidSize += 4096;
                }
            }
            if (partial)
                ok = answer(206, "Partial Content",
                            "Content-Range: bytes " + std::to_string(saidFirst) + "-" + std::to_string(saidLast) + "/" +
                                std::to_string(saidSize) + "\r\nAccept-Ranges: bytes\r\n",
                            data, size);
            else
                ok = answer(200, "OK", "Accept-Ranges: bytes\r\n", data, size);
        }
        if (!ok)
            break;
    }
    closesocket(s);
}

}  // namespace portal::update::testing
