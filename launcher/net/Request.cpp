// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2022 flowln <flowlnlnln@gmail.com>
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2023 TheKodeToad <TheKodeToad@proton.me>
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

#include "Request.h"
#include "NetworkAccess.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QIODevice>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QThread>
#include <QUrl>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>
#include <variant>

#ifdef LAUNCHER_APPLICATION
#include "Application.h"
#include "net/ApiHeaderProxy.h"
#include "net/ChecksumValidator.h"
#include "net/MetaCacheSink.h"
#include "net/Online.h"
#include "net/SpeedLimit.h"
#include "settings/SettingsObject.h"
#else
#include "BuildConfig.h"
#endif
#include "net/ByteArraySink.h"
#include "net/FileSink.h"
#include "net/Logging.h"
#include "tasks/Task.h"

#include "MMCTime.h"
#include "StringUtils.h"

namespace Net {

namespace {
auto logCatForMethod(HttpMethod method) -> Request::LogCatFunc
{
    switch (method.value()) {
        case HttpMethod::Get:
            return taskDownloadLogC;
        case HttpMethod::Post:
            return taskUploadLogC;
        default:
            break;
    }
    return taskNetLogC;
}
}  // namespace

Request::Request() : Request(Spec{}) {}

Request::Request(const QUrl& url, Options options, const QString& name)
    : Request(Spec{ .method = HttpMethod::Get, .url = url, .data = std::monostate{}, .options = options, .name = name })
{}

Request::Request(const QUrl& url, QByteArray postData, Options options)
    : Request(Spec{ .method = HttpMethod::Post, .url = url, .data = std::move(postData), .options = options })
{}

Request::Request(const Spec& spec) : m_options(spec.options), m_url(spec.url), m_httpMethod(spec.method), m_postData(spec.data)
{
    m_retryTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, &Request::executeTask);
    m_quiet.setSingleShot(true);
    connect(&m_quiet, &QTimer::timeout, this, &Request::wentQuiet);

    if (spec.name.isEmpty()) {
        setObjectName(QString("BYTES:") + m_url.toString());
    } else {
        setObjectName(spec.name);
    }
    m_logCat = logCatForMethod(m_httpMethod);
#ifdef LAUNCHER_APPLICATION
    if (spec.options.testFlag(Option::AddAPIHeaders)) {
        addHeaderProxy(std::make_unique<ApiHeaderProxy>());
    }
#endif
}

void Request::addValidator(Validator* v)
{
    m_sink->addValidator(v);
}

void Request::executeTask()
{
    setStatus(tr("Requesting %1").arg(StringUtils::truncateUrlHumanFriendly(m_url, 80)));

    if (m_network == nullptr) {
#ifdef LAUNCHER_APPLICATION
        m_network = APPLICATION->network();
#else
        qCCritical(m_logCat) << getUid().toString() << "No network manager set for request:" << m_url.toString();
        emitFailed("No network manager set for request");
        return;
#endif
    }
    if (!std::exchange(m_following, false) && !m_home.isEmpty()) {
        m_url = m_home;
        m_home.clear();
        m_redirectCount = 0;
        m_leftHome = false;
    }
    if (getState() == Task::State::AbortedByUser) {
        qCWarning(m_logCat) << getUid().toString() << "Attempt to start an aborted Request:" << m_url.toString();
        emitAborted();
        return;
    }

    QNetworkRequest request(m_url);
    m_sinkBegun = false;
    m_sinkProblem.clear();
    auto result = m_sink->init(request);
    if (!result) {
        emitFailed(result.error());
        return;
    }
    switch (*result) {
        case Sink::InitType::Ok:
            qCDebug(m_logCat) << getUid().toString() << "Running" << m_url.toString();
            break;
        case Sink::InitType::CacheHit:
            qCDebug(m_logCat) << getUid().toString() << "Request cache hit" << m_url.toString();
            emitSucceeded();
            return;
    }

#ifdef LAUNCHER_APPLICATION
    m_paced = m_httpMethod == HttpMethod::Get && m_sink->keepsFile() && thread() == QCoreApplication::instance()->thread() &&
              Net::SpeedLimit::get()->chosen();
    // Small files arrive whole, faster than the limit allows; the next one is asked for when they are paid for.
    if (const int owed = m_paced ? Net::SpeedLimit::get()->owedMs() : 0; owed > 0) {
        // Still on its way to where a redirect led, and not from the start again.
        m_following = !m_home.isEmpty();
        m_retryTimer.start(owed);
        return;
    }
    auto userAgent = APPLICATION->getUserAgent();
#else
    auto userAgent = BuildConfig.USER_AGENT;
#endif
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent.toUtf8());
    for (auto& headerProxy : m_headerProxies) {
        if (!m_leftHome || headerProxy->looksAtHost())
            headerProxy->writeHeaders(request);
    }
    // A redirect takes every header along, so one that says who asks is followed here, with the headers chosen again
    // for where it leads. What is sent rather than fetched stays on its server.
    if (!m_home.isEmpty() || saysWhoAsks(request)) {
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, m_httpMethod == HttpMethod::Get ? QNetworkRequest::ManualRedirectPolicy
                                                                                                       : QNetworkRequest::SameOriginRedirectPolicy);
    }

