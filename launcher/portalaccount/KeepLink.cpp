// SPDX-License-Identifier: GPL-3.0-only
#include "KeepLink.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QSemaphore>
#include <QThread>

#include <algorithm>
#include <utility>

#include "Leaving.h"

#ifdef PORTAL_PEER_LINK
#include <rtc/rtc.hpp>
#endif

Q_LOGGING_CATEGORY(keepLog, "portal.keep")

namespace PortalAccount {

void KeepLink::end(const QString& reason)
{
    if (std::exchange(m_ended, true))
        return;
#ifdef PORTAL_PEER_LINK
    m_noteTimer.stop();
    m_patience.stop();
    m_again.stop();
    if (m_up)
        tellMoved(true);
    if (m_channel)
        m_channel->close();
    if (m_peer)
        m_peer->close();
#endif
    emit ended(reason);
}

void KeepLink::hangUp()
{
    end({});
}

#ifndef PORTAL_PEER_LINK

KeepLink* KeepLink::make(Side side, const QList<MeetingPoint>& points, std::unique_ptr<WorldKeep::KeepTalk> talk)
{
    return new KeepLink(side, points, std::move(talk));
}
KeepLink::KeepLink(Side side, const QList<MeetingPoint>& points, std::unique_ptr<WorldKeep::KeepTalk> talk)
    : m_side(side), m_points(points), m_talk(std::move(talk))
{}
KeepLink::~KeepLink() = default;
void KeepLink::start()
{
    end(QStringLiteral("unreachable"));
}
void KeepLink::hear(const QString&) {}
void KeepLink::setPace(qint64) {}

#else

namespace {

// What may wait to be sent: enough to keep a fast line busy, little enough to stop soon.
constexpr size_t kHigh = 2 * 1024 * 1024;
constexpr size_t kLow = 512 * 1024;
// A taker asks for far less than this at once. The list of a save comes unasked for, in one go.
constexpr qsizetype kMostInbox = WorldKeep::kLongestList + 16 * 1024 * 1024;
constexpr int kPatience = 40 * 1000;
// Nothing at all in this time, and no answer to a question: the other PC sleeps or is gone.
constexpr int kSilence = 60 * 1000;

struct Live {
    QMutex lock;
    QList<KeepLink*> links;
};
Live& live()
{
    static Live all;
    return all;
}

// The thread they live on, once there was one.
class KeepThread : public QObject {
   public:
    explicit KeepThread(QObject* parent) : QObject(parent), hand(new QObject) { hand->moveToThread(thread.get()); }
    ~KeepThread() override { stop(); }
    void stop()
    {
        if (!thread.get())
            return;
        const auto done = std::make_shared<QSemaphore>();
        QMetaObject::invokeMethod(
            hand,
            [done] {
                QList<KeepLink*> left;
                {
                    const QMutexLocker locker(&live().lock);
                    left = live().links;
                }
                qDeleteAll(left);
                done->release();
            },
            Qt::QueuedConnection);
        if (!done->tryAcquire(1, 3000))
            qCWarning(keepLog) << "the links did not end in time";
        if (thread.stop())
            delete hand;
        hand = nullptr;
    }
    Leaving::Thread thread{ QStringLiteral("portal-keep"), QThread::LowPriority };
    QObject* hand;
};

QThread* keepThread()
{
    static QPointer<KeepThread> made;
    if (made.isNull()) {
        made = new KeepThread(qApp);
        PeerLink::beforeEnd([] {
            if (made)
                made->stop();
        });
    }
    return made->thread.get();
}

}  // namespace

struct KeepLink::Ear {
    QMutex lock;
    KeepLink* link = nullptr;
    QList<QByteArray> inbox;
    qsizetype size = 0;
    bool posted = false;
    bool nonsense = false;
};

KeepLink* KeepLink::make(Side side, const QList<MeetingPoint>& points, std::unique_ptr<WorldKeep::KeepTalk> talk)
{
    auto* link = new KeepLink(side, points, std::move(talk));
    // None when the program is ending; nothing runs on a link without a thread, and it goes with its owner.
    if (QThread* thread = keepThread())
        link->moveToThread(thread);
    return link;
}

KeepLink::KeepLink(Side side, const QList<MeetingPoint>& points, std::unique_ptr<WorldKeep::KeepTalk> talk)
    : m_side(side), m_points(points), m_talk(std::move(talk)), m_ear(std::make_shared<Ear>()), m_noteTimer(this), m_patience(this), m_again(this)
{
    // A relay costs, and a world is large.
    m_points.removeIf([](const MeetingPoint& point) { return point.relay; });
    m_ear->link = this;
    {
        const QMutexLocker locker(&live().lock);
        live().links.append(this);
    }
    m_noteTimer.setSingleShot(true);
    m_noteTimer.setInterval(120);
    connect(&m_noteTimer, &QTimer::timeout, this, &KeepLink::flushNotes);
    m_patience.setSingleShot(true);
    m_patience.setInterval(kPatience);
    connect(&m_patience, &QTimer::timeout, this, [this] { end(m_up ? QStringLiteral("lost") : QStringLiteral("unreachable")); });
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, &KeepLink::pump);
}

