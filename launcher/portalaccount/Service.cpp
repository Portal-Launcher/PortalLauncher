// SPDX-License-Identifier: GPL-3.0-only
#include "Service.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QEvent>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSysInfo>
#include <QSet>
#include <QTimer>
#include <QWebSocket>

#include <algorithm>
#include <memory>

#include "Application.h"
#include "BuildConfig.h"
#include "FileSystem.h"
#include "KeeperHost.h"
#include "Later.h"
#include "PlayerSignature.h"
#include "PrivateServers.h"
#include "StatsAgent.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#ifdef LAUNCHER_UI_DRIVER
#include "ui/shell/UiDriver.h"
#endif

Q_LOGGING_CATEGORY(portalLog, "portal.account")

namespace PortalAccount {

namespace {

constexpr int kBeat = 60 * 1000;
// The service closes a line it has not heard from for three and a half minutes; this side gives up sooner.
constexpr qint64 kSilence = 150 * 1000;
constexpr qint64 kAnswerTime = 15 * 1000;
constexpr qint64 kIdleAfter = 10 * 60 * 1000;

QString serviceAddress()
{
    static const QString address = [] {
        const auto onThisPc = [](const QString& where) {
            const QString host = QUrl(where).host();
            return host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1");
        };
        QString given = BuildConfig.PORTAL_API_URL.trimmed();
        // Signing in proves the Minecraft account to whoever asks, so the address is the one this build was made
        // with. PORTAL_API_URL may point somewhere else only on this PC, for trying a service out; a lab build,
        // which is never given to players, takes any address.
        const QString asked = qEnvironmentVariable("PORTAL_API_URL").trimmed();
        if (!asked.isEmpty()) {
#ifdef LAUNCHER_UI_DRIVER
            given = asked;
#else
            if (onThisPc(asked))
                given = asked;
            else
                qCWarning(portalLog) << "PORTAL_API_URL is only used for a service on this PC; the built-in address stays.";
#endif
        }
        while (given.endsWith(QLatin1Char('/')))
            given.chop(1);
        const QUrl url(given);
        // plain http only to this PC, for trying a service out
        const bool local = onThisPc(given);
        if (url.scheme() == QLatin1String("https") || (local && url.scheme() == QLatin1String("http")))
            return given;
        return QString();
    }();
    return address;
}

// A scripted run's Minecraft account is made up and can prove nothing to a service. The local test service signs
// a made-up player in and hands the result over (tools/dev/LAB.md): PORTAL_LAB_ACCOUNT is "<id> <name> <token>".
// Lab builds only, scripted runs only, and only for a service on this PC.
QStringList labAccount()
{
#ifdef LAUNCHER_UI_DRIVER
    if (Portal::UiDriver::requested()) {
        const QString host = QUrl(serviceAddress()).host();
        const QStringList parts = qEnvironmentVariable("PORTAL_LAB_ACCOUNT").split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() == 3 && (host == QLatin1String("127.0.0.1") || host == QLatin1String("localhost")))
            return parts;
    }
#endif
    return {};
}

// Doubles each time up to `most`, with some chance in it, so a service that comes back is not met by everybody at once.
int pauseBefore(int attempt, int first, int most)
{
    const int base = std::min(most, first << std::min(attempt, 8));
    return base / 2 + static_cast<int>(QRandomGenerator::global()->bounded(base));
}

// Whether launcher version `mine` is older than `min`, both like "2.1.0".
bool olderThan(const QString& mine, const QString& min)
{
    const QStringList a = mine.split(QLatin1Char('.'));
    const QStringList b = min.split(QLatin1Char('.'));
    for (int i = 0; i < 3; ++i) {
        const int x = a.value(i).toInt();
        const int y = b.value(i).toInt();
        if (x != y)
            return x < y;
    }
    return false;
}

// The part of a profile Mojang signed: what Portal reads a player's name from.
QJsonObject signedPart(const QJsonObject& profile)
{
    for (const auto& value : profile.value(QStringLiteral("properties")).toArray()) {
        const QJsonObject one = value.toObject();
        if (one.value(QStringLiteral("name")).toString() == QLatin1String("textures"))
            return QJsonObject{ { QStringLiteral("value"), one.value(QStringLiteral("value")) }, { QStringLiteral("signature"), one.value(QStringLiteral("signature")) } };
    }
    return {};
}

QString systemName()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#else
    return QStringLiteral("linux");
#endif
}

// "/v1/friends/0123..." as "/v1/friends/:id".
QString shapeOf(const QString& path)
{
    static const QRegularExpression id(QStringLiteral("/[0-9a-fA-F-]{32,}"));
    QString shape = path;
    return shape.replace(id, QStringLiteral("/:id"));
}

QNetworkRequest requestTo(const QUrl& address)
{
    QNetworkRequest request(address);
    request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent().toUtf8());
    request.setTransferTimeout(30 * 1000);
    // These calls carry a sign-in (Minecraft's or Portal's). A redirect could carry it to another server, and
    // none of the services asked ever sends one; cookies are neither sent nor kept.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    return request;
}

}  // namespace

Service* Service::get()
{
    static Service* instance = new Service(qApp);
    return instance;
}

QString Service::address()
{
    return serviceAddress();
}

