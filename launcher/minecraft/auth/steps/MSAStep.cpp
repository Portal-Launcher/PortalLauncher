// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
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

#include "MSAStep.h"

#include <QAbstractOAuth2>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QOAuthHttpServerReplyHandler>
#include <QOAuthOobReplyHandler>

#include "Application.h"
#include "BuildConfig.h"
#include "FileSystem.h"

#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

bool isSchemeHandlerRegistered()
{
#ifdef Q_OS_LINUX
    QProcess process;
    process.start("xdg-mime", { "query", "default", "x-scheme-handler/" + BuildConfig.LAUNCHER_APP_BINARY_NAME });
    process.waitForFinished();
    QString output = process.readAllStandardOutput().trimmed();

    return output.contains(APPLICATION->desktopFileName());

#elif defined(Q_OS_WIN)
    QString regPath = QString("HKEY_CURRENT_USER\\Software\\Classes\\%1").arg(BuildConfig.LAUNCHER_APP_BINARY_NAME);
    QSettings settings(regPath, QSettings::NativeFormat);

    const QString registeredRunCommand = settings.value("shell/open/command/.").toString().replace("\\", "/");
    return registeredRunCommand.contains(QCoreApplication::applicationFilePath());
#endif
    return true;
}

// Logs a token request that failed and gives the one word a server has for refusing it (RFC 6749, section 5.2), or nothing
// for any other fault. The body is only looked at, because Qt reads it after this.
static QString refusalIn(QNetworkReply* reply)
{
    if (reply->error() == QNetworkReply::NoError) {
        return {};
    }
    const QByteArray body = reply->peek(reply->bytesAvailable());
    qWarning() << "OAuth2 request failed:" << body;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status < 400 || status >= 500) {
        return {};
    }
    return QJsonDocument::fromJson(body).object().value(QLatin1String("error")).toString();
}

class CustomOAuthOobReplyHandler : public QOAuthOobReplyHandler {
    Q_OBJECT

   public:
    explicit CustomOAuthOobReplyHandler(QObject* parent = nullptr) : QOAuthOobReplyHandler(parent)
    {
        connect(APPLICATION, &Application::oauthReplyRecieved, this, &QOAuthOobReplyHandler::callbackReceived);
    }
    ~CustomOAuthOobReplyHandler() override
    {
        disconnect(APPLICATION, &Application::oauthReplyRecieved, this, &QOAuthOobReplyHandler::callbackReceived);
    }
    QString callback() const override { return BuildConfig.LAUNCHER_APP_BINARY_NAME + "://oauth/microsoft"; }

   protected:
    void networkReplyFinished(QNetworkReply* reply) override
    {
        refusalIn(reply);

        QOAuthOobReplyHandler::networkReplyFinished(reply);
    }
};

class LoggingOAuthHttpServerReplyHandler final : public QOAuthHttpServerReplyHandler {
    Q_OBJECT

   public:
    explicit LoggingOAuthHttpServerReplyHandler(QObject* parent = nullptr) : QOAuthHttpServerReplyHandler(parent) {}

   signals:
    void refused(const QString& error);

   protected:
    void networkReplyFinished(QNetworkReply* reply) override
    {
        if (const QString error = refusalIn(reply); !error.isEmpty()) {
            emit refused(error);
        }

        QOAuthHttpServerReplyHandler::networkReplyFinished(reply);
    }
};

