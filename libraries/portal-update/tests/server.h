// SPDX-License-Identifier: GPL-3.0-only
// A small HTTP/1.1 server on 127.0.0.1 for the tests and benchmarks. It plays GitHub's release downloads: a
// redirect to the "storage", which answers single ranges with 206 and refuses several ranges in one request with
// 501, like Azure Blob does. Faults can be turned on: whole files only, signed addresses that expire, connections
// cut part way, a line that then stays down, bytes damaged on the way, a wrong Content-Range, a slow line.
#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace portal::update::testing {

class Server {
   public:
    Server();
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    /// Serves `body` at `path`.
    void put(const std::string& path, std::shared_ptr<const std::string> body);
    void put(const std::string& path, std::string body) { put(path, std::make_shared<const std::string>(std::move(body))); }
    /// Answers `path` with a 302 to `to`, signed the way the storage behind GitHub signs addresses (?se=<n>).
    void redirect(const std::string& path, const std::string& to);
    /// Answers `path` with this status and no body (0 clears it).
    void status(const std::string& path, int status, bool rateLimited = false);

    std::string url(const std::string& path) const;

    struct Faults {
        std::atomic<bool> refuseRanges{ false };  ///< 200 and the whole file, to any range
        std::atomic<int64_t> expireSigned{ -1 };  ///< addresses signed up to this one get 403, as when they run out
        std::atomic<int64_t> corruptAt{ -1 };     ///< flip this byte of a zip served under /blob/ ...
        std::atomic<int> corruptTimes{ 0 };       ///< ... this many times; -1 for always
        std::atomic<int64_t> dropAfter{ -1 };     ///< cut the next body longer than this after this many bytes, once
        std::atomic<int> outageMs{ 0 };           ///< after that cut, the line is down this long: every connection cut
        /// The next range of more than one byte under /blob/ answers with a Content-Range that is not the one asked
        /// for, once: 1 one byte on from it, 2 with the file's size wrong.
        std::atomic<int> wrongContentRange{ 0 };
        std::atomic<double> bytesPerSecond{ 0 };  ///< the line, shared by every connection; 0 for no limit
        std::atomic<int> latencyMs{ 0 };          ///< before every answer
    } faults;

    std::atomic<uint64_t> bodyBytes{ 0 };   ///< body bytes sent under /blob/
    std::atomic<int64_t> signedSoFar{ 0 };  ///< every redirect hands out an address signed with the next number
    std::atomic<uint64_t> requests{ 0 };
    /// The Proxy-Authorization of the last request that had one.
    std::string proxySignIn();

    void resetCounters()
    {
        bodyBytes = 0;
        requests = 0;
    }

   private:
    void acceptLoop();
    void serve(uintptr_t socket);
    void pace(size_t bytes);

    uintptr_t m_listen = ~uintptr_t(0);
    int m_port = 0;
    std::atomic<bool> m_closing{ false };
    std::thread m_acceptor;
    std::mutex m_mutex;
    std::vector<std::thread> m_connections;
    std::vector<uintptr_t> m_sockets;
    std::map<std::string, std::shared_ptr<const std::string>> m_bodies;
    std::map<std::string, std::string> m_redirects;
    std::map<std::string, std::pair<int, bool>> m_statuses;
    std::string m_proxySignIn;
    std::atomic<double> m_downUntil{ 0 };  ///< seconds on the steady clock when the line is back
    std::mutex m_lineMutex;
    double m_lineFreeAt = 0;  ///< seconds on the steady clock when the line is free again
};

}  // namespace portal::update::testing