bool Service::ownSite(const QUrl& url)
{
    if (!url.isValid())
        return false;
    const auto here = [](const QString& host) { return host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1"); };
    const QString host = url.host().toLower();
    // A service tried out on this PC has its site on this PC too.
    if (here(QUrl(serviceAddress()).host()))
        return here(host) && (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https"));
    if (url.scheme() != QLatin1String("https"))
        return false;
    QString site = BuildConfig.PORTAL_API_AUDIENCE.toLower();
    if (site.startsWith(QLatin1String("api.")))
        site = site.mid(4);
    return !site.isEmpty() && (host == site || host == QLatin1String("www.") + site);
}

bool Service::available()
{
    return canSign() && !serviceAddress().isEmpty();
}

Service::Service(QObject* parent) : Account(parent), m_box(FS::PathCombine(APPLICATION->dataRoot(), "portal-account.json"))
{
    m_chat = new Chat({ [this](const QJsonObject& message, const Callback& then) { ask(this, message, then); }, [] { return QDateTime::currentMSecsSinceEpoch(); } }, this);
    // The messages' file is closed while there is still a program around it.
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { m_chat->open({}); });
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, &Service::signIn);
    m_answerBy.setSingleShot(true);
    connect(&m_answerBy, &QTimer::timeout, this, &Service::lateAnswers);
    m_lineAgain.setSingleShot(true);
    connect(&m_lineAgain, &QTimer::timeout, this, &Service::openLine);
    m_sayLater.setSingleShot(true);
    m_sayLater.setInterval(3000);
    connect(&m_sayLater, &QTimer::timeout, this, [this] { tellState(false); });

    m_beat.setInterval(kBeat);
    connect(&m_beat, &QTimer::timeout, this, [this] {
        if (!m_line)
            return;
        // a laptop that slept leaves a line that looks open and carries nothing
        if (m_lineHeard.elapsed() > kSilence) {
            lineLost();
            return;
        }
        m_line->sendTextMessage(QStringLiteral("ping"));
        // The clock was set, or the PC slept: the times on the list are read again, with the difference there is now.
        if (m_clockThen > 0 && People::clockMoved(m_clockThen, QDateTime::currentMSecsSinceEpoch(), m_clockSince.elapsed()))
            refreshPeople();
        const bool idle = m_playing.isEmpty() && m_touched.elapsed() > kIdleAfter;
        if (idle != m_idle) {
            m_idle = idle;
            sayState();
        }
    });
    m_touched.start();
    // Notes are written a moment after they change; none may be lost to quitting in that moment.
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { m_box.flush(); });

    if (!available())
        return;
    if (const auto shown = APPLICATION->settings()->getSetting("MessagesOnWebsite")) {
        m_chat->setShowsPages(shown->get().toBool());
        connect(shown.get(), &Setting::SettingChanged, this, [this](const Setting&, const QVariant& value) { m_chat->setShowsPages(value.toBool()); });
    }
    // The switch that decides what friends see of the game takes effect at once, not at the next change of state.
    if (const auto shown = APPLICATION->settings()->getSetting("ShowWhatIPlay"))
        connect(shown.get(), &Setting::SettingChanged, this, [this] { sharingChanged(); });
    if (const auto follow = APPLICATION->settings()->getSetting("FriendsFollowServers"))
        connect(follow.get(), &Setting::SettingChanged, this, [this] { sayState(); });
    // one that is made private while the game is on it
    connect(&PrivateServers::Store::get(), &PrivateServers::Store::changed, this, [this] {
        if (!m_servers.isEmpty())
            sayState();
    });
    qApp->installEventFilter(this);
    connect(APPLICATION->accounts(), &AccountList::defaultAccountChanged, this, &Service::follow);
    // Minecraft's own sign-in finished, or failed: the next step may be possible now.
    connect(APPLICATION->accounts(), &AccountList::listActivityChanged, this, [this] {
        if (signedIn())
            return;
        // The look-again that was planned for a Minecraft sign-in that did not move is not needed: it moved.
        if (std::exchange(m_onMinecraft, false)) {
            m_again.stop();
            m_notBefore = 0;
        }
        follow();
    });
    connect(APPLICATION->accounts(), &AccountList::accountLeaving, this, &Service::accountLeft);
    connect(APPLICATION->accounts(), &AccountList::listReadLate, this, &Service::dropStrangers);
    QTimer::singleShot(0, this, [this] {
        dropStrangers();
        // Switched off with an older Portal, which ended only one of the sign-ins.
        if (labAccount().isEmpty() && !APPLICATION->settings()->get("PortalAccountEnabled").toBool()) {
            for (const QString& token : m_box.takeTokens())
                endSession(token);
        }
        follow();
    });
}

bool Service::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type()) {
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::KeyPress:
        case QEvent::Wheel:
        case QEvent::TouchBegin:
            m_touched.restart();
            if (m_idle) {
                m_idle = false;
                sayState();
            }
            break;
        default:
            break;
    }
    return QObject::eventFilter(watched, event);
}

void Service::setState(State state, const QString& problem)
{
    if (state == m_state && problem == m_problem)
        return;
    m_state = state;
    m_problem = problem;
    if (state != State::Failed)
        m_downForAll.clear();
    emit stateChanged();
}

// "Check your connection" is wrong when Portal itself is down for everyone, and sends people looking at their own
// Wi-Fi. The status page on portallauncher.com is asked, the same page a person would open, and it is asked from
// somewhere else than the service: when the page answers and says the service is down, it is down for everyone; when
// the page cannot be reached either, the connection here is the likelier cause, and the words stay as they are.
void Service::askWhoElse()
{
    if (m_state != State::Failed || m_accountStale || m_outdated)
        return;
    // The page keeps its answer for two minutes, so asking it more often learns nothing new.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_askedWhoElse < 110 * 1000)
        return;
    m_askedWhoElse = now;
    QNetworkRequest request = requestTo(QUrl(QStringLiteral("https://portallauncher.com/api/status")));
    request.setTransferTimeout(10 * 1000);
    QNetworkReply* reply = APPLICATION->network()->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const QString down = reply->error() == QNetworkReply::NoError ? downIn(reply->readAll()) : QString();
        if (m_state != State::Failed || down == m_downForAll)
            return;
        m_downForAll = down;
        emit stateChanged();
    });
}

QString Service::downIn(const QByteArray& status)
{
    bool portal = false, minecraft = false;
    for (const QJsonValue& part : QJsonDocument::fromJson(status).object().value(QStringLiteral("parts")).toArray()) {
        const QJsonObject p = part.toObject();
        if (p.value(QStringLiteral("state")).toString() != QLatin1String("down"))
            continue;
        const QString key = p.value(QStringLiteral("key")).toString();
        portal = portal || key == QLatin1String("accounts") || key == QLatin1String("friends");
        minecraft = minecraft || key == QLatin1String("signin");
    }
    return portal ? QStringLiteral("portal") : minecraft ? QStringLiteral("minecraft") : QString();
}

// ---------------------------------------------------------------------------
// Which account

void Service::follow()
{
    if (!available())
        return;
    // A scripted run's made-up player (lab builds only) stands in for somebody who switched the account on.
    const QStringList lab = labAccount();
    if (lab.isEmpty() && !APPLICATION->settings()->get("PortalAccountEnabled").toBool()) {
        forget();
        setState(State::Off);
        return;
    }
    const MinecraftAccountPtr account = APPLICATION->accounts()->defaultAccount();
    const bool usable = account && account->accountType() == AccountType::MSA && account->hasProfile();
    const QString id = !lab.isEmpty() ? lab.at(0) : usable ? account->profileId().remove(QLatin1Char('-')).toLower() : QString();
    if (id != m_id) {
        forget();
        m_id = id;
        if (!id.isEmpty() && id != m_failuresOf) {
            m_failures = 0;
            m_notBefore = 0;
            m_failuresOf = id;
        }
        m_name = !lab.isEmpty() ? lab.at(1) : usable ? account->profileName() : QString();
        m_token = id.isEmpty() ? QString() : !lab.isEmpty() ? lab.at(2) : m_box.token(id);
        setState(id.isEmpty() ? State::NoAccount : State::Connecting);
        if (!id.isEmpty() && QFile::exists(messagesOf(id)))
            m_chat->open(messagesOf(id));
        emit peopleChanged(true);
    }
    if (id.isEmpty()) {
        setState(State::NoAccount);
        return;
    }
    if (signedIn() || m_signingIn || m_again.isActive())
        return;
    if (m_token.isEmpty())
        signIn();
    else
        signedInNow();
}