MSAStep::MSAStep(AccountData* data, bool silent) : AuthStep(data), m_silent(silent)
{
    m_clientId = APPLICATION->getMSAClientID();
    connect(this, &AuthStep::finished, this, [this] { m_answered = true; });
    // Always the localhost redirect. The Microsoft app Portal signs in with
    // accepts that one for any build, but not a portallauncher:// redirect. To
    // use the URL-scheme route again (CustomOAuthOobReplyHandler, when
    // isSchemeHandlerRegistered()), the client ID needs
    // <binary name>://oauth/microsoft registered as a redirect URI.
    {
        auto replyHandler = new LoggingOAuthHttpServerReplyHandler(this);
        connect(replyHandler, &LoggingOAuthHttpServerReplyHandler::refused, this, [this](const QString& error) { m_refusal = error; });
        if (BuildConfig.LOGIN_CALLBACK_URL.isEmpty()) {
            replyHandler->setCallbackText(
                QString(R"XXX(<!DOCTYPE html>
<html><head><meta charset="utf-8"><title>%1</title>
<style>body{margin:0;height:100vh;display:flex;align-items:center;justify-content:center;background:#101014;color:#ececf1;font-family:system-ui,"Segoe UI",sans-serif}
main{text-align:center}h1{font-size:22px;font-weight:600;margin:0 0 8px}p{margin:0;color:#a0a0ab}</style></head>
<body><main><h1>%2</h1><p>%3</p></main></body></html>)XXX")
                    .arg(BuildConfig.LAUNCHER_DISPLAYNAME.toHtmlEscaped(), tr("You're signed in").toHtmlEscaped(),
                         tr("You can close this tab and go back to %1.").arg(BuildConfig.LAUNCHER_DISPLAYNAME).toHtmlEscaped()));
        } else {
            replyHandler->setCallbackText(QString(R"XXX(
    <noscript>
      <meta http-equiv="Refresh" content="0; URL=%1" />
    </noscript>
    Login Successful, redirecting...
    <script>
      window.location.replace("%1");
    </script>
    )XXX")
                                              .arg(BuildConfig.LOGIN_CALLBACK_URL));
        }
        m_oauth2.setReplyHandler(replyHandler);
    }
    m_oauth2.setAuthorizationUrl(QUrl("https://login.microsoftonline.com/consumers/oauth2/v2.0/authorize"));
    m_oauth2.setAccessTokenUrl(QUrl("https://login.microsoftonline.com/consumers/oauth2/v2.0/token"));
    m_oauth2.setScope("XboxLive.SignIn XboxLive.offline_access");
    m_oauth2.setClientIdentifier(m_clientId);
    m_oauth2.setNetworkAccessManager(APPLICATION->network());

    connect(&m_oauth2, &QOAuth2AuthorizationCodeFlow::granted, this, [this] {
        m_data->msaClientID = m_oauth2.clientIdentifier();
        m_data->msaToken.issueInstant = QDateTime::currentDateTimeUtc();
        m_data->msaToken.notAfter = m_oauth2.expirationAt();
        m_data->msaToken.extra = m_oauth2.extraTokens();
        m_data->msaToken.refresh_token = m_oauth2.refreshToken();
        m_data->msaToken.token = m_oauth2.token();
        emit finished(AccountTaskState::STATE_WORKING, tr("Got MSA token"));
    });
    connect(&m_oauth2, &QOAuth2AuthorizationCodeFlow::authorizeWithBrowser, this, &MSAStep::authorizeWithBrowser);
    connect(&m_oauth2, &QOAuth2AuthorizationCodeFlow::requestFailed, this, [this, silent](const QAbstractOAuth2::Error err) {
        auto state = AccountTaskState::STATE_FAILED_HARD;
        if (m_oauth2.status() == QAbstractOAuth::Status::Granted || silent) {
            state = stateOfRefusal(m_refusal);
            if (state == AccountTaskState::STATE_FAILED_SOFT && err == QAbstractOAuth2::Error::NetworkError) {
                state = AccountTaskState::STATE_OFFLINE;
            }
        }
        auto message = tr("Microsoft user authentication failed.");
        if (silent) {
            message = tr("Failed to refresh token.");
        }
        qWarning() << message << m_refusal;
        fail(state, message);
    });
    connect(&m_oauth2, &QOAuth2AuthorizationCodeFlow::error, this,
            [this, silent](const QString& error, const QString& errorDescription, const QUrl& uri) {
                qWarning() << "Failed to login because" << error << errorDescription;
                // Newer versions of Qt come here for a refused token too, before requestFailed.
                if (silent) {
                    fail(stateOfRefusal(error), tr("Failed to refresh token."));
                } else {
                    fail(AccountTaskState::STATE_FAILED_HARD, errorDescription);
                }
            });

    connect(&m_oauth2, &QOAuth2AuthorizationCodeFlow::extraTokensChanged, this,
            [this](const QVariantMap& tokens) { m_data->msaToken.extra = tokens; });

    connect(&m_oauth2, &QOAuth2AuthorizationCodeFlow::clientIdentifierChanged, this,
            [this](const QString& clientIdentifier) { m_data->msaClientID = clientIdentifier; });
}

QString MSAStep::describe()
{
    return tr("Logging in with Microsoft account.");
}

AccountTaskState MSAStep::stateOfRefusal(const QString& error)
{
    const bool over =
        error == QLatin1String("invalid_grant") || error == QLatin1String("interaction_required") || error == QLatin1String("consent_required");
    return over ? AccountTaskState::STATE_FAILED_HARD : AccountTaskState::STATE_FAILED_SOFT;
}

void MSAStep::fail(AccountTaskState state, const QString& message)
{
    if (!m_answered) {
        emit finished(state, message);
    }
}

void MSAStep::perform()
{
    if (m_silent) {
        // First: without a sign-in, which launcher made it does not matter.
        if (m_data->msaToken.refresh_token.isEmpty()) {
            emit finished(AccountTaskState::STATE_FAILED_HARD, tr("There is no sign-in saved for this account. Sign in again to use it."));
            return;
        }
        if (m_data->msaClientID != m_clientId) {
            emit finished(AccountTaskState::STATE_DISABLED, tr("This sign-in was made for another launcher. Sign in again to use it here."));
            return;
        }
        m_oauth2.setRefreshToken(m_data->msaToken.refresh_token);
        // Microsoft's part has no time limit of its own, and Play waits for it.
        QTimer::singleShot(15000, this, [this] {
            if (m_answered)
                return;
            m_oauth2.disconnect(this);
            emit finished(AccountTaskState::STATE_OFFLINE, tr("Microsoft did not answer."));
        });
        m_oauth2.refreshAccessToken();
    } else {
        m_oauth2.setModifyParametersFunction(
            [](QAbstractOAuth::Stage stage, QMultiMap<QString, QVariant>* map) { map->insert("prompt", "select_account"); });

        *m_data = AccountData();
        m_data->msaClientID = m_clientId;
        m_oauth2.grant();
    }
}

#include "MSAStep.moc"
