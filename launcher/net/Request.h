// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2022 flowln <flowlnlnln@gmail.com>
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2023 Rachel Powers <508861+Ryex@users.noreply.github.com>
 *  Copyright (c) 2023 Trial97 <alexandru.tripon97@gmail.com>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");

 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#pragma once

#include <QNetworkReply>
#include <QTimer>
#include <QUrl>
#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <utility>
#include <variant>

#include "EnumWrapper.h"
#include "HeaderProxy.h"
#include "HttpMetaCache.h"
#include "QObjectPtr.h"
#include "Sink.h"
#include "Validator.h"
#include "tasks/Task.h"

class QIODevice;
class QHttpMultiPart;

namespace Net {

enum class HttpMethodValue : std::uint8_t {
    Get,
    Post,
    Put,
    Patch,
    Delete,
    Head,
    Options,
    Connect,
    Trace,
};
struct HttpMethod : EnumWrapper<HttpMethod, HttpMethodValue> {
    static constexpr auto invalid() { return Get; };
    static constexpr auto mapping()
    {
        return std::array{ std::pair{ Get, "GET" },         std::pair{ Post, "POST" },       std::pair{ Put, "PUT" },
                           std::pair{ Patch, "PATCH" },     std::pair{ Delete, "DELETE" },   std::pair{ Head, "HEAD" },
                           std::pair{ Options, "OPTIONS" }, std::pair{ Connect, "CONNECT" }, std::pair{ Trace, "TRACE" } };
    };
    using enum HttpMethodValue;
    using Base = EnumWrapper<HttpMethod, HttpMethodValue>;
    using Base::Base; /* inherit ctor */
};

class Request : public Task {
    Q_OBJECT
   public:
    using Ptr = shared_qobject_ptr<class Request>;
    enum class Option : std::uint8_t {
        NoOptions = 0,
        AcceptLocalFiles = 1,
        MakeEternal = 2,
        AutoRetry = 4,
        AddAPIHeaders = 8,
    };
    Q_DECLARE_FLAGS(Options, Option)

    using DeviceFactory = std::function<std::expected<QIODevice*, QString>()>;
    using MultiPartFactory = std::function<std::expected<QHttpMultiPart*, QString>()>;
    using ByteArrayFactory = std::function<std::expected<QByteArray, QString>()>;
    using PostData = std::variant<std::monostate, QByteArray, DeviceFactory, MultiPartFactory, ByteArrayFactory>;
    using LogCatFunc = const QLoggingCategory& (*)();

    struct Spec {
        HttpMethod method = HttpMethod::Get;
        QUrl url{};
        Request::PostData data;
        Options options = Option::NoOptions;
        QString name{};
    };

   public:
#if defined(LAUNCHER_APPLICATION)
    static auto makeCached(const QUrl& url, MetaEntryPtr entry, Options options = Option::NoOptions) -> Request::Ptr;
#endif

    /**
     * Creates a request downloading to the returned QByteArray,.
     * The QByteArray will live as long as the Download object.
     */
    static auto makeByteArray(const QUrl& url, Options options = Option::NoOptions) -> std::pair<Request::Ptr, QByteArray*>;
    static auto makeByteArray(const QUrl& url, QByteArray postData, Options options = Option::NoOptions)
        -> std::pair<Request::Ptr, QByteArray*>;
    static auto makeFile(const QUrl& url, const QString& path, Options options = Option::NoOptions) -> Request::Ptr;
    static auto makeCustomRequest(const Spec& spec) -> Request::Ptr;

   public:
    ~Request() override = default;
    void addValidator(Validator* v);
    auto abort() -> bool override;
    auto canAbort() const -> bool override { return true; }

    void setNetwork(QNetworkAccessManager* network) { m_network = network; }
    void addHeaderProxy(std::unique_ptr<Net::HeaderProxy> proxy) { m_headerProxies.push_back(std::move(proxy)); }
    void setSink(std::unique_ptr<Sink> sink) { m_sink = std::move(sink); }
    void setLogCat(LogCatFunc logCat) { m_logCat = logCat; }

    /// How long the answer may stay silent, instead of the time from Settings: for something that can do without it.
    void setPatience(int milliseconds) { m_patienceMs = milliseconds; }

    // automatically handle HTTP 429 Too Many Requests errors and retry
    void enableAutoRetry(bool enable);

    QUrl url() const;
    void setUrl(QUrl url) { m_url = std::move(url); }
    int replyStatusCode() const;
    /// Why this PC would not take the data, in words for the player. Empty when that was not the trouble.
    QString sinkProblem() const { return m_sinkProblem; }
    QNetworkReply::NetworkError error() const;
    QString errorString() const;

   private:
    auto handleRedirect() -> bool;
    /// What went wrong with the answer, in words a person can act on where the network's own are not.
    QString plainReplyError() const;
    void handleAutoRetry(int64_t delay);
    virtual QNetworkReply* getReply(QNetworkRequest&);

   protected slots:
    void onProgress(qint64 bytesReceived, qint64 bytesTotal);
    void downloadError(QNetworkReply::NetworkError error);
    void sslErrors(const QList<QSslError>& errors);
    void downloadFinished();
    void downloadReadyRead();
    void executeTask() override;

   protected:
    // ToDo: Remove this constructor and use the Spec constructor instead. This is a temporary workaround to avoid breaking existing code.
    explicit Request();
    explicit Request(const QUrl& url, Options options = Option::NoOptions, const QString& name = QString());
    Request(const QUrl& url, QByteArray postData, Options options);
    explicit Request(const Spec& spec);

    std::unique_ptr<Sink> m_sink;
    Options m_options;

    LogCatFunc m_logCat = nullptr;

    std::chrono::time_point<std::chrono::steady_clock> m_lastProgressTime;
    qint64 m_lastProgressBytes = 0;

    QNetworkAccessManager* m_network = nullptr;

    /// Tells the sink about the answer before its first data. False when it cannot use it, with the reason in m_sinkProblem.
    bool beginSink();
    bool m_sinkBegun = false;
    /// Why the sink would not take the data, which says more than the network's own words about it.
    QString m_sinkProblem;

    /// the network reply
    std::unique_ptr<QNetworkReply> m_reply;
    QByteArray m_errorResponse;

    /// source URL
    QUrl m_url;
    std::vector<std::unique_ptr<Net::HeaderProxy>> m_headerProxies;

    int m_retryCount = 0;
    QTimer m_retryTimer;

    int m_redirectCount = 0;
    /// Where the request set out from while it follows a redirect; the next try starts there again.
    QUrl m_home;
    bool m_following = false;
    bool m_leftHome = false;

    /// How long the answer may go quiet before it is given up, and whether that is what stopped it.
    int m_transferTimeoutMs = 0;
    int m_patienceMs = 0;
    bool m_timedOut = false;

    /// A file fetched while a speed limit is chosen: read in turns, with a clock of its own, since the network's
    /// would take the pauses for silence.
    bool m_paced = false;
    bool m_sent = false;
    QTimer m_quiet;
    void hearOut();
    void wentQuiet();
    qint64 takeTurn(qint64 most);
    /// Passes on what has arrived, `most` bytes of it at most.
    qint64 readSome(qint64 most);

    HttpMethod m_httpMethod = HttpMethod::Get;
    PostData m_postData;
};

}  // namespace Net

Q_DECLARE_OPERATORS_FOR_FLAGS(Net::Request::Options)