QString Service::messagesOf(const QString& profileId)
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("messages"), profileId + QStringLiteral(".sqlite"));
}

// A friend who is no friend any more still has a name in the messages that are here.
void Service::nameTalks()
{
    if (!m_chat->isOpen())
        return;
    for (const ChatTalk& talk : m_chat->book().talks())
        m_chat->setName(talk.peer, nameFor(talk.peer));
}

void Service::chatHeard(const QString& kind, const QJsonObject& message)
{
    const bool hello = kind == QLatin1String("hello");
    const QJsonObject chat = message.value(QStringLiteral("chat")).toObject();
    if (!chat.isEmpty() && (hello || kind == QLatin1String("chat.on")) && !m_chat->isOpen())
        m_chat->open(messagesOf(m_id));
    if (hello || kind == QLatin1String("block") || kind == QLatin1String("friend.gone") || kind == QLatin1String("friend"))
        hideBlocked();
    if (hello)
        m_chat->begin(chat);
    else
        m_chat->heard(message);
    if (hello || kind == QLatin1String("chat") || kind == QLatin1String("chat.mine") || kind == QLatin1String("chat.give"))
        nameTalks();
}

void Service::hideBlocked()
{
    QSet<QString> blocked;
    for (const Request& one : m_people.blocked())
        blocked.insert(one.id);
    m_chat->setHidden(blocked);
}

void Service::forget()
{
    ++m_round;
    m_signingIn = false;
    m_again.stop();
    dropLine();
    m_lineAgain.stop();
    m_lineFailures = 0;
    m_pushedOut = 0;
    m_id.clear();
    m_name.clear();
    m_token.clear();
    m_me = {};
    m_people.clear();
    m_chat->open({});
}

void Service::accountLeft(const QString& profileId)
{
    const QString id = QString(profileId).remove(QLatin1Char('-')).toLower();
    if (id.isEmpty())
        return;
    endSession(id == m_id && !m_token.isEmpty() ? m_token : m_box.token(id));
    m_box.forget(id);
    forgetDriveOf(id);
    emit accountDropped(id);
}

void Service::dropStrangers()
{
    // A list that was not read says nothing about who has an account here.
    if (!labAccount().isEmpty() || !APPLICATION->accounts()->wasRead())
        return;
    QSet<QString> here;
    for (int i = 0; i < APPLICATION->accounts()->count(); i++)
        here.insert(APPLICATION->accounts()->at(i)->profileId().remove(QLatin1Char('-')).toLower());
    for (const QString& id : m_box.strangers(here))
        accountLeft(id);
}

void Service::endSession(const QString& token)
{
    if (token.isEmpty() || !available())
        return;
    QNetworkRequest request = requestTo(QUrl(serviceAddress() + QStringLiteral("/me/sessions/current")));
    request.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    QNetworkReply* reply = APPLICATION->network()->sendCustomRequest(request, "DELETE", QByteArray());
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

void Service::setEnabled(bool enabled)
{
    if (APPLICATION->settings()->get("PortalAccountEnabled").toBool() == enabled)
        return;
    if (!enabled) {
        // For every account on this PC, and the service forgets this launcher too, not only the other way round.
        QStringList tokens = m_box.takeTokens();
        if (!m_token.isEmpty() && !tokens.contains(m_token))
            tokens.append(m_token);
        for (const QString& token : std::as_const(tokens))
            endSession(token);
    }
    APPLICATION->settings()->set("PortalAccountEnabled", enabled);
    if (enabled)
        APPLICATION->settings()->set("PortalAccountIntroduced", true);
    follow();
    emit peopleChanged(true);
}

void Service::retry()
{
    m_outdated = false;
    m_failures = 0;
    m_notBefore = 0;
    m_lineFailures = 0;
    m_again.stop();
    if (signedIn())
        openLine();
    else
        follow();
}

// ---------------------------------------------------------------------------
// Signing in

void Service::signIn()
{
    if (m_signingIn || signedIn() || m_id.isEmpty() || m_outdated)
        return;
    // Whatever brought this here early (the account list moving, the account coming back into view), the pause after
    // a failure is kept: only somebody pressing Try again, or Minecraft's own sign-in moving, ends it sooner.
    const qint64 wait = m_notBefore - QDateTime::currentMSecsSinceEpoch();
    if (wait > 1000) {
        if (!m_again.isActive())
            m_again.start(static_cast<int>(std::min<qint64>(wait, 60 * 60 * 1000)));
        return;
    }
    const MinecraftAccountPtr account = APPLICATION->accounts()->defaultAccount();
    if (!account)
        return;
    m_accountStale = false;
    m_onMinecraft = false;
    switch (account->accountState()) {
        case AccountState::Online:
            break;
        case AccountState::Unchecked:
        case AccountState::Working:
            // the launcher renews Minecraft sign-ins by itself and says when one is done; looked at again in case it does not
            setState(State::Connecting);
            m_onMinecraft = true;
            m_again.start(30 * 1000);
            return;
        case AccountState::Offline:
            // Minecraft's own sign-in could not be renewed (no connection, most often). Nothing says when that
            // changes, so it is said as it is and looked at again, more and more slowly.
            fail(tr("Minecraft's sign-in could not be reached, so Portal cannot tell who you are yet. It tries again by itself."));
            m_onMinecraft = true;
            return;
        case AccountState::Errored:
            // Asked too often, or an answer nobody can read. That is no reason to sign in anew.
            fail(tr("Minecraft's sign-in could not be checked just now, so Portal cannot tell who you are yet. It tries again by itself."));
            m_onMinecraft = true;
            return;
        default:
            m_accountStale = true;
            fail(tr("Sign in to your Minecraft account again. Portal uses it to know who you are."), false);
            return;
    }
    m_signingIn = true;
    ++m_round;
    setState(State::Connecting);
    // Minecraft's part comes first: while Mojang cannot vouch for the player, Portal's service is not asked for anything.
    askForCertificate(account->accessToken());
}

void Service::askForCertificate(const QString& minecraftToken)
{
    QNetworkRequest request = requestTo(QUrl(QStringLiteral("https://api.minecraftservices.com/player/certificates")));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Authorization", "Bearer " + minecraftToken.toUtf8());
    QNetworkReply* reply = APPLICATION->network()->post(request, QByteArray("{}"));
    connect(reply, &QNetworkReply::finished, this, [this, reply, round = m_round] {
        reply->deleteLater();
        if (round != m_round)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            qCWarning(portalLog) << "player certificate:" << reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() << reply->error();
            fail(tr("Minecraft's services did not answer. Portal tries again by itself."));
            return;
        }
        askForProfile(QJsonDocument::fromJson(reply->readAll()).object());
    });
}

