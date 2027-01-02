// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsPanel.h"

#include <QApplication>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QMenu>
#include <QMessageBox>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

#include "Application.h"
#include "BaseInstance.h"
#include "DesktopServices.h"
#include "InstanceList.h"
#include "minecraft/MinecraftInstance.h"
#include "modplatform/modrinth/shared/ModrinthFriends.h"
#include "settings/SettingsObject.h"
#include "ui/dialogs/ModrinthSignInDialog.h"
#include "ui/shell/ChatBackend.h"
#include "ui/shell/FriendNotes.h"
#include "ui/shell/FriendsBackend.h"
#include "ui/shell/FriendsPackInvite.h"
#include "ui/shell/FriendsSharing.h"
#include "ui/shell/PeopleBackend.h"
#include "ui/shell/ShellApp.h"
#include "ui/shell/ShellWindow.h"
#include "ui/shell/TogetherBackend.h"
#include "ui/widgets/Badge.h"

namespace {
enum ItemRole {
    UserIdRole = Qt::UserRole,
    KindRole,  // "friend", "request" or "sent"
    SectionRole,
};

// Past this many pack invites the rest is on the Friends page.
constexpr int MOST_INVITES = 3;

QString word(const QVariantMap& map, const char* name)
{
    return map.value(QLatin1String(name)).toString();
}

// The name the player gave them, else their own.
QString nameOf(const QVariantMap& person)
{
    const QString nick = word(person, "nick");
    return nick.isEmpty() ? word(person, "name") : nick;
}

QString gameLine(const QVariantMap& game)
{
    QStringList parts;
    if (const QString name = word(game, "name"); !name.isEmpty())
        parts.append(name);
    if (const QString version = word(game, "minecraft"); !version.isEmpty())
        parts.append(FriendsPanel::tr("Minecraft %1").arg(version));
    if (const QString loader = word(game, "loaderName"); !loader.isEmpty())
        parts.append(loader);
    return parts.join(QStringLiteral(", "));
}

QString instanceName(const QString& id)
{
    const auto* instance = id.isEmpty() ? nullptr : APPLICATION->instances()->getInstanceById(id);
    return instance ? instance->name() : QString();
}

// Names come from other people: an & in one is not a shortcut.
QString menuText(QString text)
{
    if (text.size() > 40)
        text = text.left(39).trimmed() + QChar(0x2026);
    return text.replace(QLatin1Char('&'), QLatin1String("&&"));
}

// A question about somebody. Plain text on purpose: names are remote-controlled
// and must never be able to restyle the dialog.
bool ask(QWidget* parent, const QString& title, const QString& text, const QString& yes)
{
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::Cancel, parent);
    box.setTextFormat(Qt::PlainText);
    auto* go = box.addButton(yes, QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    return box.clickedButton() == go;
}
}  // namespace