#ifdef LAUNCHER_APPLICATION
    request.setTransferTimeout(APPLICATION->settings()->get("RequestTimeout").toInt() * 1000);
#else
    request.setTransferTimeout();
#endif
    if (m_patienceMs > 0) {
        request.setTransferTimeout(m_patienceMs);
    }
    m_transferTimeoutMs = request.transferTimeout();
    m_timedOut = false;
    m_sent = false;
    if (m_paced) {
        // Over HTTP/2 every file from a server shares one connection, and Qt reads that as fast as it comes.
        request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
        request.setTransferTimeout(0);
    }

    m_lastProgressTime = std::chrono::steady_clock::now();
    m_lastProgressBytes = 0;

    auto* rep = getReply(request);
    if (rep == nullptr) {  // it failed
        return;
    }
    m_reply.reset(rep);
    connect(rep, &QNetworkReply::uploadProgress, this, &Request::onProgress);
    connect(rep, &QNetworkReply::downloadProgress, this, &Request::onProgress);
    connect(rep, &QNetworkReply::finished, this, &Request::downloadFinished);
    connect(rep, &QNetworkReply::errorOccurred, this, &Request::downloadError);
    connect(rep, &QNetworkReply::sslErrors, this, &Request::sslErrors);
    connect(rep, &QNetworkReply::readyRead, this, &Request::downloadReadyRead);
    if (m_paced) {
        // What nobody has read yet stays with the server once this much is here.
        rep->setReadBufferSize(128 * 1024);
        connect(rep, &QNetworkReply::requestSent, this, [this] {
            m_sent = true;
            hearOut();
        });
        hearOut();
    }
}

// The time the answer may stay silent begins again. No time at all means it may stay silent for ever.
void Request::hearOut()
{
    if (m_transferTimeoutMs > 0) {
        m_quiet.start(m_transferTimeoutMs);
    }
}

void Request::wentQuiet()
{
#ifdef LAUNCHER_APPLICATION
    if (!m_reply || m_state != State::Running) {
        return;
    }
    // Held back here, or still in line behind other files from the same server, is not silence.
    if (m_reply->bytesAvailable() > 0 || (!m_sent && Net::SpeedLimit::get()->movedWithin(m_transferTimeoutMs))) {
        hearOut();
        return;
    }
    m_reply->abort();
#endif
}