// The profile, signed by Mojang, is where Portal takes the player's name from.
void Service::askForProfile(const QJsonObject& certificate)
{
    const QUrl address(QStringLiteral("https://sessionserver.mojang.com/session/minecraft/profile/%1?unsigned=false").arg(m_id));
    QNetworkReply* reply = APPLICATION->network()->get(requestTo(address));
    connect(reply, &QNetworkReply::finished, this, [this, reply, round = m_round, certificate] {
        reply->deleteLater();
        if (round != m_round)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            qCWarning(portalLog) << "player profile:" << reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() << reply->error();
            fail(tr("Minecraft's services did not answer. Portal tries again by itself."));
            return;
        }
        askForChallenge(certificate, QJsonDocument::fromJson(reply->readAll()).object());
    });
}

// Only now, with Mojang's answers in hand, is Portal's service asked for something to sign.
void Service::askForChallenge(const QJsonObject& certificate, const QJsonObject& profile)
{
    call(this, "POST", QStringLiteral("/auth/challenge"), {}, [this, round = m_round, certificate, profile](const Reply& reply) {
        if (round != m_round)
            return;
        if (!reply.ok) {
            fail(tr("Portal's account service could not be reached."));
            return;
        }
        // A signature names the service it is for. Nothing is signed for anybody else.
        if (reply.body.value(QStringLiteral("audience")).toString() != BuildConfig.PORTAL_API_AUDIENCE) {
            fail(tr("The account service did not identify itself correctly."), false);
            return;
        }
        finishSignIn(certificate, profile, reply.body.value(QStringLiteral("challenge")).toString());
    });
}

void Service::signedProfile(QObject* ctx, std::function<void(const QJsonObject& profile)> then)
{
    if (!labAccount().isEmpty()) {
        then({});
        return;
    }
    const QUrl address(QStringLiteral("https://sessionserver.mojang.com/session/minecraft/profile/%1?unsigned=false").arg(m_id));
    QNetworkReply* reply = APPLICATION->network()->get(requestTo(address));
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    connect(reply, &QNetworkReply::finished, ctx, [reply, then] {
        then(reply->error() == QNetworkReply::NoError ? signedPart(QJsonDocument::fromJson(reply->readAll()).object()) : QJsonObject());
    });
}

void Service::finishSignIn(const QJsonObject& answer, const QJsonObject& profile, const QString& challenge)
{
    const auto certificate = readCertificate(answer);
    const QJsonObject textures = signedPart(profile);
    QByteArray signature;
    if (certificate)
        signature = sign(certificate->privateKey, signInText(BuildConfig.PORTAL_API_AUDIENCE, challenge, m_id));
    if (signature.isEmpty() || textures.isEmpty()) {
        fail(tr("Portal couldn't read the answer from Minecraft's services."));
        return;
    }
    QJsonObject body{
        { QStringLiteral("id"), m_id },
        { QStringLiteral("device"), QSysInfo::prettyProductName() },
        { QStringLiteral("challenge"), challenge },
        { QStringLiteral("signature"), QString::fromLatin1(signature.toBase64()) },
        { QStringLiteral("certificate"), QJsonObject{ { QStringLiteral("publicKey"), certificate->publicKey },
                                                      { QStringLiteral("expires"), static_cast<double>(certificate->expires) },
                                                      { QStringLiteral("signature"), certificate->signature } } },
        { QStringLiteral("profile"), textures },
    };
    // This PC has signed this account in before. If the account is gone now it was deleted, and is not made again unasked.
    if (m_box.note(m_id, QStringLiteral("known")).toBool())
        body.insert(QStringLiteral("returning"), true);
    call(this, "POST", QStringLiteral("/auth/minecraft"), body, [this, round = m_round, textures](const Reply& reply) {
        if (round != m_round)
            return;
        if (reply.status == 410) {
            m_box.setNote(m_id, QStringLiteral("known"), QJsonValue());
            m_box.setNote(m_id, QStringLiteral("door"), QJsonValue());
            m_signingIn = false;
            emit accountGone();
            setEnabled(false);
            return;
        }
        const QString token = reply.body.value(QStringLiteral("token")).toString();
        if (!reply.ok || token.isEmpty()) {
            qCWarning(portalLog) << "sign-in:" << reply.status << reply.error;
            fail(reply.message.isEmpty() ? tr("Portal's account service could not be reached.") : reply.message, reply.status != 403);
            return;
        }
        m_token = token;
        // New on this PC: whoever is on the list was not added here, so nobody comes into a world unasked yet (see WorldDoor).
        if (!m_box.note(m_id, QStringLiteral("known")).toBool())
            m_box.setNote(m_id, QStringLiteral("door"), QJsonObject());
        m_box.setNote(m_id, QStringLiteral("known"), true);
        m_box.setToken(m_id, token);
        const QString name = reply.body.value(QStringLiteral("account")).toObject().value(QStringLiteral("name")).toString();
        if (!name.isEmpty())
            m_name = name;
        signedInNow(textures);
        if (reply.body.value(QStringLiteral("isNew")).toBool())
            emit welcomed();
    });
}

void Service::signedInNow(const QJsonObject& signedProfile)
{
    m_signingIn = false;
    if (m_outdated)
        return;
    // The failures so far are forgotten only when the service has honoured this sign-in on a call (see answered):
    // a service that hands out a sign-in and then refuses it must be asked more and more slowly, not at full pace.
    m_again.stop();
    setState(State::SignedIn);
    // Who this is and what they chose comes with the line's first word; only when it does not is it asked for.
    openLine();
    checkIn(signedProfile);
}

void Service::fail(const QString& problem, bool again)
{
    m_signingIn = false;
    setState(State::Failed, problem);
    // Asked again on every failure (at most every two minutes), since a service can go down while this PC keeps
    // failing for the same reason; once whatever failed has said whether the account ran out.
    QTimer::singleShot(0, this, &Service::askWhoElse);
    if (again) {
        const int pause = held(pauseBefore(m_failures++, 30 * 1000, 30 * 60 * 1000));
        m_failuresOf = m_id;
        m_notBefore = QDateTime::currentMSecsSinceEpoch() + pause;
        m_again.start(pause);
    }
}

// The service said "slower" a moment ago: nothing is tried again before the time it named.
int Service::held(int pause) const
{
    const qint64 hold = m_slowUntil - QDateTime::currentMSecsSinceEpoch();
    return hold > pause ? static_cast<int>(std::min<qint64>(hold, 60 * 60 * 1000)) : pause;
}

