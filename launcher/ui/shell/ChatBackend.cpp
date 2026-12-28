// SPDX-License-Identifier: GPL-3.0-only
#include "ChatBackend.h"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

#include "Application.h"
#include "FriendsBackend.h"
#include "NoticesBackend.h"
#include "PeopleBackend.h"
#include "SecretScan.h"
#include "ShellApp.h"
#include "ShellWindow.h"
#include "portalaccount/Chat.h"
#include "portalaccount/Service.h"
#include "portalsocial/SocialLink.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

namespace Portal {

using PortalAccount::ChatNote;
using PortalAccount::ChatTalk;
using PortalAccount::Reply;
using PortalAccount::Service;

namespace {

constexpr int kPage = 60;
// The bell speaks of a friend once. When they write on after a while without having been read, it does so again.
constexpr qint64 kSpeakAgain = 10 * 60 * 1000;
constexpr int kMostReported = 20;
const char* kSetting = "MessagesOnWebsite";
const QString kAction = QStringLiteral("chat.open");
const QString kSource = QStringLiteral("messages");

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

PortalAccount::Chat& chat()
{
    return Service::get()->chat();
}

// Portal's friends are known by their Minecraft id; one that came from somewhere else cannot be written to.
QString plain(const QString& id)
{
    return QString(id).remove(QLatin1Char('-')).toLower();
}

// One line of it, for the list and the bell.
QString oneLine(const QString& words, int most = 160)
{
    const QString line = words.simplified();
    return line.size() <= most ? line : line.left(most).trimmed() + QChar(0x2026);
}

const QRegularExpression& address()
{
    static const QRegularExpression found(QStringLiteral("\\bhttps?://[^\\s<>\"\u201C\u201D\u201E\u00AB\u00BB]+|(?<![\\w./"
                                                         "@-])(?:www\\.)?portallauncher\\.com/[^\\s<>\"\u201C\u201D\u201E\u00AB\u00BB]+"),
                                          QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    return found;
}
// The full stop behind an address, and the bracket around it, are not the address's.
QString trimmedAddress(QString raw)
{
    static const QRegularExpression end(QStringLiteral("[.,;:!?'\u2019\u2026]+$"));
    raw.remove(end);
    while (raw.endsWith(QLatin1Char(')')) || raw.endsWith(QLatin1Char(']'))) {
        const QChar close = raw.back();
        const QChar open = close == QLatin1Char(')') ? QLatin1Char('(') : QLatin1Char('[');
        if (raw.count(open) >= raw.count(close))
            break;
        raw.chop(1);
        raw.remove(end);
    }
    return raw;
}
QUrl urlOf(const QString& raw)
{
    return QUrl(raw.startsWith(QLatin1String("http"), Qt::CaseInsensitive) ? raw : QStringLiteral("https://") + raw, QUrl::StrictMode);
}

}  // namespace

ChatBackend* ChatBackend::of(Window* window)
{
    if (!window)
        return nullptr;
    if (auto* there = window->findChild<ChatBackend*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new ChatBackend(window);
}

ChatBackend::ChatBackend(Window* window) : QObject(window), m_window(window), m_lines(this)
{
    Service* service = Service::get();
    PortalAccount::Chat* messages = &service->chat();
    m_soon.setSingleShot(true);
    m_soon.setInterval(0);
    connect(&m_soon, &QTimer::timeout, this, &ChatBackend::rebuild);
    connect(messages, &PortalAccount::Chat::changed, this, &ChatBackend::moved);
    connect(messages, &PortalAccount::Chat::stateChanged, this, [this] {
        if (!on())
            close();
        emit stateChanged();
        m_soon.start();
    });
    connect(messages, &PortalAccount::Chat::arrived, this, [this](const QString& peer, const QList<ChatNote>& notes) {
        if (m_shown && peer == m_peer && !notes.isEmpty())
            emit spoken(nameOf(peer), notes.constLast().text);
    });
    // Who can be written to, and what they are called.
    connect(service, &Service::peopleChanged, this, [this] { m_soon.start(); });
    connect(service, &Service::stateChanged, this, [this] { m_soon.start(); });
    connect(NoticeCentre::get(), &NoticeCentre::acted, this, [this](const QString& action, const QString& key) {
        if (action == kAction)
            open(key.section(QLatin1Char('.'), 1));
    });
    if (const auto setting = APPLICATION->settings()->getSetting(QString::fromLatin1(kSetting)))
        connect(setting.get(), &Setting::SettingChanged, this, &ChatBackend::showsPagesChanged);
    m_soon.start();
}

bool ChatBackend::on() const
{
    return Service::available() && chat().on() && !Service::get()->id().isEmpty();
}
bool ChatBackend::up() const
{
    return chat().up();
}
QString ChatBackend::me() const
{
    return chat().me();
}
int ChatBackend::longest() const
{
    return chat().longest();
}
int ChatBackend::keptDays() const
{
    return chat().keptDays();
}

bool ChatBackend::showsPages() const
{
    return APPLICATION->settings()->get(QString::fromLatin1(kSetting)).toBool();
}
void ChatBackend::setShowsPages(bool on)
{
    APPLICATION->settings()->set(QString::fromLatin1(kSetting), on);
}

QString ChatBackend::nameOf(const QString& id) const
{
    if (id.isEmpty())
        return {};
    // The name the player gave a friend themselves comes first, as everywhere in Portal.
    if (Friends* friends = Friends::forWindow(m_window)) {
        const QVariantMap person = friends->byId(id).toMap();
        if (const QString nick = person.value(str("nick")).toString(); !nick.isEmpty())
            return nick;
    }
    QString name = Service::get()->nameFor(id);
    if (name.isEmpty())
        name = chat().book().nameOf(id);
    return name.isEmpty() ? tr("Minecraft player") : name;
}
QString ChatBackend::peerName() const
{
    return nameOf(m_peer);
}

QString ChatBackend::standing(const QString& id) const
{
    if (!on() || id.isEmpty())
        return {};
    const PortalAccount::Person* person = Service::get()->people().find(plain(id));
    if (!person)
        // Until Portal has said who is on the list, nobody is a stranger.
        return Service::get()->people().loaded() ? str("stranger") : str("yes");
    return person->chat.isEmpty() ? str(up() ? "unsure" : "yes") : person->chat;
}
QString ChatBackend::standingWords(const QString& id) const
{
    const QString how = standing(id);
    const QString name = nameOf(plain(id));
    if (how == QLatin1String("off"))
        return tr("%1 doesn't take messages.").arg(name);
    if (how == QLatin1String("old"))
        return tr("%1 needs a newer Portal for messages.").arg(name);
    if (how == QLatin1String("unsure"))
        return tr("You can write to each other once you have both added each other in the launcher.");
    if (how == QLatin1String("stranger"))
        return tr("You can only write to friends.");
    return {};
}

bool ChatBackend::quiet(const QString& id) const
{
    return chat().quiet(plain(id));
}
int ChatBackend::unreadFrom(const QString& id) const
{
    return on() ? chat().book().unread(plain(id)) : 0;
}

QString ChatBackend::whyWords(const QString& code, const QString& name) const
{
    if (code == QLatin1String("they_off"))
        return tr("%1 doesn't take messages.").arg(name);
    if (code == QLatin1String("they_old"))
        return tr("%1 needs a newer Portal for messages.").arg(name);
    if (code == QLatin1String("unsure"))
        return tr("You can write to each other once you have both added each other in the launcher.");
    if (code == QLatin1String("not_friends"))
        return tr("You can only write to friends.");
    if (code == QLatin1String("you_off"))
        return tr("You switched messages off.");
    if (code == QLatin1String("muted"))
        return tr("Portal staff turned off posting for this account.");
    if (code == QLatin1String("too_long"))
        return tr("That message is too long.");
    if (code == QLatin1String("full"))
        return tr("A lot of messages wait for them already. Write again once they have been on Portal.");
    if (code == QLatin1String("slow_down"))
        return tr("You wrote a lot today. Write again tomorrow.");
    if (code == QLatin1String("chat_off"))
        return tr("Messages are switched off right now.");
    return {};
}

// The time today, the day this week, the date before that.
QString ChatBackend::whenWords(qint64 at)
{
    const QDateTime when = QDateTime::fromMSecsSinceEpoch(at);
    const qint64 ago = when.date().daysTo(QDate::currentDate());
    const QLocale locale;
    if (ago <= 0)
        return locale.toString(when.time(), QLocale::ShortFormat);
    if (ago < 7)
        return ChatLines::dayWords(when, QDate::currentDate());
    return locale.toString(when.date(), QLocale::ShortFormat);
}

// ---- what is shown

void ChatBackend::moved(const QString& peer)
{
    // What was typed and sent is there with the next frame; the rest of the list follows with it.
    if (m_shown && !m_peer.isEmpty() && (peer.isEmpty() || peer == m_peer))
        readLines();
    if (!m_soon.isActive())
        m_soon.start();
}

void ChatBackend::readLines()
{
    if (m_peer.isEmpty()) {
        m_lines.show({}, 0, {});
        m_more = false;
        return;
    }
    QList<ChatNote> notes = chat().book().page(m_peer, m_pages * kPage + 1);
    m_more = notes.size() > m_pages * kPage;
    if (m_more)
        notes.removeLast();
    const QString name = nameOf(m_peer);
    m_lines.show(notes, m_readTo, [this, &name](const QString& id) { return whyWords(chat().why(id), name); });
}

void ChatBackend::rebuild()
{
    QVariantList talks;
    int unread = 0;
    if (on()) {
        const PortalAccount::Chat& messages = chat();
        for (const ChatTalk& talk : messages.book().talks()) {
            if (messages.hidden().contains(talk.peer))
                continue;
            const bool quiet = messages.quiet(talk.peer);
            if (!quiet)
                unread += talk.unread;
            const ChatNote& last = talk.last;
            talks.append(QVariantMap{
                { str("id"), talk.peer },
                { str("name"), nameOf(talk.peer) },
                { str("words"), oneLine(last.text) },
                { str("mine"), last.mine },
                { str("failed"), last.state == ChatNote::State::Failed },
                { str("at"), last.at },
                { str("when"), whenWords(last.at) },
                { str("unread"), talk.unread },
                { str("quiet"), quiet },
                { str("draft"), talk.peer == m_peer && m_shown ? QString() : oneLine(messages.book().draft(talk.peer), 80) } });
        }
    }
    m_talks = talks;
    m_unread = unread;
    ++m_revision;
    if (m_shown && !m_peer.isEmpty())
        readLines();
    tellBell();
    emit changed();
}

// One line for each friend who wrote, and one word about it: twenty messages in a minute are not twenty interruptions.
void ChatBackend::tellBell()
{
    QVariantList all;
    QHash<QString, Told> told;
    if (on()) {
        const PortalAccount::Chat& messages = chat();
        for (const ChatTalk& talk : messages.book().talks()) {
            if (talk.unread <= 0 || messages.quiet(talk.peer) || messages.hidden().contains(talk.peer))
                continue;
            ChatNote newest;
            for (const ChatNote& note : messages.book().page(talk.peer, 20))
                if (!note.mine) {
                    newest = note;
                    break;
                }
            Told said = m_told.value(talk.peer);
            if (said.id.isEmpty() || newest.at - said.at > kSpeakAgain)
                said = { newest.id, newest.at };
            else if (newest.id != said.id)
                said.at = newest.at;
            told.insert(talk.peer, said);
            const QString name = nameOf(talk.peer);
            QVariantMap one{ { str("key"), str("message.") + talk.peer },
                             { str("stamp"), said.id },
                             { str("act"), str("answer") },
                             { str("weight"), str("now") },
                             { str("title"), name },
                             { str("person"), name },
                             { str("icon"), str("message-circle") },
                             { str("at"), newest.at },
                             { str("detail"), talk.unread == 1 ? oneLine(newest.text) : tr("%Ln new messages", "", talk.unread) },
                             { str("button"), tr("Reply") },
                             { str("action"), kAction },
                             { str("fold"), kSource },
                             { str("folded"), tr("%1 friends wrote to you") } };
            if (Friends* friends = Friends::forWindow(m_window))
                one.insert(str("image"), friends->byId(talk.peer).toMap().value(str("avatar")).toString());
            all.append(one);
        }
    }
    m_told = told;
    NoticeCentre::get()->publish(kSource, all);
}

// ---- the panel

void ChatBackend::setPeer(const QString& id)
{
    if (id == m_peer)
        return;
    m_peer = id;
    m_pages = 1;
    m_readTo = 0;
    if (!id.isEmpty() && chat().book().unread(id) > 0)
        // Nothing read yet at all: the very first message would be marked as new, which says nothing.
        m_readTo = chat().book().read(id);
    readLines();
    emit peerChanged();
    m_soon.start();
}

void ChatBackend::open(const QString& id)
{
    if (!on())
        return;
    const QString who = plain(id);
    if (!who.isEmpty())
        chat().setName(who, Service::get()->nameFor(who));
    setPeer(who);
    if (!m_shown) {
        m_shown = true;
        emit shownChanged();
    }
    emit changed();
}

void ChatBackend::close()
{
    if (!m_shown)
        return;
    m_shown = false;
    emit shownChanged();
    // The mark says what was new when it was opened; the next time it is something else.
    m_readTo = 0;
    m_soon.start();
}

void ChatBackend::toggle()
{
    if (m_shown)
        close();
    else
        open(m_peer);
}

void ChatBackend::look()
{
    if (m_shown && !m_peer.isEmpty())
        chat().look(m_peer);
}

void ChatBackend::older()
{
    if (!m_more)
        return;
    ++m_pages;
    readLines();
    emit changed();
}

bool ChatBackend::send(const QString& text)
{
    if (m_peer.isEmpty() || lengthOf(text) > longest() || linesOf(text) > PortalAccount::Chat::kMostLines)
        return false;
    m_readTo = 0;
    if (chat().write(m_peer, text).isEmpty())
        return false;
    chat().setDraft(m_peer, {});
    return true;
}
void ChatBackend::again(const QString& messageId)
{
    chat().again(m_peer, messageId);
}
void ChatBackend::drop(const QString& messageId)
{
    chat().drop(m_peer, messageId);
}

QString ChatBackend::draft() const
{
    return chat().book().draft(m_peer);
}
void ChatBackend::setDraft(const QString& text)
{
    if (m_peer.isEmpty())
        return;
    // What looks like a way into an account is not written down anywhere.
    chat().setDraft(m_peer, looksSecret(text) ? QString() : text.left(4000));
}

int ChatBackend::lengthOf(const QString& text) const
{
    return PortalAccount::Chat::lengthOf(PortalAccount::Chat::tidy(text));
}
int ChatBackend::linesOf(const QString& text) const
{
    return static_cast<int>(PortalAccount::Chat::tidy(text).count(QLatin1Char('\n'))) + 1;
}

bool ChatBackend::looksSecret(const QString& text) const
{
    static const QRegularExpression known(
        QStringLiteral("\\beyJ[\\w-]{12,}\\.[\\w-]{12,}|\\bptl_\\w{16,}|\\bM\\.[A-Z]\\w{2,12}[._][\\w.!*$-]{40,}|\\bgh[opsur]_\\w{30,}|"
                       "\\bgithub_pat_\\w{30,}|\\bmr[ap]_\\w{30,}|"
                       "discord(?:app)?\\.com/api/webhooks/\\d+/|-----BEGIN [A-Z ]*PRIVATE KEY-----"));
    if (known.match(text).hasMatch())
        return true;
    // What the check of a pack before it is shared would stop at, too.
    const auto found = SecretScan::inText(QStringLiteral("message.txt"), text.toUtf8());
    return found.has_value();
}

// ---- links

QString ChatBackend::rich(const QString& words, const QString& color) const
{
    QString out;
    const auto put = [&out](const QString& text) {
        out += text.toHtmlEscaped()
                   .replace(QStringLiteral("  "), QStringLiteral(" &nbsp;"))
                   .replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    };
    qsizetype at = 0;
    for (auto found = address().globalMatch(words); found.hasNext();) {
        const QRegularExpressionMatch one = found.next();
        const QString raw = trimmedAddress(one.captured());
        const QUrl url = urlOf(raw);
        if (raw.isEmpty() || !url.isValid() || url.host().isEmpty())
            continue;
        put(words.mid(at, one.capturedStart() - at));
        out += QStringLiteral("<a href=\"%1\" style=\"color:%2; text-decoration:underline\">%3</a>")
                   .arg(QString::fromLatin1(url.toEncoded()).toHtmlEscaped(), color.toHtmlEscaped(), raw.toHtmlEscaped());
        at = one.capturedStart() + raw.size();
    }
    put(words.mid(at));
    return out;
}

QVariantMap ChatBackend::linkAt(const QString& text) const
{
    const QUrl url = QUrl(text, QUrl::StrictMode);
    const bool named = url.userInfo().isEmpty();
    const PortalSocial::Link link = PortalSocial::parseLink(url);
    // An invite to a pack counts as Portal's wherever it stands. Someone's name and password in front of the host does not.
    const bool own = named && url.scheme() == QLatin1String("https") &&
                     (Service::ownSite(url) || PortalSocial::isPortalSite(url.host()) || (link.valid() && link.isPortal()));
    return { { str("own"), own }, { str("host"), url.host() }, { str("address"), url.toString() } };
}

void ChatBackend::follow(const QString& text)
{
    const QUrl url = QUrl(text, QUrl::StrictMode);
    if (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))
        return;
    const PortalSocial::Link link = PortalSocial::parseLink(url);
    if (linkAt(text).value(str("own")).toBool() && link.valid()) {
        // An invite shows what it is and asks, as it does from everywhere else.
        if (Friends* friends = Friends::forWindow(m_window)) {
            close();
            friends->deliverLink(PortalSocial::kindName(link.kind), link.id);
            return;
        }
    }
    if (App* app = m_window->app())
        app->openExternal(QString::fromLatin1(url.toEncoded()));
}

void ChatBackend::copy(const QString& text) const
{
    QGuiApplication::clipboard()->setText(text);
}

// ---- what a player can do about it

void ChatBackend::mute(const QString& id, bool quiet)
{
    const QString who = plain(id);
    chat().mute(who, quiet, [this, name = nameOf(who), quiet](const Reply& reply) {
        App* app = m_window->app();
        if (!app)
            return;
        if (!reply.ok)
            app->toast(str("error"), tr("That didn't work"), tr("Portal could not be reached. Try again in a moment."));
        else if (quiet)
            app->toast(str("success"), tr("%1 is muted").arg(name), tr("No notices when %1 writes.").arg(name));
        else
            app->toast(str("success"), tr("%1 is not muted any more").arg(name), tr("You get notices again when %1 writes.").arg(name));
    });
}

void ChatBackend::clear(const QString& id)
{
    m_readTo = 0;
    chat().clear(plain(id));
}
void ChatBackend::clearAll()
{
    m_readTo = 0;
    chat().clearAll();
    if (App* app = m_window->app())
        app->toast(str("success"), tr("All messages on this PC are deleted"), tr("Your friends keep their copies."));
}

void ChatBackend::setMe(bool friends)
{
    Service::get()->setPref(this, str("chat"), friends ? str("friends") : str("nobody"), [this](const Reply& reply) {
        if (App* app = m_window->app(); app && !reply.ok)
            app->toast(str("error"), tr("That didn't work"), tr("Portal could not be reached. Try again in a moment."));
    });
}

QVariantList ChatBackend::reportable() const
{
    QVariantList out;
    const QLocale locale;
    for (const ChatNote& note : chat().book().page(m_peer, 200))
        if (!note.seal.isEmpty())
            out.append(QVariantMap{
                { str("id"), note.id },
                { str("words"), oneLine(note.text, 300) },
                { str("mine"), note.mine },
                { str("clock"), whenWords(note.at) + (QDateTime::fromMSecsSinceEpoch(note.at).date() == QDate::currentDate()
                                                          ? QString()
                                                          : str(", ") + locale.toString(QDateTime::fromMSecsSinceEpoch(note.at).time(),
                                                                                        QLocale::ShortFormat)) } });
    return out;
}

void ChatBackend::report(const QString& id, const QStringList& messages, const QString& why)
{
    const QString who = plain(id);
    QJsonArray said;
    for (const QString& one : messages.mid(0, kMostReported)) {
        const auto note = chat().book().find(who, one);
        if (!note)
            continue;
        QJsonObject copy{ { str("id"), note->id }, { str("at"), note->at }, { str("text"), note->text }, { str("seal"), note->seal } };
        if (note->mine)
            copy.insert(str("mine"), true);
        said.append(copy);
    }
    Service::get()->call(this, "POST", str("/chat/report"), { { str("about"), who }, { str("why"), why }, { str("messages"), said } },
                         [this, name = nameOf(who)](const Reply& reply) {
                             App* app = m_window->app();
                             if (!app)
                                 return;
                             if (reply.ok)
                                 app->toast(str("success"), tr("Reported"), tr("Portal staff will check it. %1 isn't told.").arg(name));
                             else if (reply.error == QLatin1String("not_theirs"))
                                 app->toast(str("error"), tr("Not reported"),
                                            tr("Portal couldn't confirm that they wrote this. Nothing was sent."));
                             else
                                 app->toast(str("error"), tr("Not reported"),
                                            reply.status == 429 ? tr("You reported a lot today. Try again tomorrow.")
                                                                : tr("Portal could not be reached. Try again in a moment."));
                         });
}

void ChatBackend::lab(const QVariantMap& command)
{
#ifdef LAUNCHER_UI_DRIVER
    // Made-up messages go in through the front door: as what the line would have said.
    PortalAccount::Chat& messages = chat();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (command.contains(str("folder")))
        messages.open(command.value(str("folder")).toString() + str("/messages-lab.sqlite"));
    if (command.contains(str("hello")))
        messages.begin(QJsonObject::fromVariantMap(command.value(str("hello")).toMap()));
    for (const QVariant& value : command.value(str("heard")).toList()) {
        QJsonObject one = QJsonObject::fromVariantMap(value.toMap());
        if (one.contains(str("ago")))
            one.insert(str("at"), now - static_cast<qint64>(one.take(str("ago")).toDouble() * 1000));
        messages.heard(one);
    }
    if (command.contains(str("open")))
        open(command.value(str("open")).toString());
    if (command.contains(str("send")))
        send(command.value(str("send")).toString());
    if (command.value(str("close")).toBool())
        close();
#else
    Q_UNUSED(command)
#endif
}

}  // namespace Portal