FriendsPanel::FriendsPanel(Portal::Window* backend, QWidget* parent)
    : QDockWidget(tr("Friends"), parent),
      m_backend(backend),
      m_friends(Portal::Friends::forWindow(backend)),
      m_together(Portal::Together::of(backend)),
      m_chat(Portal::ChatBackend::of(backend)),
      m_sharing(Portal::Sharing::forWindow(backend))
{
    setObjectName("friendsPanel");  // required for window-state save/restore
    // No close X or float button: the Friends toolbar button is the one way
    // to show and hide the panel, so it can never get lost as a stray window.
    setFeatures(QDockWidget::DockWidgetMovable);
    // Qt greys out toggleViewAction() for docks that are not closable, so this
    // panel needs its own action or the Friends button cannot be clicked.
    m_viewAction = new QAction(tr("Friends"), this);
    m_viewAction->setCheckable(true);
    m_viewAction->setIcon(QIcon::fromTheme("accounts"));
    m_viewAction->setToolTip(tr("Show your friends, who is online, and what they are playing."));
    connect(m_viewAction, &QAction::toggled, this, [this](bool checked) {
        if (isVisible() != checked)
            setVisible(checked);
    });
    connect(this, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        QSignalBlocker blocker(m_viewAction);  // do not bounce back into setVisible
        m_viewAction->setChecked(visible);
    });
    // Window states saved before the popout button was removed can restore the
    // panel floating (possibly offscreen, looking like the toggle is broken);
    // snap it back into the dock whenever anything tries to float it.
    connect(this, &QDockWidget::topLevelChanged, this, [this](bool floating) {
        if (floating)
            QMetaObject::invokeMethod(this, [this] { setFloating(false); }, Qt::QueuedConnection);
    });
    auto* body = new QWidget(this);
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(6, 6, 6, 6);

    auto* headerRow = new QHBoxLayout();
    m_headerLabel = new QLabel(body);
    m_headerLabel->setWordWrap(true);
    m_messagesButton = new QToolButton(body);
    m_messagesButton->setAutoRaise(true);
    m_refreshButton = new QToolButton(body);
    m_refreshButton->setIcon(QIcon::fromTheme("refresh"));
    m_refreshButton->setAutoRaise(true);
    m_refreshButton->setToolTip(tr("Refresh the friend list and invites"));
    m_menuButton = new QToolButton(body);
    m_menuButton->setIcon(QIcon::fromTheme("settings"));
    m_menuButton->setAutoRaise(true);
    m_menuButton->setPopupMode(QToolButton::InstantPopup);
    m_menuButton->setToolTip(tr("Friends options"));
    headerRow->addWidget(m_headerLabel, 1);
    headerRow->addWidget(m_messagesButton);
    headerRow->addWidget(m_refreshButton);
    headerRow->addWidget(m_menuButton);
    layout->addLayout(headerRow);
    m_signInButton = new QPushButton(tr("Set up friends..."), body);
    layout->addWidget(m_signInButton);

    m_options = new QMenu(m_menuButton);
    connect(m_options, &QMenu::aboutToShow, this, &FriendsPanel::fillOptions);
    m_menuButton->setMenu(m_options);

    m_cards = new QWidget(body);
    m_cardColumn = new QVBoxLayout(m_cards);
    m_cardColumn->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_cards);

    m_tree = new QTreeWidget(body);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setTextElideMode(Qt::ElideRight);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setAccessibleName(tr("Friends"));
    layout->addWidget(m_tree, 1);

    m_addAnswer = new QLabel(body);
    m_addAnswer->setTextFormat(Qt::PlainText);
    m_addAnswer->setWordWrap(true);
    m_addAnswer->hide();
    layout->addWidget(m_addAnswer);
    auto* addRow = new QHBoxLayout();
    m_addEdit = new QLineEdit(body);
    m_addButton = new QPushButton(tr("Add friend"), body);
    addRow->addWidget(m_addEdit, 1);
    addRow->addWidget(m_addButton);
    layout->addLayout(addRow);

    setWidget(body);

    connect(m_signInButton, &QPushButton::clicked, this, [this] {
        // It says there what the account is for, and nothing is sent before it is switched on.
        if (m_together->available())
            m_backend->openPage(QStringLiteral("settings"), { { QStringLiteral("section"), QStringLiteral("portal") } });
        else
            ModrinthSignIn::prompt(this);
    });
    connect(m_messagesButton, &QToolButton::clicked, this, [this] { m_chat->open(); });
    connect(m_refreshButton, &QToolButton::clicked, this, [this] {
        m_friends->reconnect();
        m_friends->refresh();
    });
    connect(m_addButton, &QPushButton::clicked, this, &FriendsPanel::addFriendClicked);
    connect(m_addEdit, &QLineEdit::returnPressed, this, &FriendsPanel::addFriendClicked);
    connect(m_addEdit, &QLineEdit::textEdited, m_addAnswer, &QWidget::hide);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &FriendsPanel::showContextMenu);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, &FriendsPanel::itemDoubleClicked);
    connect(m_tree, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* item) { m_folded.insert(item->data(0, SectionRole).toString()); });
    connect(m_tree, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) { m_folded.remove(item->data(0, SectionRole).toString()); });

    // Presence updates can arrive in bursts (one message per friend); coalesce
    // them so the tree rebuilds once instead of flickering per message.
    m_rebuildTimer.setSingleShot(true);
    m_rebuildTimer.setInterval(150);
    connect(&m_rebuildTimer, &QTimer::timeout, this, &FriendsPanel::rebuild);
    connect(m_friends, &Portal::Friends::changed, this, &FriendsPanel::scheduleRebuild);
    connect(m_friends, &Portal::Friends::sessionChanged, this, &FriendsPanel::scheduleRebuild);
    connect(m_friends, &Portal::Friends::packSessionChanged, this, &FriendsPanel::scheduleRebuild);
    connect(m_together, &Portal::Together::accountChanged, this, &FriendsPanel::scheduleRebuild);
    connect(m_together, &Portal::Together::peopleChanged, this, &FriendsPanel::scheduleRebuild);
    connect(m_together, &Portal::Together::worldChanged, this, &FriendsPanel::scheduleRebuild);
    connect(m_together, &Portal::Together::visitChanged, this, &FriendsPanel::scheduleRebuild);
    connect(m_chat, &Portal::ChatBackend::changed, this, &FriendsPanel::scheduleRebuild);
    connect(m_chat, &Portal::ChatBackend::stateChanged, this, &FriendsPanel::scheduleRebuild);
    connect(m_friends, &Portal::Friends::addFinished, this, &FriendsPanel::showAdded);

    // A closed panel should not mean missing everything.
    connect(m_friends, &Portal::Friends::worldOpened, this, [this](const QVariantMap& person) {
        // Not in the middle of a game of one's own.
        if (APPLICATION->updatesAreAllowed())
            emit said(QStringLiteral("info"), tr("You can join %1's world").arg(nameOf(person)), word(person, "playing"), tr("Join"),
                      QStringLiteral("classic.join:") + word(person, "userId"));
    });
    connect(m_friends, &Portal::Friends::startedPlaying, this, [this](const QVariantMap& person) {
        if (APPLICATION->updatesAreAllowed() && m_friends->canJoin(person))
            emit said(QStringLiteral("info"), tr("%1 is playing %2").arg(nameOf(person), word(person, "playing")), {}, tr("Join"),
                      QStringLiteral("classic.join:") + word(person, "userId"));
    });
    connect(m_friends, &Portal::Friends::inviteReceived, this, [this](QObject* invite) {
        if (const auto* pack = qobject_cast<Portal::PackInvite*>(invite); pack && !isVisible())
            emit said(QStringLiteral("info"), pack->from.isEmpty() ? tr("You're invited to a pack") : tr("%1 invites you to a pack").arg(pack->from), pack->pack,
                      tr("Show"), QStringLiteral("classic.friends"));
    });

    rebuild();
}

bool FriendsPanel::fromPortal() const
{
    return m_friends->source() == QLatin1String("portal");
}

void FriendsPanel::scheduleRebuild()
{
    if (!m_rebuildTimer.isActive())
        m_rebuildTimer.start();
}

void FriendsPanel::showEvent(QShowEvent* event)
{
    QDockWidget::showEvent(event);
    if (isFloating())
        setFloating(false);  // stray float state from an old session
    if (m_friends->signedIn())
        m_friends->refresh();
    rebuild();
}