// The service works with newer launchers only. Asking it again and again helps nobody: say so, and stop.
void Service::tooOld()
{
    if (m_outdated)
        return;
    m_outdated = true;
    ++m_round;
    m_signingIn = false;
    m_again.stop();
    m_lineAgain.stop();
    dropLine();
    setState(State::Failed, tr("This version of Portal is too old for Portal accounts. Update Portal, and your friends, worlds and sync are back."));
}

QString Service::nameFor(const QString& id) const
{
    const QString name = m_people.nameOf(id);
    return name.isEmpty() ? m_box.note(m_id, QStringLiteral("names")).toObject().value(id).toString() : name;
}

void Service::rememberNames(const QJsonObject& byId)
{
    if (m_id.isEmpty() || byId.isEmpty())
        return;
    QJsonObject names = m_box.note(m_id, QStringLiteral("names")).toObject();
    // Minecraft's own list holds a few hundred people at most; a list that grew past that starts over.
    if (names.size() + byId.size() > 600)
        names = {};
    for (auto it = byId.constBegin(); it != byId.constEnd(); ++it)
        names.insert(it.key(), it.value().toString().left(32));
    m_box.setNote(m_id, QStringLiteral("names"), names);
}

// Once a day, so the daily totals know how many people use which version. No names are kept with it.
// The profile Mojang signed goes along: it is how a changed Minecraft name reaches Portal on a day nobody signs in anew.
void Service::checkIn(const QJsonObject& known)
{
    const QString today = QDateTime::currentDateTimeUtc().date().toString(Qt::ISODate);
    if (m_box.note(m_id, QStringLiteral("checkedIn")).toString() == today)
        return;
    // (a made-up player has no profile at Mojang to ask for)
    if (!known.isEmpty() || !labAccount().isEmpty()) {
        sendCheckIn(known, today);
        return;
    }
    signedProfile(this, [this, round = m_round, today](const QJsonObject& profile) {
        // Without it the day is still counted; the name waits for tomorrow.
        if (round == m_round && signedIn())
            sendCheckIn(profile, today);
    });
}

// Nobody waits for it: it goes with the next round of what can wait, which a new day's check-in sends soon.
void Service::sendCheckIn(const QJsonObject& signedProfile, const QString& today)
{
    QJsonObject body{ { QStringLiteral("os"), systemName() }, { QStringLiteral("version"), BuildConfig.versionString() } };
    if (!signedProfile.isEmpty())
        body.insert(QStringLiteral("profile"), signedProfile);
    m_box.setNote(m_id, QStringLiteral("checkedIn"), today);
    m_box.setNote(m_id, QStringLiteral("later:checkIn"), body);
    Later::get()->nudge();
}

void Service::addLaterSections(Later* later)
{
    Later::Section checkIn;
    checkIn.name = QStringLiteral("checkIn");
    checkIn.take = [this](const QString& account) { return m_box.note(account, QStringLiteral("later:checkIn")); };
    checkIn.soon = [this](const QString& account) { return m_box.note(account, QStringLiteral("later:checkIn")).isObject(); };
    checkIn.done = [this](const QString& account, const QJsonValue&, const QJsonValue& answer) {
        const QJsonObject said = answer.toObject();
        // The service could not count it now: it waits for the next round. Anything else is the day counted, or refused for good.
        if (Later::notNow(said.value(QStringLiteral("error")).toString()))
            return;
        m_box.setNote(account, QStringLiteral("later:checkIn"), QJsonValue());
        if (account != m_id)
            return;
        const QString name = said.value(QStringLiteral("name")).toString();
        if (!name.isEmpty() && name != m_name) {
            m_name = name;
            emit meChanged();
        }
        if (said.value(QStringLiteral("old")).toBool())
            tooOld();
    };
    later->add(checkIn);
}

void Service::settle(bool known, const QJsonObject& revs)
{
    m_settledRound = m_round;
    m_revsKnown = known;
    m_revs = revs;
    emit settledChanged();
}

void Service::refreshMe(const Callback& then)
{
    if (!available() || m_outdated)
        return;
    if (m_meRound == m_round) {
        m_meAgain = true;
        if (then)
            m_meThen.append(then);
        return;
    }
    m_meRound = m_round;
    m_meAgain = false;
    m_meThen.clear();
    call(this, "GET", QStringLiteral("/me"), {}, [this, round = m_round, then](const Reply& reply) {
        if (round == m_round)
            m_meRound = -1;
        if (round == m_round && reply.ok) {
            m_me = reply.body;
            const QString name = m_me.value(QStringLiteral("name")).toString();
            if (!name.isEmpty())
                m_name = name;
            emit meChanged();
        }
        if (then)
            then(reply);
        if (round == m_round && std::exchange(m_meAgain, false)) {
            const QList<Callback> waiting = std::exchange(m_meThen, {});
            refreshMe([waiting](const Reply& fresh) {
                for (const Callback& one : waiting)
                    one(fresh);
            });
        }
    });
}

namespace {

// An answer for somebody who may be gone by the time it comes: a window can close while the launcher lives on
// behind a game.
Service::Callback whileThere(QObject* ctx, const Service::Callback& then)
{
    if (!then)
        return {};
    return [guard = QPointer<QObject>(ctx), then](const Reply& reply) {
        if (guard)
            then(reply);
    };
}

}  // namespace

QJsonObject Service::prefChange(const QString& key, const QJsonValue& value, const QJsonObject& prefs)
{
    QJsonObject body{ { key, value } };
    // The player's year and helping make Portal better go their own ways: the service takes `stats` alone, as launchers
    // from before the second switch send it, to mean both. Null leaves the other as it stands there; what is remembered
    // of it here may have been changed since, on another PC or on the website.
    if (key == QLatin1String("stats") && prefs.contains(QStringLiteral("help")))
        body.insert(QStringLiteral("help"), QJsonValue(QJsonValue::Null));
    return body;
}

void Service::setPref(QObject* ctx, const QString& key, const QJsonValue& value, const Callback& answer)
{
    setPrefs(ctx, prefChange(key, value, m_me.value(QStringLiteral("prefs")).toObject()), answer);
}

void Service::setPrefs(QObject* ctx, const QJsonObject& body, const Callback& answer)
{
    const Callback then = whileThere(ctx, answer);
    call(this, "PATCH", QStringLiteral("/me"), body, [this, then, who = m_id](const Reply& reply) {
        // What it answers holds at once, so a switch does not go back and forth while /me is asked again.
        const QJsonValue prefs = reply.body.value(QStringLiteral("prefs"));
        if (reply.ok && prefs.isObject() && who == m_id && !m_me.isEmpty())
            m_me.insert(QStringLiteral("prefs"), prefs);
        // Also after a refusal, so a switch goes back to what is true.
        refreshMe();
        if (then)
            then(reply);
    });
}