KeepLink::~KeepLink()
{
    {
        const QMutexLocker locker(&live().lock);
        live().links.removeAll(this);
    }
    {
        const QMutexLocker locker(&m_ear->lock);
        m_ear->link = nullptr;
    }
    if (m_channel)
        m_channel->resetCallbacks();
    if (m_peer) {
        m_peer->resetCallbacks();
        m_peer->close();
    }
}

void KeepLink::start()
{
    if (m_peer || m_ended)
        return;
    if (Leaving::begun()) {
        end(QStringLiteral("lost"));
        return;
    }
    rtc::Configuration config;
    for (const MeetingPoint& point : std::as_const(m_points))
        config.iceServers.emplace_back(point.host.toStdString(), point.port);
    try {
        m_peer = std::make_shared<rtc::PeerConnection>(config);
        m_peer->onLocalDescription([this](const rtc::Description& description) {
            const QJsonObject note{ { QStringLiteral("type"), QString::fromStdString(description.typeString()) },
                                    { QStringLiteral("sdp"), QString::fromStdString(std::string(description)) } };
            const QString text = QString::fromUtf8(QJsonDocument(note).toJson(QJsonDocument::Compact));
            QMetaObject::invokeMethod(this, [this, text] { emit say(text); }, Qt::QueuedConnection);
        });
        m_peer->onLocalCandidate([this](const rtc::Candidate& candidate) {
            const QJsonObject one{ { QStringLiteral("at"), QString::fromStdString(candidate.candidate()) },
                                   { QStringLiteral("mid"), QString::fromStdString(candidate.mid()) } };
            QMetaObject::invokeMethod(
                this,
                [this, one] {
                    m_candidates.append(one);
                    if (!m_noteTimer.isActive())
                        m_noteTimer.start();
                },
                Qt::QueuedConnection);
        });
        m_peer->onStateChange([this](rtc::PeerConnection::State state) {
            if (state != rtc::PeerConnection::State::Failed && state != rtc::PeerConnection::State::Closed)
                return;
            // What came before it closed is read first: the last piece and the hanging up come together.
            QMetaObject::invokeMethod(
                this,
                [this] {
                    read();
                    end(m_talk->over() ? QString() : m_up ? QStringLiteral("lost") : QStringLiteral("unreachable"));
                },
                Qt::QueuedConnection);
        });
        m_patience.start();
        if (m_side == Side::Called) {
            m_peer->onDataChannel([this](const std::shared_ptr<rtc::DataChannel>& channel) {
                // Listened to at once: what comes with nobody listening is kept by the library, without end.
                take(channel);
                QMetaObject::invokeMethod(
                    this,
                    [this, channel] {
                        // A launcher opens one, and only this kind.
                        if (m_channel || channel->label() != "world") {
                            channel->close();
                            end(QStringLiteral("nonsense"));
                            return;
                        }
                        m_channel = channel;
                        up();
                    },
                    Qt::QueuedConnection);
            });
            return;
        }
        // The one who gives opens none. One that comes all the same is somebody else's program, and what it sends would be
        // kept by the library unread: it is closed right here, on the library's thread, and the link is over.
        m_peer->onDataChannel([this](const std::shared_ptr<rtc::DataChannel>& channel) {
            channel->onMessage([](const rtc::message_variant&) {});
            channel->close();
            QMetaObject::invokeMethod(
                this,
                [this] {
                    qCWarning(keepLog) << "the giver opened a channel, which no launcher does";
                    end(QStringLiteral("nonsense"));
                },
                Qt::QueuedConnection);
        });
        m_channel = m_peer->createDataChannel("world");
        take(m_channel);
        m_channel->onOpen([this] { QMetaObject::invokeMethod(this, &KeepLink::up, Qt::QueuedConnection); });
    } catch (const std::exception& error) {
        qCWarning(keepLog) << "connection:" << error.what();
        end(QStringLiteral("unreachable"));
    }
}

void KeepLink::take(const std::shared_ptr<rtc::DataChannel>& channel)
{
    channel->setBufferedAmountLowThreshold(kLow);
    channel->onBufferedAmountLow([ear = m_ear] {
        const QMutexLocker locker(&ear->lock);
        if (ear->link)
            QMetaObject::invokeMethod(ear->link, &KeepLink::pump, Qt::QueuedConnection);
    });
    channel->onMessage([ear = m_ear](rtc::message_variant data) {
        const QMutexLocker locker(&ear->lock);
        if (!ear->link || ear->nonsense)
            return;
        const auto* bytes = std::get_if<rtc::binary>(&data);
        if (!bytes || bytes->empty() || static_cast<qsizetype>(bytes->size()) > WorldKeep::kLongestMessage || ear->size > kMostInbox) {
            ear->nonsense = true;
        } else {
            ear->inbox.append(QByteArray(reinterpret_cast<const char*>(bytes->data()), static_cast<qsizetype>(bytes->size())));
            ear->size += static_cast<qsizetype>(bytes->size());
        }
        if (!std::exchange(ear->posted, true))
            QMetaObject::invokeMethod(ear->link, &KeepLink::read, Qt::QueuedConnection);
    });
}