bool FriendsPanel::event(QEvent* event)
{
    // The dock can keep rendering with the previous palette when the theme
    // changes at runtime (launcher theme switch, or Windows flipping between
    // light and dark while the System theme is active). Re-polish the whole
    // panel so it always follows.
    if (event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::ThemeChange) {
        auto* style = QApplication::style();
        const auto children = findChildren<QWidget*>();
        for (auto* child : children) {
            style->unpolish(child);
            style->polish(child);
            child->update();
        }
        update();
        // item colors (online green) are chosen per theme, so re-derive them
        rebuild();
    }
    return QDockWidget::event(event);
}

void FriendsPanel::updateViewAction(int attentionCount)
{
    if (attentionCount == m_lastAttentionCount)
        return;
    m_lastAttentionCount = attentionCount;
    const QIcon base = QIcon::fromTheme("accounts");
    m_viewAction->setIcon(attentionCount > 0 ? badgedIcon(base, attentionCount) : base);
    m_viewAction->setText(attentionCount > 0 ? tr("Friends (%1)").arg(attentionCount) : tr("Friends"));
}

void FriendsPanel::rebuild()
{
    if (!m_friends)
        return;
    const bool signedIn = m_friends->signedIn();
    const bool portal = fromPortal();
    m_signInButton->setVisible(!signedIn);
    m_refreshButton->setVisible(signedIn);
    m_addEdit->setEnabled(signedIn);
    m_addEdit->setPlaceholderText(portal ? tr("Minecraft name") : tr("Modrinth username"));
    m_addButton->setEnabled(signedIn && !m_friends->adding());

    const int unread = m_chat->on() ? m_chat->unread() : 0;
    const QIcon letters = QIcon::fromTheme("notes");
    m_messagesButton->setVisible(m_chat->on());
    m_messagesButton->setIcon(unread > 0 ? badgedIcon(letters, unread) : letters);
    m_messagesButton->setToolTip(unread > 0 ? tr("Messages (%1 new)").arg(unread) : tr("Messages"));
    m_messagesButton->setAccessibleName(m_messagesButton->toolTip());

    if (!signedIn) {
        const QString state = m_together->state();
        m_headerLabel->setText(state == QLatin1String("connecting") ? tr("Connecting to Portal...")
                               : state == QLatin1String("failed") && !m_together->problem().isEmpty()
                                   ? m_together->problem().toHtmlEscaped()
                                   : tr("See who is online, join their worlds and share packs."));
    } else {
        const QString name = word(m_friends->me(), "name").toHtmlEscaped();
        m_headerLabel->setText(m_friends->unreached()        ? tr("<b>%1</b> - can't reach your friends right now, trying again").arg(name)
                               : m_friends->loading()        ? tr("<b>%1</b> - loading...").arg(name)
                               : !m_friends->presenceKnown() ? tr("<b>%1</b> - reconnecting...").arg(name)
                                                             : tr("<b>%1</b> - %2 online").arg(name).arg(m_friends->onlineCount()));
    }

    rebuildCards();
    rebuildTree();
    const auto packs = m_friends->invites();
    updateViewAction(signedIn ? static_cast<int>(packs.size() + m_friends->requests().size() + m_together->knocks().size() + m_together->invites().size()) + unread : unread);
}