void Service::signOutOthers(QObject* ctx, const Callback& answer)
{
    const Callback then = whileThere(ctx, answer);
    call(this, "GET", QStringLiteral("/me/sessions"), {}, [this, then](const Reply& reply) {
        const QString mine = m_me.value(QStringLiteral("session")).toString();
        QStringList others;
        for (const auto& value : reply.body.value(QStringLiteral("sessions")).toArray()) {
            const QString id = value.toObject().value(QStringLiteral("id")).toString();
            // The service says which one this is; what the launcher remembers may be missing after a start without a connection.
            if (!id.isEmpty() && id != mine && !value.toObject().value(QStringLiteral("current")).toBool())
                others.append(id);
        }
        if (!reply.ok || others.isEmpty()) {
            if (then)
                then(reply);
            return;
        }
        auto left = std::make_shared<qsizetype>(others.size());
        auto worst = std::make_shared<Reply>(reply);
        for (const QString& id : std::as_const(others)) {
            call(this, "DELETE", QStringLiteral("/me/sessions/") + id, {}, [left, worst, then](const Reply& one) {
                if (!one.ok)
                    *worst = one;
                if (--*left == 0 && then)
                    then(*worst);
            });
        }
    });
}

// ---------------------------------------------------------------------------
// Calls

void Service::call(QObject* ctx, const QByteArray& verb, const QString& path, const QJsonObject& body, const Callback& then)
{
    if (body.isEmpty() && (verb == "GET" || verb == "DELETE"))
        send(ctx, verb, path, {}, {}, then);
    else
        send(ctx, verb, path, "application/json", QJsonDocument(body).toJson(QJsonDocument::Compact), then);
}

void Service::send(QObject* ctx, const QByteArray& verb, const QString& path, const QByteArray& type, const QByteArray& body, const Callback& then)
{
    if (!available() || m_outdated) {
        // Not made, and said so: whoever asked is waiting for an answer to end a spinner or put a switch back.
        const Waiting asked{ ctx, ctx != nullptr, then, 0 };
        const QString why = m_outdated ? tr("Update Portal to use your Portal account.") : tr("This copy of Portal has no account service.");
        QTimer::singleShot(0, this, [asked, why, outdated = m_outdated] { asked.answer({ false, 0, outdated ? QStringLiteral("outdated") : QStringLiteral("unavailable"), why, {} }); });
        return;
    }
    QNetworkRequest request = requestTo(QUrl(serviceAddress() + path));
    if (!type.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, type);
    if (!m_token.isEmpty())
        request.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    QNetworkReply* reply = APPLICATION->network()->sendCustomRequest(request, verb, body);
    const Waiting asked{ ctx, ctx != nullptr, then, 0 };
    connect(reply, &QNetworkReply::finished, this, [this, reply, asked, token = m_token] { answered(reply, asked, token); });
}

void Service::fetch(QObject* ctx, const QString& path, const std::function<void(const Reply& reply, const QByteArray& bytes)>& then)
{
    const Waiting asked{ ctx, ctx != nullptr, [then](const Reply& reply) { then(reply, {}); }, 0 };
    if (!available() || m_outdated || m_token.isEmpty()) {
        QTimer::singleShot(0, this, [asked] { asked.answer({ false, 0, QStringLiteral("unavailable"), tr("Portal's account service could not be reached."), {} }); });
        return;
    }
    QNetworkRequest request = requestTo(QUrl(serviceAddress() + path));
    request.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    QNetworkReply* reply = APPLICATION->network()->sendCustomRequest(request, "GET", QByteArray());
    connect(reply, &QNetworkReply::finished, this, [this, reply, asked, then, token = m_token] {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
            answered(reply, asked, token);
            return;
        }
        reply->deleteLater();
        Reply good;
        good.ok = true;
        good.status = status;
        if (!asked.hasCtx || !asked.ctx.isNull())
            then(good, reply->readAll());
    });
}

void Service::answered(QNetworkReply* reply, const Waiting& asked, const QString& token)
{
    reply->deleteLater();
    Reply out;
    out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QJsonDocument parsed = QJsonDocument::fromJson(raw);
    out.body = parsed.object();
    // a config file comes back as itself
    if (parsed.isNull() && !raw.isEmpty())
        out.body.insert(QStringLiteral("raw"), QString::fromLatin1(raw.toBase64()));
    out.ok = reply->error() == QNetworkReply::NoError && out.status >= 200 && out.status < 300;
    if (!out.ok) {
        out.error = out.body.value(QStringLiteral("error")).toString();
        out.message = out.body.value(QStringLiteral("message")).toString();
        if (out.message.isEmpty())
            out.message = tr("Portal's account service could not be reached.");
        // ids of people are part of some paths; the log gets the shape of the call, not who it was about
        qCDebug(portalLog) << shapeOf(reply->url().path()) << out.status << out.error;
    }
    // "Later": the service holds what can wait until the time it names. Only that waits; nothing else slows down.
    if (out.status == 503)
        out.retryAfter = std::clamp(reply->rawHeader("Retry-After").toInt(), 0, 24 * 3600);
    // "Slower": the service names how long. Whatever is tried again waits at least that long.
    if (out.status == 429) {
        int wait = out.body.value(QStringLiteral("retryAfter")).toInt();
        if (wait <= 0)
            wait = reply->rawHeader("Retry-After").toInt();
        out.retryAfter = std::clamp(wait, 1, 24 * 3600);
        // Only a sign-in that was turned away, or the service's own per-minute limit for this PC, holds back signing in
        // and the live line. A limit on one kind of thing (friend requests a day, name look-ups) is for that thing:
        // it never keeps somebody offline.
        const bool signingIn = reply->url().path().contains(QLatin1String("/auth/"));
        if (signingIn || out.retryAfter <= 60)
            m_slowUntil = std::max(m_slowUntil, QDateTime::currentMSecsSinceEpoch() + std::min(out.retryAfter, 3600) * 1000LL);
    }
    const bool current = !token.isEmpty() && token == m_token;
    if (out.ok && current) {
        m_failures = 0;
        m_notBefore = 0;
    }
    // The account is suspended. Said as it is, once: coming back again and again changes nothing.
    if (out.status == 403 && out.error == QLatin1String("suspended") && current && m_state == State::SignedIn) {
        ++m_round;
        m_me = {};
        dropLine();
        m_lineAgain.stop();
        m_again.stop();
        fail(out.message, false);
    }
    // Signed out from another device, or run out: prove it again, if the refused sign-in is still the one in use.
    if (out.status == 401 && current) {
        m_box.setToken(m_id, {});
        m_token.clear();
        m_me = {};
        ++m_round;
        dropLine();
        setState(State::Connecting);
        const int pause = held(pauseBefore(m_failures++, 2 * 1000, 10 * 60 * 1000));
        m_failuresOf = m_id;
        m_notBefore = QDateTime::currentMSecsSinceEpoch() + pause;
        m_again.start(pause);
    }
    asked.answer(out);
}