void Request::onProgress(qint64 bytesReceived, qint64 bytesTotal)
{
    auto now = std::chrono::steady_clock::now();
    auto elapsed = now - m_lastProgressTime;

    // use milliseconds for speed precision
    auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
    auto bytesReceivedSince = bytesReceived - m_lastProgressBytes;
    auto dlSpeedBps = static_cast<double>(bytesReceivedSince) / static_cast<double>(elapsedMs.count()) * 1000;
    auto remainingTimeS =  static_cast<double>(bytesTotal - bytesReceived) / dlSpeedBps;

    // A download that went on where it stopped counts what was here already, but not towards its speed.
    if (const qint64 resumed = m_sink->resumedFrom(); resumed > 0 && bytesTotal > 0) {
        bytesReceived += resumed;
        bytesTotal += resumed;
    }

    //: Current amount of bytes downloaded, out of the total amount of bytes in the download
    QString dlProgress = tr("%1 / %2")
                             .arg(StringUtils::humanReadableFileSize(bytesReceived))
                             .arg(StringUtils::humanReadableFileSize(bytesTotal));

    QString dlSpeedStr;
    if (elapsedMs.count() > 0) {
        auto strEta = bytesTotal > 0 ? Time::humanReadableDuration(remainingTimeS) : tr("unknown");
        //: Download speed, in bytes per second (remaining download time in parenthesis)
        dlSpeedStr = tr("%1 /s (%2)").arg(StringUtils::humanReadableFileSize(static_cast<qint64>(dlSpeedBps))).arg(strEta);
    } else {
        //: Download speed at 0 bytes per second
        dlSpeedStr = tr("0 B/s");
    }

    setDetails(dlProgress + "\n" + dlSpeedStr);

    setProgress(bytesReceived, bytesTotal);
}

void Request::downloadError(QNetworkReply::NetworkError error)
{
    if (error == QNetworkReply::OperationCanceledError || error == QNetworkReply::TimeoutError) {
        // Nothing here cancels a running request but the transfer timeout: the user's abort and a
        // refused answer both leave the running state first. Which of the two errors it is depends on Qt's version.
        m_timedOut = m_state == State::Running;
        qCCritical(m_logCat) << getUid().toString() << (m_timedOut ? "Timed out" : "Aborted") << m_url.toString();
#ifdef LAUNCHER_APPLICATION
        if (m_timedOut && QThread::currentThread() == QCoreApplication::instance()->thread()) {
            if (replyStatusCode() <= 0) {
                Net::Online::get()->silence(m_url.host());
            } else {
                Net::Online::get()->wonder();
            }
        }
#endif
        // A network that swallows requests is as good as none: the copy that is here will do.
        const bool localWillDo = m_timedOut && m_options.testFlag(Option::AcceptLocalFiles) && m_sink->hasLocalData();
        m_state = localWillDo ? State::Succeeded : State::Failed;
    } else if (replyStatusCode() == 429 /* HTTP Too Many Requests*/ && m_options.testFlag(Option::AutoRetry)) {
        qCDebug(m_logCat) << getUid().toString() << "Rate Limited!";
        auto delay = static_cast<int64_t>(10 * std::pow(2, m_retryCount));
        if (m_reply->hasRawHeader("Retry-After")) {
            auto retryAfter = m_reply->rawHeader("Retry-After");
            if (retryAfter.trimmed().endsWith("GMT")) /* HTTP Date format */ {
                auto afterTimestamp = QDateTime::fromString(QString::fromUtf8(retryAfter.trimmed()), "ddd, dd MMM yyyy HH:mm:ss 'GMT'");
                if (afterTimestamp.isValid()) {
                    auto seconds = QDateTime::currentDateTime().secsTo(afterTimestamp);
                    if (seconds > 0) {
                        delay = seconds;
                    }
                }
            } else {
                bool ok = false;
                auto seconds = retryAfter.toLongLong(&ok);
                if (ok && seconds > 0) {
                    delay = seconds;
                }
            }
        }
        handleAutoRetry(delay);
    } else {
        if (m_options.testFlag(Option::AcceptLocalFiles)) {
            if (m_sink->hasLocalData()) {
                m_state = State::Succeeded;
                return;
            }
        }
        // error happened during download.
        qCCritical(m_logCat) << getUid().toString() << "Failed" << m_url.toString() << "with error" << error;
        if (m_reply) {
            qCCritical(m_logCat) << getUid().toString() << "HTTP status:" << replyStatusCode() << errorString();
        }
        if (m_errorResponse.size() > 0) {
            qCCritical(m_logCat) << getUid().toString() << "Response from server:" << m_errorResponse;
        }
        m_state = State::Failed;
    }
}