// What wants an answer, or is going on: whoever is at the door first, as they are waiting.
QList<FriendsPanel::Card> FriendsPanel::waiting() const
{
    QList<Card> cards;
    auto* together = m_together;
    if (together->signedIn()) {
        for (const QVariant& one : together->knocks()) {
            const QVariantMap knock = one.toMap();
            const QString id = word(knock, "id");
            const bool first = knock.value(QStringLiteral("first")).toBool();
            cards.append({ QStringLiteral("knock.") + id, tr("%1 wants to join your world").arg(word(knock, "name")),
                           first ? tr("You haven't added them on this PC, so Portal asks you once. If you let them in, they can join without asking from then on.")
                                 : tr("They'll join the world you're playing now. You can remove them at any time."),
                           { { tr("Accept"), [together, id] { together->letIn(id); } }, { tr("Not now"), [together, id] { together->turnAway(id); } } } });
        }

        const QVariantMap visit = together->visit();
        const QString step = word(visit, "step");
        if (!step.isEmpty()) {
            const QString host = word(visit, "name");
            const bool byHand = visit.value(QStringLiteral("byHand")).toBool();
            const bool gone = visit.value(QStringLiteral("left")).toBool();
            const QString address = byHand || gone ? word(visit, "address") : QString();
            QString game = instanceName(word(visit, "instanceId"));
            if (game.isEmpty())
                game = tr("Minecraft");
            Card card;
            card.key = QStringLiteral("visit");
            card.title = step == QLatin1String("asking")       ? tr("Asking %1").arg(host)
                         : step == QLatin1String("waiting")    ? tr("Waiting for %1").arg(host)
                         : step == QLatin1String("connecting") ? tr("Connecting to %1").arg(host)
                         : step == QLatin1String("matching")   ? tr("Matching mods with %1").arg(host)
                         : step == QLatin1String("starting")   ? (byHand ? tr("Ready to join %1").arg(host) : tr("Starting %1").arg(game))
                         : gone                                ? tr("You left %1's world").arg(host)
                         : step == QLatin1String("there")      ? tr("You are in %1's world").arg(host)
                                                               : tr("Could not join %1").arg(host);
            card.detail = step == QLatin1String("asking")       ? tr("Looking for their world.")
                          : step == QLatin1String("waiting")    ? tr("They need to accept your request.")
                          : step == QLatin1String("connecting") ? tr("Connecting your two PCs directly. Each of you can see the other's internet address.")
                          : step == QLatin1String("matching")   ? tr("You need the same mods to join, so Portal checks them first. You have half an hour to join.")
                          : step == QLatin1String("starting")   ? (byHand ? tr("%1 is already running. In Multiplayer, choose Direct Connection and paste this address:\n%2").arg(game, address)
                                                                           : tr("The game opens and joins by itself. Nothing to type."))
                          : gone                                ? tr("Your game is still open. To go back, choose Direct Connection in Multiplayer and paste this address:\n%1").arg(address)
                          : step == QLatin1String("there")      ? (byHand ? tr("If you lose the connection, use this address to join again:\n%1").arg(address) : QString())
                          : word(visit, "problem").isEmpty()    ? tr("Something went wrong.")
                                                                : word(visit, "problem");
            const bool failed = step == QLatin1String("failed");
            if (failed)
                card.buttons.append({ tr("Try again"), [together] { together->joinAgain(); } });
            else if (!address.isEmpty())
                card.buttons.append({ tr("Copy address"), [together] { together->copyAddress(); } });
            card.buttons.append({ failed ? tr("Dismiss") : step == QLatin1String("there") ? tr("Disconnect") : tr("Cancel"), [together] { together->leave(); } });
            cards.append(card);
        }

        for (const QVariant& one : together->invites()) {
            const QVariantMap invite = one.toMap();
            const QString id = word(invite, "id");
            const bool pack = word(invite, "kind") == QLatin1String("pack");
            const QString line = gameLine(invite.value(QStringLiteral("game")).toMap());
            QString detail = line.isEmpty() ? (pack ? tr("A pack they share") : tr("They are playing now")) : line;
            if (pack)
                detail += QStringLiteral(". ") + (m_friends->packsSignedIn() ? tr("It is added to your library as a new instance.")
                                                                             : tr("Shared packs use Modrinth, so you need to sign in there to get it."));
            cards.append({ QStringLiteral("together.") + id,
                           pack ? tr("%1 invites you to a pack").arg(word(invite, "name")) : tr("%1 invites you to their world").arg(word(invite, "name")),
                           detail,
                           { { pack ? tr("Get the pack") : tr("Join"), [together, id] { together->acceptInvite(id); } },
                             { tr("Decline"), [together, id] { together->declineInvite(id); } } } });
        }
    }

    const QVariantList packs = m_friends->invites();
    for (qsizetype i = 0; i < std::min<qsizetype>(packs.size(), MOST_INVITES); i++) {
        const auto* invite = qobject_cast<Portal::PackInvite*>(packs[i].value<QObject*>());
        if (!invite)
            continue;
        const QString id = invite->inviteId;
        auto* friends = m_friends.data();
        const auto withInvite = [friends, id](const std::function<void(Portal::Friends*, QObject*)>& act) {
            return [friends, id, act] {
                if (QObject* there = friends->inviteById(id))
                    act(friends, there);
            };
        };
        Card card;
        card.key = QStringLiteral("invite.") + id;
        card.title = invite->pack;
        if (invite->state == QLatin1String("installing")) {
            card.detail = invite->stage.isEmpty() ? tr("Getting the pack") : invite->stage;
            card.progress = invite->progress > 0 ? invite->progress : -1;
        } else if (invite->state == QLatin1String("installed")) {
            card.detail = tr("It's in your library now.");
            card.buttons = { { tr("Dismiss"), withInvite(&Portal::Friends::dismissInvite) } };
        } else if (invite->state == QLatin1String("failed")) {
            card.detail = invite->error.isEmpty() ? tr("The pack could not be installed.") : invite->error;
            card.buttons = { { tr("Try again"), withInvite(&Portal::Friends::acceptInvite) }, { tr("Dismiss"), withInvite(&Portal::Friends::dismissInvite) } };
        } else {
            card.detail = (invite->from.isEmpty() ? tr("You're invited to this pack.") : tr("%1 invited you to this pack.").arg(invite->from)) + QLatin1Char(' ') +
                          tr("Modrinth does not review shared packs, so only join people you trust.");
            card.buttons = { { tr("Join"), withInvite(&Portal::Friends::acceptInvite) }, { tr("Decline"), withInvite([](Portal::Friends* friends, QObject* invite) { friends->declineInvite(invite); }) } };
        }
        cards.append(card);
    }
    if (packs.size() > MOST_INVITES)
        cards.append({ QStringLiteral("more"), tr("%n more pack invite(s)", "", static_cast<int>(packs.size() - MOST_INVITES)), {},
                       { { tr("Show"), [backend = m_backend] {
                              backend->openPage(QStringLiteral("friends"), { { QStringLiteral("invite"), true } });
                          } } } });

    if (together->signedIn() && together->hosting()) {
        QStringList here;
        for (const QVariant& guest : together->guests()) {
            if (guest.toMap().value(QStringLiteral("playing")).toBool())
                here.append(word(guest.toMap(), "name"));
        }
        const QString name = instanceName(together->hostingInstance());
        Card card;
        card.key = QStringLiteral("world");
        card.title = name.isEmpty() ? tr("Your world") : tr("Your world in %1").arg(name);
        card.detail = here.isEmpty() ? tr("Nobody has joined yet.") : tr("With you: %1").arg(here.join(QStringLiteral(", ")));
        card.buttons = { { tr("Who can join..."), {} } };
        cards.append(card);
    }
    return cards;
}