// ---------------------------------------------------------------------------
// The live line

void Service::openLine()
{
    if (m_line || !signedIn())
        return;
    // What this launcher knows about is part of the address, so saying it costs no message. Before there is anything
    // to show messages in, they wait on Portal, and nobody is told they arrived.
    const bool chats = ChatBook::possible() && (APPLICATION->wantsShell() || APPLICATION->classicBackend());
    QUrl address(serviceAddress() + QStringLiteral("/live") + (chats ? QStringLiteral("?chat=1") : QString()));
    address.setScheme(address.scheme() == QLatin1String("https") ? QStringLiteral("wss") : QStringLiteral("ws"));
    QNetworkRequest request(address);
    request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent().toUtf8());
    request.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());

    m_line = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);
    connect(m_line, &QWebSocket::textMessageReceived, this, &Service::lineMessage);
    connect(m_line, &QWebSocket::disconnected, this, &Service::lineLost);
    connect(m_line, &QWebSocket::errorOccurred, this, &Service::lineLost);
    m_lineHeard.start();
    m_beat.start();
    m_line->open(request);
}

void Service::lineLost()
{
    if (!m_line)
        return;
    // 4003: this sign-in was ended elsewhere. The next call finds out and proves who it is again.
    const int code = static_cast<int>(m_line->closeCode());
    const bool signedOut = code == 4003;
    // 1007 to 1009: the service hung up over something this launcher sent. Coming straight back only repeats it.
    const bool ownFault = code >= 1007 && code <= 1009;
    // A line that worked and was closed is most often the service being updated, for everybody at the
    // same moment: the way back is spread over a quarter of a minute so they do not all return at once.
    const bool wasUp = m_lineReady;
    // 4000: the account has more PCs on the line than it may, and this was the oldest.
    const bool pushedOut = code == 4000;
    if (!pushedOut || (m_lineSince.isValid() && m_lineSince.elapsed() > 10 * 60 * 1000))
        m_pushedOut = 0;
    dropLine();
    if (!signedIn())
        return;
    const int pause = pauseBefore(m_lineFailures++, 2 * 1000, 5 * 60 * 1000);
    if (ownFault)
        m_lineAgain.start(held(std::max(pause, 5 * 60 * 1000)));
    else if (pushedOut)
        m_lineAgain.start(held(pauseBefore(m_pushedOut++, 30 * 1000, 30 * 60 * 1000)));
    else
        m_lineAgain.start(held(wasUp ? 2 * 1000 + static_cast<int>(QRandomGenerator::global()->bounded(13 * 1000)) : pause));
    // A line that never opens may mean the same; a plain call tells.
    if (signedOut || m_lineFailures % 3 == 0 || m_me.isEmpty())
        refreshMe();
    // Without the line nobody says whether the kept documents moved: they are read to find out.
    if (!settled())
        settle(false, {});
    if (!wasUp)
        emit lineFailed();
}

void Service::flushLine()
{
    if (m_line)
        m_line->flush();
}

void Service::windowChanged()
{
    if (!m_line)
        return;
    dropLine();
    openLine();
}

void Service::dropLine()
{
    m_beat.stop();
    m_answerBy.stop();
    if (m_line) {
        m_line->disconnect(this);
        m_line->abort();
        m_line->deleteLater();
        m_line = nullptr;
    }
    m_said = {};
    const bool was = std::exchange(m_lineReady, false);
    const auto waiting = std::exchange(m_waiting, {});
    for (const Waiting& one : waiting)
        one.answer({ false, 0, QStringLiteral("offline"), tr("The connection to Portal was lost."), {} });
    if (!was)
        return;
    m_people.lineLost();
    m_chat->lost();
    emit lineChanged();
    emit peopleChanged(false);
}

// Answers that never came. Each has fifteen seconds from when it was asked, whatever else the line carries.
void Service::lateAnswers()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    qint64 next = -1;
    const QStringList refs = m_waiting.keys();
    for (const QString& ref : refs) {
        const qint64 due = m_waiting.value(ref).asked + kAnswerTime;
        if (due <= now)
            m_waiting.take(ref).answer({ false, 0, QStringLiteral("timeout"), tr("Portal did not answer in time."), {} });
        else if (next < 0 || due < next)
            next = due;
    }
    // An answer may have asked something new; whatever still waits gets its own turn.
    if (!m_waiting.isEmpty())
        m_answerBy.start(next < 0 ? static_cast<int>(kAnswerTime) : static_cast<int>(std::clamp<qint64>(next - now + 50, 50, kAnswerTime + 50)));
}

void Service::lineMessage(const QString& text)
{
    m_lineHeard.restart();
    if (text == QLatin1String("pong"))
        return;
    const QJsonObject message = QJsonDocument::fromJson(text.toUtf8()).object();
    const QString kind = message.value(QStringLiteral("t")).toString();
    if (kind == QLatin1String("ok") || kind == QLatin1String("error")) {
        const bool ok = kind == QLatin1String("ok");
        Reply answer{ ok, ok ? 200 : 400, message.value(QStringLiteral("code")).toString(), message.value(QStringLiteral("message")).toString(), message };
        answer.retryAfter = std::clamp(message.value(QStringLiteral("retryAfter")).toInt(), 0, 3600);
        m_waiting.take(message.value(QStringLiteral("ref")).toString()).answer(answer);
        return;
    }
    if (kind == QLatin1String("hello"))
        compareClocks(message);
    const People::Change change = m_people.apply(message);
    // the admin's switch for the stats agent, sent to every open line the moment it is flipped
    if (kind == QLatin1String("statsAgent"))
        StatsAgent::hear(*this, message);
    // Play statistics or helping make Portal better was switched, here or elsewhere. It is asked for rather than taken
    // from the message, so that of two changes in a row the last one holds.
    if (kind == QLatin1String("prefs"))
        refreshMe();
    if (kind == QLatin1String("hello")) {
        const QString min = message.value(QStringLiteral("min")).toString();
        if (!min.isEmpty() && olderThan(BuildConfig.versionString(), min)) {
            tooOld();
            return;
        }
        moreRequests(message.value(QStringLiteral("incomingNext")));
        // whether the stats agent goes into the next launch: kept for this account, read when a game starts
        StatsAgent::hear(*this, message);
        m_keepsWorlds = message.value(QStringLiteral("keeps")).toBool();
        m_looksAfterPacks = message.value(QStringLiteral("packs")).toBool();
        m_tellsRooms = message.value(QStringLiteral("rooms")).toBool();
        if (const bool social = message.value(QStringLiteral("social")).toBool(); social != this->social()) {
            m_box.setNote(m_id, QStringLiteral("social"), social ? QJsonValue(true) : QJsonValue());
            emit socialChanged();
        }
        m_lineReady = true;
        m_lineFailures = 0;
        m_lineSince.start();
        sayState(true);
        emit lineChanged();
        const QJsonObject me = message.value(QStringLiteral("me")).toObject();
        if (!me.isEmpty()) {
            m_me = me;
            const QString name = me.value(QStringLiteral("name")).toString();
            if (!name.isEmpty())
                m_name = name;
            emit meChanged();
        } else if (m_me.isEmpty()) {
            // A service that does not send it with the line is asked.
            refreshMe();
        }
        settle(message.contains(QStringLiteral("revs")), message.value(QStringLiteral("revs")).toObject());
    }
    if (change != People::Change::None)
        emit peopleChanged(change == People::Change::List);
    chatHeard(kind, message);
    emit heard(message);
}