void Request::sslErrors(const QList<QSslError>& errors)
{
    int i = 1;
    for (const auto& error : errors) {
        qCCritical(m_logCat).nospace() << getUid().toString() << " Request " << m_url.toString() << " SSL Error #" << i << ": "
                                       << error.errorString();
        auto cert = error.certificate();
        qCCritical(m_logCat) << getUid().toString() << "Certificate in question:\n" << cert.toText();
        i++;
    }
}

auto Request::handleRedirect() -> bool
{
    // A new thing that was made is said with the same header, and is no redirect.
    if (const int status = replyStatusCode(); status < 300 || status >= 400)
        return false;
    QUrl redirect = m_reply->header(QNetworkRequest::LocationHeader).toUrl();
    if (!redirect.isValid()) {
        if (!m_reply->hasRawHeader("Location")) {
            // no redirect -> it's fine to continue
            return false;
        }
        // there is a Location header, but it's not correct. we need to apply some workarounds...
        QByteArray redirectBA = m_reply->rawHeader("Location");
        if (redirectBA.size() == 0) {
            // empty, yet present redirect header? WTF?
            return false;
        }
        QString redirectStr = QString::fromUtf8(redirectBA);

        if (redirectStr.startsWith("//")) {
            /*
             * IF the URL begins with //, we need to insert the URL scheme.
             * See: https://bugreports.qt.io/browse/QTBUG-41061
             * See: http://tools.ietf.org/html/rfc3986#section-4.2
             */
            redirectStr = m_reply->url().scheme() + ":" + redirectStr;
        } else if (redirectStr.startsWith("/")) {
            /*
             * IF the URL begins with /, we need to process it as a relative URL
             */
            auto url = m_reply->url();
            url.setPath(redirectStr, QUrl::TolerantMode);
            redirectStr = url.toString();
        }

        /*
         * Next, make sure the URL is parsed in tolerant mode. Qt doesn't parse the location header in tolerant mode, which causes
         * issues.
         * FIXME: report Qt bug for this
         */
        redirect = QUrl(redirectStr, QUrl::TolerantMode);
        if (!redirect.isValid()) {
            qCWarning(m_logCat) << getUid().toString() << "Failed to parse redirect URL:" << redirectStr;
            downloadError(QNetworkReply::ProtocolFailure);
            return false;
        }
        qCDebug(m_logCat) << getUid().toString() << "Fixed location header:" << redirect;
    } else {
        qCDebug(m_logCat) << getUid().toString() << "Location header:" << redirect;
    }

    redirect = m_reply->url().resolved(redirect);
    // Qt followed it as far as it stays on its server; what is sent goes no further.
    if (m_httpMethod != HttpMethod::Get) {
        qCWarning(m_logCat) << getUid().toString() << "Not sending on to" << redirect;
        m_state = State::Failed;
        m_sinkProblem = tr("%1 sent this on to another server, so it was stopped. Try again later.").arg(m_url.host());
        return false;
    }
    if (m_url.scheme() == QLatin1String("https") && redirect.scheme() != QLatin1String("https")) {
        qCWarning(m_logCat) << getUid().toString() << "Not following a redirect without a secure connection:" << redirect;
        m_sink->abort();
        emitFailed(tr("%1 sent the download on without a secure connection, so it was stopped. Try again later.").arg(m_url.host()));
        return true;
    }
    if (m_home.isEmpty())
        m_home = m_url;
    m_leftHome = m_leftHome || !sameOrigin(m_url, redirect);
    m_url = redirect;
    qCDebug(m_logCat) << getUid().toString() << "Following redirect to" << m_url.toString();
    if (++m_redirectCount > 10) {
        qCWarning(m_logCat) << getUid().toString() << "Too many redirects for" << m_url.toString();
        m_sink->abort();
        emitFailed(tr("Too many redirects"));
        return true;
    }
    // This runs while the answer is telling that it finished, so it goes only once that is through.
    m_reply->disconnect(this);
    m_reply.release()->deleteLater();
    m_following = true;
    executeTask();

    return true;
}