void FriendsPanel::rebuildCards()
{
    const QList<Card> cards = waiting();
    // Only made again when they say something else: one that is replaced under the
    // pointer would swallow the click.
    QStringList says{ m_together->audience() };
    for (const Card& card : cards) {
        says << card.key << card.title << card.detail << (card.progress > -2 ? QStringLiteral("bar") : QString());
        for (const CardButton& button : card.buttons)
            says << button.text;
    }
    const QString are = says.join(QChar(0x1f));
    if (are != m_cardsAre) {
        m_cardsAre = are;
        m_bars.clear();
        while (QLayoutItem* old = m_cardColumn->takeAt(0)) {
            if (QWidget* widget = old->widget()) {
                widget->hide();
                widget->deleteLater();
            }
            delete old;
        }
        for (const Card& card : cards) {
            auto* frame = new QFrame(m_cards);
            frame->setFrameShape(QFrame::StyledPanel);
            frame->setAccessibleName(card.title);
            auto* column = new QVBoxLayout(frame);
            column->setContentsMargins(8, 6, 8, 8);
            auto* title = new QLabel(card.title, frame);
            title->setTextFormat(Qt::PlainText);
            title->setWordWrap(true);
            QFont bold = title->font();
            bold.setBold(true);
            title->setFont(bold);
            column->addWidget(title);
            if (!card.detail.isEmpty()) {
                auto* detail = new QLabel(card.detail, frame);
                detail->setTextFormat(Qt::PlainText);
                detail->setWordWrap(true);
                column->addWidget(detail);
            }
            if (card.progress > -2) {
                auto* bar = new QProgressBar(frame);
                bar->setTextVisible(false);
                bar->setMaximumHeight(8);
                column->addWidget(bar);
                m_bars.insert(card.key, bar);
            }
            auto* row = new QHBoxLayout;
            for (const CardButton& one : card.buttons) {
                auto* button = new QPushButton(one.text, frame);
                if (one.press) {
                    connect(button, &QPushButton::clicked, this, one.press);
                } else {
                    // Who can join your world.
                    auto* menu = new QMenu(button);
                    const QList<QPair<QString, QString>> choices{ { QStringLiteral("off"), tr("Nobody") }, { QStringLiteral("ask"), tr("Friends, once I accept") }, { QStringLiteral("friends"), tr("Friends, without asking") } };
                    for (const auto& [value, label] : choices) {
                        auto* choice = menu->addAction(label, this, [this, value = value] { m_together->setAudience(value); });
                        choice->setCheckable(true);
                        choice->setChecked(m_together->audience() == value);
                    }
                    const QVariantList guests = m_together->guests();
                    if (!guests.isEmpty())
                        menu->addSeparator();
                    for (const QVariant& guest : guests) {
                        const QVariantMap who = guest.toMap();
                        const QString id = word(who, "id");
                        menu->addAction(tr("Send %1 away").arg(menuText(word(who, "name"))), this, [this, id] { m_together->sendAway(id); });
                    }
                    button->setMenu(menu);
                }
                row->addWidget(button);
            }
            row->addStretch(1);
            if (!card.buttons.isEmpty())
                column->addLayout(row);
            m_cardColumn->addWidget(frame);
        }
        m_cards->setVisible(!cards.isEmpty());
    }
    for (const Card& card : cards) {
        if (auto* bar = m_bars.value(card.key)) {
            bar->setRange(0, card.progress < 0 ? 0 : 1000);
            bar->setValue(card.progress < 0 ? 0 : static_cast<int>(card.progress * 1000));
        }
    }
}

