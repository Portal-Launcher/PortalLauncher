// SPDX-License-Identifier: GPL-3.0-only
#include "WorldTalk.h"

#include <QRandomGenerator>

#include <algorithm>
#include <utility>

#include "PeerLink.h"

namespace PortalAccount {

namespace {

// An older Portal never answers, and nobody wants to look at a waiting screen for that.
constexpr int kFirstAnswer = 3 * 1000;
// Once it did, the rest is on its way, or the list of a big pack is being made.
constexpr int kNextAnswer = 20 * 1000;

QString newSalt()
{
    quint32 words[4];
    QRandomGenerator::system()->fillRange(words);
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(words), sizeof words).toHex());
}

void sayOn(const QPointer<PeerLink>& link, const QList<QByteArray>& words)
{
    if (!link || words.isEmpty())
        return;
    QMetaObject::invokeMethod(link, [link = link.data(), words] { link->tell(words); }, Qt::QueuedConnection);
}

}  // namespace

HostTalk::HostTalk(PeerLink* link, std::function<bool()> stillIn, QObject* parent, std::shared_ptr<Stay> stay)
    : QObject(parent), m_link(link), m_stillIn(std::move(stillIn)), m_stay(stay ? std::move(stay) : std::make_shared<Stay>())
{
    // One stretch for all of it, from the moment they were let in: neither a download that says "1 percent" for ever nor
    // saying nothing is a way to keep the door open.
    m_since.start();
    m_patience.setSingleShot(true);
    connect(&m_patience, &QTimer::timeout, this, &HostTalk::tookTooLong);
    m_patience.start(static_cast<int>(std::clamp<qint64>(kPatience - m_stay->used, 0, kPatience)));
    connect(link, &PeerLink::told, this, &HostTalk::hear);
}

HostTalk::~HostTalk()
{
    over();
}

void HostTalk::over()
{
    m_patience.stop();
    if (!std::exchange(m_over, true) && !m_arrived)
        m_stay->used += m_since.elapsed();
}

void HostTalk::setWorld(const std::optional<WorldMods>& world, const QString& sharedPackId)
{
    m_known = true;
    m_world = world;
    m_sharedPack = sharedPackId;
    if (std::exchange(m_asked, false))
        answer();
}

void HostTalk::say(const QList<QByteArray>& words)
{
    sayOn(m_link, words);
}

void HostTalk::hear(const QByteArray& words)
{
    const FriendSays said = readFriend(words);
    switch (said.kind) {
        case FriendSays::Kind::Bad:
            emit nonsense();
            break;
        case FriendSays::Kind::Other:
            break;
        case FriendSays::Kind::AskMods:
            if (m_known) {
                answer();
            } else {
                m_asked = true;
                if (m_stillIn() && !std::exchange(m_saidSoon, true))
                    say({ tellModsSoon() });
            }
            break;
        case FriendSays::Kind::Getting:
            setGetting(said.percent);
            break;
    }
}

void HostTalk::answer()
{
    if (!m_stillIn() || m_answers >= kAnswers || m_stay->answers >= kAnswersInAll)
        return;
    ++m_answers;
    ++m_stay->answers;
    QList<QByteArray> words;
    if (m_world) {
        WorldMods world = *m_world;
        // Another one each time, so friends who compare notes cannot tell that two worlds run the same pack.
        world.salt = m_sharedPack.isEmpty() ? QString() : newSalt();
        world.shared = sharedMark(m_sharedPack, world.salt);
        words = tellMods(world);
    }
    const bool told = !words.isEmpty();
    say(told ? words : QList<QByteArray>{ tellNoMods() });
    if (told && !m_arrived && m_getting < 0 && !std::exchange(m_looking, true))
        emit gettingChanged(-1);
}

void HostTalk::setGetting(int percent)
{
    const int now = percent >= 100 ? -1 : percent;
    if (now >= 0 && m_arrived)
        return;
    const bool looked = std::exchange(m_looking, false);
    if (now == m_getting && !looked)
        return;
    m_getting = now;
    emit gettingChanged(now);
}

void HostTalk::arrived()
{
    m_arrived = true;
    *m_stay = {};
    m_patience.stop();
    setGetting(100);
}

GuestTalk::GuestTalk(PeerLink* link, QObject* parent) : QObject(parent), m_link(link)
{
    m_patience.setSingleShot(true);
    connect(&m_patience, &QTimer::timeout, this, [this] { finish({}); });
    connect(link, &PeerLink::told, this, &GuestTalk::hear);
    sayOn(m_link, { askMods() });
    m_patience.start(kFirstAnswer);
}

void GuestTalk::hear(const QByteArray& words)
{
    if (m_done)
        return;
    switch (m_heard.hear(words)) {
        case ModsHeard::State::Waiting:
            m_patience.start(kNextAnswer);
            break;
        case ModsHeard::State::Whole:
            finish(m_heard.world());
            break;
        case ModsHeard::State::None:
        case ModsHeard::State::Bad:
            finish({});
            break;
    }
}

void GuestTalk::finish(const std::optional<WorldMods>& world)
{
    if (std::exchange(m_done, true))
        return;
    m_patience.stop();
    emit heard(world);
}

void GuestTalk::getting(int percent)
{
    const int step = percent >= 100 ? 100 : std::max(0, percent) / 5 * 5;
    // Only forwards, and the end once: a link carries only so many words. The end alone says that nothing had to be
    // fetched, or that the player goes in without it.
    if (step <= m_told)
        return;
    m_told = step;
    sayOn(m_link, { tellGetting(step) });
}

}  // namespace PortalAccount