void Request::handleAutoRetry(int64_t delay)
{
    m_retryCount++;
    if (delay > 60 || m_retryCount > 4) {
        /* 1 minute is too long to wait for retry, fail for now */
        auto retryAfter = QDateTime::currentDateTime().addSecs(delay);
        emitFailed(tr("Request Rate Limited for %n second(s): Retry After %1", "seconds", static_cast<int>(delay))
                       .arg(retryAfter.toLocalTime().toString(QLocale::system().dateTimeFormat(QLocale::ShortFormat))));
        return;
    }
    qCDebug(m_logCat) << getUid().toString() << "Retyring Request in" << delay << "seconds";
    setStatus(tr("Rate Limited: Waiting %n second(s)", "seconds", static_cast<int>(delay)));
    m_retryTimer.setTimerType(Qt::VeryCoarseTimer);
    m_retryTimer.setSingleShot(true);
    m_retryTimer.setInterval(static_cast<int>(delay) * 1000);
    m_retryTimer.start();
}

void Request::downloadFinished()
{
    m_quiet.stop();
    // currently waiting for retry
    if (m_retryTimer.isActive()) {
        return;
    }

    // handle HTTP redirection first
    if (handleRedirect()) {
        qCDebug(m_logCat) << getUid().toString() << "Request redirected:" << m_url.toString();
        return;
    }

    // if the download failed before this point ...
    if (m_state == State::Succeeded)  // pretend to succeed so we continue processing :)
    {
        qCDebug(m_logCat) << getUid().toString() << "Request failed but we are allowed to proceed:" << m_url.toString();
        m_sink->abort();
        emit succeeded();
        emit finished();
        return;
    }
    if (m_state == State::Failed) {
        qCDebug(m_logCat) << getUid().toString() << "Request failed in previous step:" << m_url.toString();
        // An answer without a body still has something to say, such as that there is no such part of the file.
        if (replyStatusCode() >= 400)
            beginSink();
        m_sink->abort();
        m_failReason = m_sinkProblem.isEmpty() ? plainReplyError() : m_sinkProblem;
        emit failed(m_failReason);
        emit finished();
        return;
    }
    if (m_state == State::AbortedByUser) {
        qCDebug(m_logCat) << getUid().toString() << "Request aborted in previous step:" << m_url.toString();
        m_sink->abort();
        emit aborted();
        emit finished();
        return;
    }

    // make sure we got all the remaining data, if any
    if (!beginSink()) {
        m_sink->abort();
        emitFailed(m_sinkProblem);
        return;
    }
    auto data = m_reply->readAll();
    if (!data.isEmpty()) {
        qCDebug(m_logCat) << getUid().toString() << "Writing extra" << data.size() << "bytes";
#ifdef LAUNCHER_APPLICATION
        if (m_paced) {
            Net::SpeedLimit::get()->spend(data.size());
        }
#endif
        auto result = m_sink->write(data);
        if (!result) {
            qCDebug(m_logCat) << getUid().toString() << "Request failed to write:" << m_url.toString();
            m_sink->abort();
            emitFailed(result.error());
            return;
        }
    }

    // otherwise, finalize the whole graph
    auto result = m_sink->finalize(*m_reply);
    if (!result) {
        qCDebug(m_logCat) << getUid().toString() << "Request failed to finalize:" << m_url.toString();
        m_sink->abort();
        emitFailed(result.error());
        return;
    }

    qCDebug(m_logCat) << getUid().toString() << "Request succeeded:" << m_url.toString();
    emitSucceeded();
}

bool Request::beginSink()
{
    if (m_sinkBegun)
        return true;
    m_sinkBegun = true;
    if (auto result = m_sink->begin(*m_reply); !result) {
        m_sinkProblem = result.error();
        return false;
    }
    return true;
}