void FriendsPanel::rebuildTree()
{
    const int scrollPos = m_tree->verticalScrollBar()->value();
    const QString chosen = m_tree->currentItem() ? m_tree->currentItem()->data(0, UserIdRole).toString() : QString();
    const QSignalBlocker quiet(m_tree);
    m_tree->clear();
    m_tree->setVisible(m_friends->signedIn());
    if (!m_friends->signedIn())
        return;

    auto makeSection = [this](const QString& key, const QString& title) {
        auto* section = new QTreeWidgetItem(m_tree, { title });
        section->setFlags(Qt::ItemIsEnabled);
        section->setData(0, SectionRole, key);
        auto font = section->font(0);
        font.setBold(true);
        section->setFont(0, font);
        section->setExpanded(!m_folded.contains(key));
        return section;
    };
    auto addRow = [this, &chosen](QTreeWidgetItem* section, const QVariantMap& person, const QString& kind, const QString& label, const QString& tip) {
        auto* item = new QTreeWidgetItem(section, { label });
        item->setData(0, UserIdRole, word(person, "userId"));
        item->setData(0, KindRole, kind);
        // The row is cut short in a narrow panel; the tip has all of it.
        item->setToolTip(0, (tip.isEmpty() ? label : label + QLatin1Char('\n') + tip).toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>")));
        if (!chosen.isEmpty() && word(person, "userId") == chosen)
            m_tree->setCurrentItem(item);
        return item;
    };

    const QVariantList requests = m_friends->requests();
    if (!requests.isEmpty()) {
        auto* section = makeSection(QStringLiteral("requests"), tr("Friend requests"));
        for (const QVariant& one : requests)
            addRow(section, one.toMap(), QStringLiteral("request"), word(one.toMap(), "name"), tr("Double-click to accept, or right-click for more."));
    }

    QList<QVariantMap> friends;
    for (const QVariant& one : m_friends->all()) {
        const QVariantMap person = one.toMap();
        if (person.value(QStringLiteral("confirmed"), true).toBool())
            friends.append(person);
    }
    // Worlds to join and favourites come first, and those who play the same pack
    // stand together; everyone else is in alphabetical order.
    const auto rank = [](const QVariantMap& person) {
        const QString presence = word(person, "presence");
        return !word(person, "world").isEmpty() ? 0 : presence == QLatin1String("playing") ? 1 : 2;
    };
    std::sort(friends.begin(), friends.end(), [&rank](const QVariantMap& a, const QVariantMap& b) {
        if (rank(a) != rank(b))
            return rank(a) < rank(b);
        const bool favoriteA = a.value(QStringLiteral("favorite")).toBool();
        const bool favoriteB = b.value(QStringLiteral("favorite")).toBool();
        if (favoriteA != favoriteB)
            return favoriteA;
        if (rank(a) == 1) {
            if (const int byPack = QString::compare(word(a, "playing"), word(b, "playing"), Qt::CaseInsensitive); byPack != 0)
                return byPack < 0;
        }
        return QString::compare(nameOf(a), nameOf(b), Qt::CaseInsensitive) < 0;
    });

    // Online green, picked per theme so it stays readable on light and dark
    // backgrounds alike.
    const bool darkBase = m_tree->palette().color(QPalette::Base).lightness() < 128;
    const QBrush green(darkBase ? QColor(0x1b, 0xd9, 0x6a) : QColor(0x0f, 0x7d, 0x3e));
    QTreeWidgetItem* online = nullptr;
    QTreeWidgetItem* offline = nullptr;
    for (const bool wantOnline : { true, false }) {
        for (const QVariantMap& person : std::as_const(friends)) {
            const bool here = word(person, "presence") != QLatin1String("offline");
            if (here != wantOnline)
                continue;
            QTreeWidgetItem*& section = here ? online : offline;
            if (!section) {
                // With the line down nobody can be said to be offline.
                section = here ? makeSection(QStringLiteral("online"), tr("Online"))
                               : makeSection(QStringLiteral("offline"), m_friends->presenceKnown() ? tr("Offline") : tr("Friends"));
            }
            QString label = nameOf(person);
            if (const int unread = m_chat->on() ? m_chat->unreadFrom(word(person, "userId")) : 0; unread > 0)
                label += tr(" (%n new message(s))", "", unread);
            const QString playing = word(person, "playing");
            const QString world = word(person, "world");
            if (!playing.isEmpty())
                label = tr("%1 - playing %2").arg(label, playing);
            QStringList tip;
            if (nameOf(person) != word(person, "name"))
                tip.append(word(person, "name"));
            if (const QString detail = word(person, "detail"); !detail.isEmpty())
                tip.append(detail);
            if (const QStringList labels = person.value(QStringLiteral("labels")).toStringList(); !labels.isEmpty())
                tip.append(labels.join(QStringLiteral(", ")));
            if (m_friends->canJoin(person))
                tip.append(world == QLatin1String("open")  ? tr("Double-click to join their world.")
                           : world == QLatin1String("ask") ? tr("Double-click to ask to join their world.")
                                                           : tr("Double-click to play along."));
            auto* item = addRow(section, person, QStringLiteral("friend"), label, tip.join(QLatin1Char('\n')));
            if (here)
                item->setForeground(0, green);
            if (!world.isEmpty())
                item->setIcon(0, QIcon::fromTheme("worlds"));
            else if (person.value(QStringLiteral("favorite")).toBool())
                item->setIcon(0, QIcon::fromTheme("star"));
        }
    }

    const QVariantList outgoing = m_friends->outgoing();
    if (!outgoing.isEmpty()) {
        auto* section = makeSection(QStringLiteral("sent"), tr("Sent requests"));
        for (const QVariant& one : outgoing)
            addRow(section, one.toMap(), QStringLiteral("sent"), tr("%1 (pending)").arg(word(one.toMap(), "name")), {});
    }

    if (m_tree->topLevelItemCount() == 0) {
        auto* empty = new QTreeWidgetItem(m_tree, { m_friends->loading() ? tr("Loading...") : tr("No friends yet - add one below.") });
        empty->setFlags(Qt::NoItemFlags);
    }
    m_tree->verticalScrollBar()->setValue(scrollPos);
}

void FriendsPanel::addFriendClicked()
{
    const QString name = m_addEdit->text().trimmed();
    if (name.isEmpty() || !m_friends->signedIn() || m_friends->adding())
        return;
    if (!m_friends->validName(name)) {
        m_asked = name;
        showAdded(name, QStringLiteral("invalid"), {});
        return;
    }
    m_asked = name;
    m_addButton->setEnabled(false);
    m_friends->add(name);
}

void FriendsPanel::showAdded(const QString& name, const QString& outcome, const QString& detail)
{
    m_addButton->setEnabled(m_friends->signedIn());
    // Somebody was added from the Friends page: that is where it is said.
    if (m_asked.compare(name, Qt::CaseInsensitive) != 0)
        return;
    m_asked.clear();
    const bool portal = fromPortal();
    QString text;
    if (outcome == QLatin1String("sent")) {
        text = portal ? tr("Request sent to %1. If they do not use Portal yet, it waits for them.").arg(name)
                      : tr("Request sent to %1. They show up in your list once they accept.").arg(name);
        m_addEdit->clear();
    } else if (outcome == QLatin1String("already")) {
        text = tr("You and %1 are already friends.").arg(name);
    } else if (outcome == QLatin1String("pending")) {
        text = tr("You already asked %1. Waiting for them to accept.").arg(name);
    } else if (outcome == QLatin1String("incoming")) {
        text = tr("%1 already sent you a request. Double-click it above to accept.").arg(name);
    } else if (outcome == QLatin1String("self")) {
        text = tr("That is your own account.");
    } else if (outcome == QLatin1String("limited")) {
        text = !detail.isEmpty() ? detail : tr("That was a lot of requests in a short time. Try %1 again later.").arg(name);
    } else if (outcome == QLatin1String("notFound")) {
        text = portal ? tr("Minecraft has no player called \"%1\". Check the spelling.").arg(name)
                      : tr("Nobody on Modrinth is called \"%1\". Check the spelling.").arg(name);
    } else if (outcome == QLatin1String("invalid")) {
        text = portal ? tr("That is not a Minecraft name. They have up to 16 letters, numbers and underscores.") : tr("That is not a Modrinth username.");
    } else if (outcome == QLatin1String("said")) {
        text = detail;
    } else {
        text = portal ? tr("Could not reach Portal. Try again in a moment.") : tr("Could not reach Modrinth. Try again in a moment.");
    }
    m_addAnswer->setText(text);
    m_addAnswer->show();
}

void FriendsPanel::addSoon(const QString& name)
{
    m_addEdit->setText(name);
    m_addEdit->setFocus();
}

void FriendsPanel::joinFriend(const QString& userId)
{
    m_friends->join(userId);
}

void FriendsPanel::itemDoubleClicked(QTreeWidgetItem* item, int)
{
    const QString userId = item ? item->data(0, UserIdRole).toString() : QString();
    if (userId.isEmpty())
        return;
    const QString kind = item->data(0, KindRole).toString();
    if (kind == QLatin1String("request")) {
        m_friends->accept(userId);
        return;
    }
    if (kind != QLatin1String("friend"))
        return;
    const QVariantMap person = m_friends->byId(userId).toMap();
    if (m_friends->canJoin(person))
        joinFriend(userId);
    else
        openProfile(person);
}

void FriendsPanel::openProfile(const QVariantMap& person)
{
    if (!fromPortal()) {
        DesktopServices::openUrl(QUrl(QStringLiteral("https://modrinth.com/user/") + QString::fromUtf8(QUrl::toPercentEncoding(word(person, "name")))));
        return;
    }
    Portal::PeopleBackend::of(m_backend)->open(word(person, "userId"), word(person, "name"));
}

void FriendsPanel::fillOptions()
{
    m_options->clear();
    const auto open = [this](const QString& page, const QVariantMap& args = {}) {
        return [this, page, args] { m_backend->openPage(page, args); };
    };
    auto* people = Portal::PeopleBackend::of(m_backend);
    m_options->addAction(tr("Find a player..."), this, open(QStringLiteral("players")));
    if (people->available())
        m_options->addAction(tr("Your profile"), this, [people] { people->open(people->myId(), people->myName()); });
    m_options->addSeparator();
    if (m_together->available())
        m_options->addAction(tr("Portal account settings..."), this, open(QStringLiteral("settings"), { { "section", "portal" } }));
    if (!m_friends->packsSignedIn()) {
        m_options->addAction(tr("Sign in to Modrinth..."), this, [this] { ModrinthSignIn::prompt(this); });
        return;
    }
    auto* presence = m_options->addAction(tr("Show my Modrinth friends what I'm playing"));
    presence->setCheckable(true);
    presence->setChecked(APPLICATION->settings()->get("ShowWhatIPlay").toBool());
    connect(presence, &QAction::toggled, this, [](bool checked) {
        APPLICATION->settings()->set("ShowWhatIPlay", checked);
        ModrinthFriends::get()->presenceSettingChanged();
    });
    m_options->addAction(tr("Sign out of Modrinth"), this, [this] {
        if (ask(this, tr("Sign out of Modrinth?"), tr("Shared packs stop syncing and your Modrinth friends go away until you sign in again."), tr("Sign out")))
            m_friends->signOut();
    });
}

void FriendsPanel::showContextMenu(const QPoint& pos)
{
    const auto* item = m_tree->itemAt(pos);
    const QString userId = item ? item->data(0, UserIdRole).toString() : QString();
    if (userId.isEmpty())
        return;
    const QString kind = item->data(0, KindRole).toString();
    QMenu menu(this);
    if (kind == QLatin1String("request")) {
        menu.addAction(tr("Accept request"), this, [this, userId] { m_friends->accept(userId); });
        menu.addAction(tr("Decline request"), this, [this, userId] { m_friends->decline(userId); });
    } else if (kind == QLatin1String("sent")) {
        menu.addAction(tr("Cancel request"), this, [this, userId] { m_friends->cancelRequest(userId); });
    } else {
        fillFriendMenu(menu, m_friends->byId(userId).toMap());
    }
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

void FriendsPanel::fillFriendMenu(QMenu& menu, const QVariantMap& person)
{
    const QString userId = word(person, "userId");
    const QString name = word(person, "name");
    // They were taken off the list while the pointer was on its way.
    if (userId.isEmpty())
        return;
    const bool portal = fromPortal();
    const bool online = word(person, "presence") != QLatin1String("offline");

    if (m_friends->canJoin(person)) {
        const QString world = word(person, "world");
        const QString local = instanceName(word(person, "instanceId"));
        const QString text = world == QLatin1String("open")  ? tr("Join their world")
                             : world == QLatin1String("ask") ? tr("Ask to join their world")
                             : !local.isEmpty()              ? tr("Play \"%1\" with them").arg(menuText(local))
                                                             : tr("Get \"%1\" and play along").arg(menuText(word(person, "playing")));
        menu.setDefaultAction(menu.addAction(text, this, [this, userId] { joinFriend(userId); }));
        menu.addSeparator();
    }
    menu.addAction(portal ? tr("View profile") : tr("Modrinth profile"), this, [this, person] { openProfile(person); });
    if (m_chat->on() && portal) {
        auto* write = menu.addAction(tr("Message"), this, [this, userId] { m_chat->open(userId); });
        // They may use a version from before messages, for one.
        write->setEnabled(m_chat->standing(userId) == QLatin1String("yes") || m_chat->unreadFrom(userId) > 0);
        if (!write->isEnabled())
            write->setToolTip(m_chat->standingWords(userId));
        menu.setToolTipsVisible(true);
    }
    auto* notes = qobject_cast<Portal::FriendNotes*>(m_friends->property("notes").value<QObject*>());
    if (notes) {
        const bool favorite = person.value(QStringLiteral("favorite")).toBool();
        menu.addAction(favorite ? tr("Remove from favorites") : tr("Add to favorites"), this, [notes, userId, favorite] { notes->setFavorite(userId, !favorite); });
        menu.addAction(tr("Name and labels..."), this, [this, person] { editNotes(person); });
        if (portal) {
            const bool bell = person.value(QStringLiteral("bell")).toBool();
            menu.addAction(bell ? tr("Stop telling me about their world") : tr("Tell me when I can join their world"), this, [this, notes, userId, name, bell] {
                notes->setBell(userId, !bell);
                if (!bell)
                    emit said(QStringLiteral("info"), tr("You'll be told when you can join %1's world").arg(name), tr("Not while you're in a game yourself."), {}, {});
            });
        }
    }
    menu.addSeparator();
    addInviteMenu(menu, person);
    if (portal && m_together->hosting() && online)
        menu.addAction(tr("Invite to your world"), this, [this, userId, name] { m_together->inviteToWorld(userId, name); });
    menu.addSeparator();
    if (portal)
        menu.addAction(tr("Block..."), this, [this, userId, name] {
            if (ask(this, tr("Block %1?").arg(name),
                    tr("They're removed from your friends list and can't send you requests, see when you're online or ask to join your world. They aren't told. "
                       "You can undo it in Settings, under Portal Account."),
                    tr("Block")))
                m_together->block(userId, name);
        });
    menu.addAction(tr("Remove friend..."), this, [this, userId, name] {
        if (ask(this, tr("Remove %1 from your friends?").arg(name),
                tr("You stop seeing each other online. Packs you share with them stay shared. You can undo this in the message that appears."), tr("Remove")))
            m_friends->remove(userId);
    });
}

// Straight into a pack you own, without the detour through its sharing page.
void FriendsPanel::addInviteMenu(QMenu& menu, const QVariantMap& person)
{
    const QString userId = word(person, "userId");
    const QString name = word(person, "name");
    auto* packs = menu.addMenu(tr("Invite to a pack"));
    const auto has = [&userId](const QVariantList& people) {
        return std::any_of(people.begin(), people.end(), [&userId](const QVariant& one) { return word(one.toMap(), "userId") == userId; });
    };
    for (const QVariant& one : m_sharing->packs()) {
        auto* pack = qobject_cast<Portal::SharedPack*>(one.value<QObject*>());
        if (!pack || pack->role() != QLatin1String("owner"))
            continue;
        const bool joined = has(pack->members());
        const bool invited = has(pack->pending());
        const QString packId = pack->packId();
        QString label = menuText(pack->name());
        if (joined)
            label = tr("%1 (joined)").arg(label);
        else if (invited)
            label = tr("%1 (invited)").arg(label);
        auto* go = packs->addAction(label, this, [this, packId, userId, name] {
            auto* there = qobject_cast<Portal::SharedPack*>(m_sharing->byId(packId));
            if (!there)
                return;
            if (const QString server = m_sharing->privateServerIn(there);
                !server.isEmpty() && !ask(this, tr("Share \"%1\" too?").arg(server),
                                          tr("You keep that server private, but the pack as it was last sent still has it in its server list. Send an update first to leave it out."),
                                          tr("Invite anyway")))
                return;
            m_sharing->invite(there, { userId });
            emit said(QStringLiteral("success"), tr("Invited %1 to %2").arg(name, there->name()),
                      fromPortal() ? tr("They'll see it in Portal the next time they're online.") : tr("They get a notification on Modrinth."), {}, {});
        });
        go->setEnabled(!joined && !invited);
    }
    if (packs->isEmpty())
        packs->addAction(tr("You are not sharing a pack yet"))->setEnabled(false);
}

void FriendsPanel::editNotes(const QVariantMap& person)
{
    auto* notes = qobject_cast<Portal::FriendNotes*>(m_friends->property("notes").value<QObject*>());
    if (!notes)
        return;
    const QString userId = word(person, "userId");
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Name and labels for %1").arg(word(person, "name")));
    auto* column = new QVBoxLayout(&dialog);
    auto* about = new QLabel(tr("Only you see these."), &dialog);
    column->addWidget(about);
    auto* form = new QFormLayout;
    auto* nick = new QLineEdit(word(person, "nick"), &dialog);
    nick->setMaxLength(Portal::FriendNotes::kNameLength);
    nick->setPlaceholderText(word(person, "name"));
    auto* labels = new QLineEdit(person.value(QStringLiteral("labels")).toStringList().join(QStringLiteral(", ")), &dialog);
    labels->setPlaceholderText(tr("school, skyblock"));
    form->addRow(tr("&Name:"), nick);
    form->addRow(tr("&Labels:"), labels);
    column->addLayout(form);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    column->addWidget(buttons);
    dialog.resize(380, dialog.sizeHint().height());
    if (dialog.exec() != QDialog::Accepted)
        return;
    QStringList kept;
    for (const QString& one : labels->text().split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        if (const QString label = one.trimmed(); !label.isEmpty() && !kept.contains(label, Qt::CaseInsensitive))
            kept.append(label);
    }
    notes->setNick(userId, nick->text());
    notes->setLabels(userId, kept.mid(0, Portal::FriendNotes::kLabelsEach));
}
