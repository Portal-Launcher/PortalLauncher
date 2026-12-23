// SPDX-License-Identifier: GPL-3.0-only
#include "ConnectionBackend.h"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QLocale>
#include <QTimer>

#include <algorithm>
#include <cstdlib>

#include "Application.h"
#include "BuildConfig.h"
#include "ShellWindow.h"
#include "net/Online.h"
#include "net/SpeedLimit.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

// An answer that takes this long is one people feel.
constexpr int SLOW_MS = 2500;

QString speedText(qint64 kib)
{
    const QLocale locale;
    if (kib < 1024)
        return QObject::tr("%1 KB/s").arg(locale.toString(kib));
    return QObject::tr("%1 MB/s").arg(locale.toString(static_cast<double>(kib) / 1024.0, 'f', kib % 1024 == 0 ? 0 : 1));
}

}  // namespace

Connection* Connection::of(Window* window)
{
    if (!window)
        return nullptr;
    if (auto* there = window->findChild<Connection*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new Connection(window);
}

Connection::Connection(QObject* parent) : QObject(parent)
{
    // Asking the system about the network takes a moment the first pictures of the window should not wait for.
    QTimer::singleShot(1500, this, &Connection::attend);
    connect(&m_check, &Net::LineCheck::changed, this, &Connection::checkChanged);
    connect(&m_check, &Net::LineCheck::finished, this, &Connection::conclude);
}

void Connection::attend()
{
    if (m_attending)
        return;
    m_attending = true;
    connect(Net::Online::get(), &Net::Online::changed, this, &Connection::changed);
    connect(Net::Online::get(), &Net::Online::cameBack, this, &Connection::cameBack);
    connect(Net::SpeedLimit::get(), &Net::SpeedLimit::changed, this, &Connection::limitChanged);
    connect(Net::SpeedLimit::get(), &Net::SpeedLimit::wayChanged, this, &Connection::limitChanged);
    emit changed();
    emit limitChanged();
}

bool Connection::offline() const
{
    return m_attending && Net::Online::get()->offline();
}

bool Connection::troubled() const
{
    return m_attending && Net::Online::get()->troubled();
}

bool Connection::signInPage() const
{
    return troubled() && Net::Online::get()->signInPage();
}

QString Connection::limit() const
{
    const qint64 rate = m_attending ? Net::SpeedLimit::get()->inForce() : 0;
    return rate > 0 ? speedText(rate / 1024) : QString();
}

bool Connection::makingWay() const
{
    return m_attending && Net::SpeedLimit::get()->makingWay();
}

bool Connection::fullSpeed() const
{
    return m_attending && Net::SpeedLimit::get()->full();
}

void Connection::setFullSpeed(bool full)
{
    Net::SpeedLimit::get()->setFull(full);
}

QVariantList Connection::speeds() const
{
    QList<qint64> all{ 256, 512, 1024, 2048, 5120, 10240, 25600, 51200 };
    // One set by hand in the settings file is as good as these.
    const qint64 own = APPLICATION->settings()->get("DownloadLimit").toLongLong();
    if (own > 0 && !all.contains(own))
        all.append(own);
    std::sort(all.begin(), all.end());
    QVariantList out{ QVariantMap{ { "value", 0 }, { "label", tr("As fast as possible") } } };
    for (const qint64 kib : std::as_const(all))
        out.append(QVariantMap{ { "value", kib }, { "label", speedText(kib) } });
    return out;
}

void Connection::check()
{
    if (m_check.running())
        return;
    attend();
    m_state = QStringLiteral("running");
    m_verdict.clear();
    m_advice.clear();
    m_check.start();
}

void Connection::stop()
{
    if (!m_check.running())
        return;
    m_state = QStringLiteral("idle");
    m_check.stop();
}

QVariantList Connection::answers() const
{
    using How = Net::LineAnswer::How;
    QVariantList out;
    for (const Net::LineAnswer& answer : m_check.findings().answers) {
        QString how = QStringLiteral("failed");
        QString detail;
        switch (answer.how) {
            case How::Waiting:
                how = QStringLiteral("waiting");
                detail = tr("Asking");
                break;
            case How::Works:
                how = answer.ms >= SLOW_MS ? QStringLiteral("slow") : QStringLiteral("works");
                detail = answer.ms >= SLOW_MS ? tr("Slow, %1 s").arg(QLocale().toString(answer.ms / 1000.0, 'f', 1)) : tr("Works, %1 ms").arg(answer.ms);
                break;
            case How::NoName:
                detail = tr("Its address was not found");
                break;
            case How::Silent:
                detail = tr("No answer");
                break;
            case How::Refused:
                detail = tr("Refused the connection");
                break;
            case How::NotSecure:
                detail = tr("No secure connection");
                break;
            case How::Proxy:
                detail = tr("The proxy did not let it through");
                break;
        }
        out.append(QVariantMap{ { "name", answer.name }, { "how", how }, { "detail", detail } });
    }
    return out;
}

void Connection::say(const char* tone, const QString& verdict, const QString& advice)
{
    m_tone = QLatin1String(tone);
    m_verdict = verdict;
    m_advice = advice;
}

void Connection::conclude()
{
    using Verdict = Net::LineFindings::Verdict;
    const Net::LineFindings& found = m_check.findings();
    m_state = QStringLiteral("done");
    switch (found.verdict()) {
        case Verdict::Fine: {
            const bool slow = std::any_of(found.answers.cbegin(), found.answers.cend(), [](const Net::LineAnswer& answer) { return answer.ms >= SLOW_MS; });
            if (slow)
                say("warning", tr("Everything answers, but slowly"), tr("Downloads will work and take longer. Another download on your network, or weak Wi-Fi, is the usual reason."));
            else
                say("good", tr("Your connection works"), tr("Every service Portal needs answered. If a download failed a moment ago, try it again."));
            break;
        }
        case Verdict::NoNetwork:
            say("danger", tr("This PC is not on a network"), tr("Connect to Wi-Fi or plug in a cable. What is installed still plays."));
            break;
        case Verdict::SignInPage:
            say("warning", tr("This network wants you to sign in first"), tr("Open any website in your browser and sign in there, then check again."));
            break;
        case Verdict::ProxyBroken:
            say("danger", tr("The proxy does not let Portal through"), tr("Check its address and sign-in under Proxy, or choose None there."));
            break;
        case Verdict::ClockWrong:
            say("danger", tr("This PC's clock is wrong"), tr("It is off by %n day(s), and secure connections need the right date. Set the time in your system's settings, then check again.", nullptr,
                                                              static_cast<int>(std::max<qint64>(1, std::llabs(found.clockOff) / 86400))));
            break;
        case Verdict::NotSecure:
            say("danger", tr("Secure connections are refused"), tr("Usually an antivirus that scans HTTPS, or a school or work network that reads along. Turn that scanning off, or try another network."));
            break;
        case Verdict::NoNames:
            say("danger", tr("No server's address can be found"), tr("The DNS server does not answer. Restart your router, or choose another DNS server in your system's network settings."));
            break;
        case Verdict::Nothing:
            say("danger", tr("Nothing answers"), tr("This PC is on a network, but nothing gets through. Restart your router, and see whether a firewall or VPN is holding Portal back."));
            break;
        case Verdict::SomeDown: {
            const QStringList names = found.failing();
            say("warning", tr("%1: no answer", "names of services").arg(QLocale().createSeparatedList(names)), tr("The rest works, so your connection is fine. Try again in a few minutes. If it stays like this, a firewall may be blocking it."));
            break;
        }
    }
    emit checkChanged();
}

void Connection::copy()
{
    QStringList lines{ tr("Portal Launcher %1, connection check, %2").arg(BuildConfig.printableVersionString(), QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat)),
                       m_verdict };
    for (const QVariant& one : answers()) {
        const QVariantMap answer = one.toMap();
        lines.append(QStringLiteral("- %1: %2").arg(answer.value("name").toString(), answer.value("detail").toString()));
    }
    if (m_check.findings().behindProxy)
        lines.append(tr("- Through a proxy"));
    if (QClipboard* clipboard = QGuiApplication::clipboard())
        clipboard->setText(lines.join(QLatin1Char('\n')));
    emit copied();
}

}  // namespace Portal