void Request::downloadReadyRead()
{
#ifdef LAUNCHER_APPLICATION
    if (m_paced && m_state == State::Running) {
        hearOut();
        if (Net::SpeedLimit::get()->inForce() > 0) {
            Net::SpeedLimit::get()->queue(this, [this](qint64 most) { return takeTurn(most); });
            return;
        }
    }
    const qint64 taken = readSome(std::numeric_limits<qint64>::max());
    // What comes in when nothing holds it back says how fast the line is.
    if (taken > 0 && thread() == QCoreApplication::instance()->thread() && Net::SpeedLimit::get()->inForce() == 0) {
        Net::SpeedLimit::get()->passed(taken);
    }
#else
    readSome(std::numeric_limits<qint64>::max());
#endif
}

qint64 Request::takeTurn(qint64 most)
{
#ifdef LAUNCHER_APPLICATION
    // It may have finished or been stopped while it waited.
    if (!m_reply || m_state != State::Running || m_reply->isFinished()) {
        return 0;
    }
    const qint64 taken = readSome(most);
    Net::SpeedLimit::get()->spend(taken);
    if (m_state == State::Running && m_reply && !m_reply->isFinished()) {
        hearOut();
        if (m_reply->bytesAvailable() > 0) {
            Net::SpeedLimit::get()->queue(this, [this](qint64 next) { return takeTurn(next); });
        }
    }
    return taken;
#else
    return readSome(most);
#endif
}

qint64 Request::readSome(qint64 most)
{
    if (m_state == State::Running) {
        // The page that comes with a redirect is not what was asked for.
        if (const int status = replyStatusCode(); status >= 300 && status < 400 && m_reply->hasRawHeader("Location")) {
            return m_reply->readAll().size();
        }
        if (!beginSink()) {
            m_state = Task::State::Failed;
            qCCritical(m_logCat) << getUid().toString() << "Cannot use the answer:" << m_sinkProblem;
            // The rest of it would be downloaded for nothing.
            m_reply->abort();
            return 0;
        }
        auto data = m_reply->read(std::min(most, m_reply->bytesAvailable()));
        auto result = m_sink->write(data);
        if (replyStatusCode() >= 400) {
            m_errorResponse.append(data);
        }
        if (!result) {
            m_state = Task::State::Failed;
            m_failReason = result.error();
            m_sinkProblem = m_failReason;
            qCCritical(m_logCat) << getUid().toString() << "Failed to process response chunk:" << m_failReason;
            // A full drive does not get better by downloading the rest.
            m_reply->abort();
            return 0;
        }
        // qDebug() << "Request" << m_url.toString() << "gained" << data.size() << "bytes";
        return data.size();
    }
    qCCritical(m_logCat) << getUid().toString() << "Cannot write download data! illegal status" << m_status;
    return 0;
}

auto Request::abort() -> bool
{
    m_retryTimer.stop();
    m_quiet.stop();
    m_state = State::AbortedByUser;
    if (m_reply && !m_reply->isFinished()) {
        disconnect(m_reply.get(), &QNetworkReply::errorOccurred, nullptr, nullptr);
        m_reply->abort();
    } else {
        emit aborted();
        emit finished();
    }
    return true;
}

int Request::replyStatusCode() const
{
    return m_reply ? m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() : -1;
}

QNetworkReply::NetworkError Request::error() const
{
    return m_reply ? m_reply->error() : QNetworkReply::NoError;
}

QUrl Request::url() const
{
    return m_url;
}

QString Request::errorString() const
{
    return m_reply ? plainReplyError() : "";
}

QString Request::plainReplyError() const
{
    const QString host = m_url.host().isEmpty() ? m_url.toString() : m_url.host();
    if (m_timedOut) {
        const int seconds = std::max(1, m_transferTimeoutMs / 1000);
        return tr("No data arrived from %1 for %n second(s). Check your connection and try again.", nullptr, seconds).arg(host);
    }
    if (m_reply && m_reply->error() == QNetworkReply::SslHandshakeFailedError)
        return tr("Secure connection to %1 failed. Check the PC's clock, or HTTPS scanning in your antivirus.").arg(host);
    return m_reply ? m_reply->errorString() : QString();
}