void KeepLink::read()
{
    QList<QByteArray> inbox;
    bool nonsense = false;
    {
        const QMutexLocker locker(&m_ear->lock);
        inbox.swap(m_ear->inbox);
        m_ear->size = 0;
        m_ear->posted = false;
        nonsense = m_ear->nonsense;
    }
    if (m_ended)
        return;
    for (const QByteArray& message : std::as_const(inbox)) {
        if (!m_talk->hear(message)) {
            nonsense = true;
            break;
        }
    }
    if (nonsense) {
        qCWarning(keepLog) << "the other side said something no launcher says";
        end(QStringLiteral("nonsense"));
        return;
    }
    if (m_up && !inbox.isEmpty())
        m_patience.start(kSilence);
    pump();
}

void KeepLink::up()
{
    if (m_up || m_ended)
        return;
    m_up = true;
    m_since.start();
    m_told.start();
    m_patience.start(kSilence);
    emit connected();
    pump();
}

void KeepLink::setPace(qint64 bytes)
{
    m_pace = std::max<qint64>(0, bytes);
    m_allowed = 0;
    m_talk->gently(m_pace > 0);
    if (m_since.isValid())
        m_since.restart();
    pump();
}

void KeepLink::pump()
{
    if (!m_up || m_ended || !m_channel)
        return;
    try {
        if (m_pace > 0) {
            // At most a second's worth is saved up. What went through since the last look is taken off, whichever way
            // it went: a taker holds the giver back by asking later.
            m_allowed = std::min(static_cast<double>(m_pace), m_allowed + static_cast<double>(m_pace) * static_cast<double>(m_since.restart()) / 1000.0);
            m_allowed -= static_cast<double>(m_talk->done() - m_doneBefore);
        }
        m_doneBefore = m_talk->done();
        bool said = false;
        while (m_channel->isOpen() && m_channel->bufferedAmount() < kHigh) {
            if (m_pace > 0 && m_allowed < 0 && !m_talk->over()) {
                m_again.start(static_cast<int>(std::clamp(-m_allowed * 1000.0 / static_cast<double>(m_pace), 20.0, 2000.0)));
                break;
            }
            const QByteArray message = m_talk->next();
            if (message.isEmpty())
                break;
            said = true;
            m_channel->send(reinterpret_cast<const std::byte*>(message.constData()), static_cast<size_t>(message.size()));
            if (m_pace > 0)
                m_allowed -= static_cast<double>(m_talk->done() - m_doneBefore);
            m_doneBefore = m_talk->done();
        }
        if (said)
            m_patience.start(kSilence);
    } catch (const std::exception& error) {
        qCDebug(keepLog) << "send:" << error.what();
        return;
    }
    tellMoved(false);
    // The taker has the last word. It gets a moment to arrive; the giver hangs up when it has heard it.
    if (m_talk->over()) {
        if (m_side == Side::Called)
            end({});
        else
            QTimer::singleShot(500, this, &KeepLink::hangUp);
    }
}

void KeepLink::tellMoved(bool now)
{
    if (!now && m_told.isValid() && m_told.elapsed() < 200)
        return;
    m_told.restart();
    emit moved(m_talk->done(), m_talk->total());
}

void KeepLink::flushNotes()
{
    if (m_candidates.isEmpty() || m_ended)
        return;
    const QStringList notes = candidateNotes(std::exchange(m_candidates, {}));
    for (const QString& note : notes)
        emit say(note);
}

void KeepLink::hear(const QString& text)
{
    if (!m_peer || m_ended)
        return;
    const QJsonObject note = QJsonDocument::fromJson(text.toUtf8()).object();
    try {
        const std::string sdp = note.value(QStringLiteral("sdp")).toString().toStdString();
        if (!sdp.empty()) {
            const QString type = note.value(QStringLiteral("type")).toString();
            if (type != (m_side == Side::Called ? QLatin1String("offer") : QLatin1String("answer")))
                return;
            m_peer->setRemoteDescription(rtc::Description(sdp, type.toStdString()));
        }
        for (const auto& value : note.value(QStringLiteral("candidates")).toArray()) {
            const QJsonObject one = value.toObject();
            m_peer->addRemoteCandidate(
                rtc::Candidate(one.value(QStringLiteral("at")).toString().toStdString(), one.value(QStringLiteral("mid")).toString().toStdString()));
        }
    } catch (const std::exception& error) {
        // One bad note is not the end; the patience timer is.
        qCDebug(keepLog) << "note:" << error.what();
    }
}

#endif

}  // namespace PortalAccount