bool Service::social() const
{
    return m_box.note(m_id, QStringLiteral("social")).toBool();
}

void Service::ask(QObject* ctx, QJsonObject message, const Callback& then)
{
    if (!m_lineReady) {
        if (then)
            then({ false, 0, QStringLiteral("offline"), tr("Portal is not connected right now."), {} });
        return;
    }
    const QString ref = QString::number(++m_ref);
    message.insert(QStringLiteral("ref"), ref);
    m_waiting.insert(ref, { ctx, ctx != nullptr, then, QDateTime::currentMSecsSinceEpoch() });
    if (!m_answerBy.isActive())
        m_answerBy.start(static_cast<int>(kAnswerTime) + 50);
    m_line->sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
}

void Service::compareClocks(const QJsonObject& said)
{
    const qint64 theirs = static_cast<qint64>(said.value(QStringLiteral("now")).toDouble());
    const qint64 here = QDateTime::currentMSecsSinceEpoch();
    m_people.setAhead(People::aheadOf(theirs, here));
    m_clockThen = theirs > 0 ? here : 0;
    m_clockSince.start();
}

void Service::refreshPeople()
{
    call(this, "GET", QStringLiteral("/friends"), {}, [this, round = m_round](const Reply& reply) {
        if (round != m_round || !reply.ok)
            return;
        compareClocks(reply.body);
        m_people.reset(reply.body);
        if (!m_lineReady)
            m_people.lineLost();
        hideBlocked();
        emit peopleChanged(true);
        moreRequests(reply.body.value(QStringLiteral("incomingNext")));
    });
}

// Somebody with more than two hundred requests waiting: the rest comes a page at a time.
void Service::moreRequests(const QJsonValue& before, int page)
{
    const QString from = before.isString() ? before.toString() : before.isDouble() ? QString::number(before.toDouble(), 'f', 0) : QString();
    if (from.isEmpty() || page >= 10)
        return;
    const QString path = QStringLiteral("/friends/requests?before=") + QString::fromLatin1(QUrl::toPercentEncoding(from));
    call(this, "GET", path, {}, [this, round = m_round, page](const Reply& reply) {
        if (round != m_round || !reply.ok)
            return;
        if (m_people.more(reply.body.value(QStringLiteral("incoming")).toArray()))
            emit peopleChanged(true);
        moreRequests(reply.body.value(QStringLiteral("next")), page + 1);
    });
}

void Service::inviteAnswered(const QString& inviteId, const Reply& reply)
{
    // Nothing was decided: the invite still stands at the service. After any other answer it is used up or gone.
    if (reply.error == QLatin1String("offline") || reply.error == QLatin1String("timeout") || reply.error == QLatin1String("slow_down"))
        return;
    if (m_people.apply({ { QStringLiteral("t"), QStringLiteral("invite.done") }, { QStringLiteral("id"), inviteId } }) != People::Change::None)
        emit peopleChanged(true);
}

// ---------------------------------------------------------------------------
// What the person is doing

void Service::startedPlaying(const QString& instanceId, const Game& game)
{
    m_playing.removeIf([&](const std::pair<QString, Game>& one) { return one.first == instanceId; });
    m_playing.append({ instanceId, game });
    sayState();
}

void Service::onServer(const QString& instanceId, const QString& address)
{
    if (m_servers.value(instanceId) == address)
        return;
    if (address.isEmpty())
        m_servers.remove(instanceId);
    else
        m_servers.insert(instanceId, address);
    sayState();
}

void Service::stoppedPlaying(const QString& instanceId)
{
    m_servers.remove(instanceId);
    if (m_playing.removeIf([&](const std::pair<QString, Game>& one) { return one.first == instanceId; }) == 0)
        return;
    // Coming back from a game is being here.
    m_touched.restart();
    m_idle = false;
    sayState();
}

void Service::sayState(bool always)
{
    emit shownChanged();
    if (!always) {
        m_sayLater.start();
        return;
    }
    m_sayLater.stop();
    tellState(true);
}

void Service::tellState(bool always)
{
    if (!m_lineReady)
        return;
    // Heard after what is said below: the service opens a world only for somebody it knows is playing.
    if (std::exchange(m_sharingMoved, false))
        QTimer::singleShot(0, this, &Service::sharingSaid);
    // The switch that already decides what friends see of the game.
    const bool share = APPLICATION->settings()->get("ShowWhatIPlay").toBool();
    QJsonObject message{ { QStringLiteral("t"), QStringLiteral("state") } };
    if (share && playing().valid()) {
        message.insert(QStringLiteral("state"), QStringLiteral("playing"));
        Game game = playing();
        // Asked again at the moment it goes out: a server made private since stays here.
        const QString server = m_servers.value(playingInstance());
        if (!server.isEmpty() && APPLICATION->settings()->get("FriendsFollowServers").toBool() && !PrivateServers::Store::get().hidesHost(server))
            game.server = server;
        message.insert(QStringLiteral("game"), game.json());
    } else {
        message.insert(QStringLiteral("state"), m_idle ? QStringLiteral("idle") : QStringLiteral("open"));
    }
    if (!always && message == m_said)
        return;
    m_said = message;
    ask(this, message, [this](const Reply& reply) {
        // Too many changes in a minute: friends did not hear this one. Say where things stand once the service listens again.
        if (reply.error != QLatin1String("slow_down"))
            return;
        m_said = {};
        QTimer::singleShot(std::max(reply.retryAfter, 5) * 1000, this, [this] { sayState(); });
    });
}

}  // namespace PortalAccount