void Request::enableAutoRetry(bool enable)
{
    if (enable) {
        m_options |= Option::AutoRetry;
    } else {
        m_options &= ~static_cast<std::uint8_t>(Option::AutoRetry);
    }
}

QNetworkReply* Request::getReply(QNetworkRequest& request)
{
    if (m_httpMethod == HttpMethod::Get) {
        Q_ASSERT(std::holds_alternative<std::monostate>(m_postData));
        return m_network->get(request);
    }
    return std::visit(
        [this, &request](const auto& data) -> QNetworkReply* {
            using T = std::remove_cvref_t<decltype(data)>;
            const auto verb = m_httpMethod.toString().toUtf8();
            if constexpr (std::is_same_v<T, QByteArray>) {
                if (m_httpMethod == HttpMethod::Post && !request.hasRawHeader("Content-Type")) {
                    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
                }
                return m_network->sendCustomRequest(request, verb, data);
            } else if constexpr (std::is_same_v<T, ByteArrayFactory>) {
                if (m_httpMethod == HttpMethod::Post && !request.hasRawHeader("Content-Type")) {
                    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
                }
                auto body = data();
                if (!body) {
                    emitFailed(body.error());
                    return nullptr;
                }
                return m_network->sendCustomRequest(request, verb, body.value());

            } else if constexpr (std::is_same_v<T, std::monostate>) {
                return m_network->sendCustomRequest(request, verb);
            } else if constexpr (std::is_same_v<T, DeviceFactory>) {
                auto payload = data();
                if (!payload) {
                    emitFailed(payload.error());
                    return nullptr;
                }
                auto device = payload.value();
                if (device != nullptr) {
                    device->setParent(this);
                }
                return m_network->sendCustomRequest(request, verb, device);
            } else if constexpr (std::is_same_v<T, MultiPartFactory>) {
                auto payload = data();
                if (!payload) {
                    emitFailed(payload.error());
                    return nullptr;
                }
                auto multiPart = payload.value();
                if (multiPart != nullptr) {
                    multiPart->setParent(this);
                }
                return m_network->sendCustomRequest(request, verb, multiPart);
            }
        },
        m_postData);
}

#ifdef LAUNCHER_APPLICATION
auto Request::makeCached(const QUrl& url, MetaEntryPtr entry, Options options) -> Ptr
{
    auto dl = Ptr(new Request(url, options, (QString("CACHE:") + url.toString())));
    auto* md5Node = new ChecksumValidator(QCryptographicHash::Md5);
    auto* cachedNode = new MetaCacheSink(std::move(entry), md5Node, options.testFlag(Option::MakeEternal));
    dl->m_sink.reset(cachedNode);
    return dl;
}
#endif

auto Request::makeByteArray(const QUrl& url, QByteArray postData, Options options) -> std::pair<Ptr, QByteArray*>
{
    auto dl = Ptr(new Request(url, std::move(postData), options));

    auto sink = std::make_unique<ByteArraySink>();
    auto* response = sink->output();
    dl->m_sink = std::move(sink);

    return { dl, response };
}

auto Request::makeByteArray(const QUrl& url, Options options) -> std::pair<Ptr, QByteArray*>
{
    auto dl = Ptr(new Request(url, options));

    auto sink = std::make_unique<ByteArraySink>();
    auto* response = sink->output();
    dl->m_sink = std::move(sink);

    return { dl, response };
}

auto Request::makeFile(const QUrl& url, const QString& path, Options options) -> Ptr
{
    auto dl = Ptr(new Request(url, options, QString("FILE:") + url.toString()));
    dl->m_sink = std::make_unique<FileSink>(path);

    return dl;
}

auto Request::makeCustomRequest(const Spec& spec) -> Ptr
{
    return Ptr(new Request(spec));
}

}  // namespace Net
