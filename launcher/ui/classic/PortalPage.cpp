// SPDX-License-Identifier: GPL-3.0-only
#include "PortalPage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>

#include "ClassicWords.h"
#include "ui/dialogs/ModrinthSignInDialog.h"
#include "ui/shell/ChatBackend.h"
#include "ui/shell/FriendsBackend.h"
#include "ui/shell/PeopleBackend.h"
#include "ui/shell/ShellWindow.h"
#include "ui/shell/TogetherBackend.h"

using namespace Classic;

namespace {
QLabel* words(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    return label;
}

bool sure(QWidget* parent, const QString& title, const QString& text, const QString& yes)
{
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::Cancel, parent);
    box.setTextFormat(Qt::PlainText);
    auto* go = box.addButton(yes, QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    return box.clickedButton() == go;
}

void set(QCheckBox* box, bool on, bool enabled)
{
    const QSignalBlocker still(box);
    box->setChecked(on);
    box->setEnabled(enabled);
}

// The parts of a profile, in the order the new window has them. `late` ones are off until they are chosen; `open` is
// whether everyone may have it at all.
struct Part {
    const char* key;
    const char* name;
    bool late;
    bool open;
};
const Part PARTS[] = {
    { "words", QT_TRANSLATE_NOOP("PortalPage", "Description:"), false, true },
    { "name", QT_TRANSLATE_NOOP("PortalPage", "Nickname and pronouns:"), false, true },
    { "place", QT_TRANSLATE_NOOP("PortalPage", "Location:"), false, true },
    { "links", QT_TRANSLATE_NOOP("PortalPage", "Links:"), false, true },
    { "hours", QT_TRANSLATE_NOOP("PortalPage", "Hours of Minecraft:"), false, true },
    { "stats", QT_TRANSLATE_NOOP("PortalPage", "Statistics:"), false, true },
    { "packs", QT_TRANSLATE_NOOP("PortalPage", "Packs you play:"), false, true },
    { "guests", QT_TRANSLATE_NOOP("PortalPage", "Comments:"), true, false },
    { "friends", QT_TRANSLATE_NOOP("PortalPage", "Friends:"), false, true },
    { "followers", QT_TRANSLATE_NOOP("PortalPage", "Followers:"), true, true },
    { "following", QT_TRANSLATE_NOOP("PortalPage", "You in lists of followers:"), true, true },
    { "joined", QT_TRANSLATE_NOOP("PortalPage", "When you joined:"), false, true },
};
}  // namespace

PortalPage::PortalPage(QWidget* parent) : QWidget(parent), m_backend(Portal::Window::active())
{
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    if (!shouldDisplay())
        return;
    m_together = Portal::Together::of(m_backend);
    m_people = Portal::PeopleBackend::of(m_backend);
    m_chat = Portal::ChatBackend::of(m_backend);
    m_friends = Portal::Friends::forWindow(m_backend);

    auto* tabs = new QTabWidget(this);
    tabs->addTab(makeAccount(), tr("Account"));
    m_profileTab = makeProfile();
    tabs->addTab(m_profileTab, tr("Profile"));
    m_friendsTab = makeFriends();
    tabs->addTab(m_friendsTab, tr("Friends"));
    m_privacyTab = makePrivacy();
    tabs->addTab(m_privacyTab, tr("Privacy"));
    column->addWidget(tabs);

    connect(m_together, &Portal::Together::accountChanged, this, &PortalPage::fill);
    connect(m_together, &Portal::Together::peopleChanged, this, &PortalPage::fill);
    connect(m_together, &Portal::Together::worldChanged, this, &PortalPage::fill);
    connect(m_together, &Portal::Together::bringingChanged, this, &PortalPage::fill);
    connect(m_friends, &Portal::Friends::packSessionChanged, this, &PortalPage::fill);
    connect(m_chat, &Portal::ChatBackend::stateChanged, this, &PortalPage::fill);
    connect(m_people, &Portal::PeopleBackend::mineChanged, this, &PortalPage::fillProfile);
    connect(m_people, &Portal::PeopleBackend::lifeChanged, this, &PortalPage::fillProfile);
    fill();
}

bool PortalPage::shouldDisplay() const
{
    return m_backend && m_backend->behindClassic();
}

void PortalPage::openedImpl()
{
    if (m_people && m_people->available())
        m_people->loadMine();
}

QWidget* PortalPage::makeAccount()
{
    auto* page = new QWidget(this);
    auto* column = new QVBoxLayout(page);
    auto* portal = new QGroupBox(tr("Portal account"), page);
    auto* portalColumn = new QVBoxLayout(portal);
    m_use = new QCheckBox(tr("&Use a Portal account"), portal);
    portalColumn->addWidget(m_use);
    portalColumn->addWidget(words(tr("Friends can find you by your Minecraft name, and your settings and saved instances are available on your other PCs. Portal stores your name, your ID and, unless you "
                                     "turn them off under Privacy, your play statistics, which Portal's admin can see. Your Microsoft sign-in never leaves this PC. When this is off, nothing about you is "
                                     "sent and friends see you as offline."),
                                  portal));
    auto* stateRow = new QHBoxLayout;
    m_state = words({}, portal);
    QFont bold = m_state->font();
    bold.setBold(true);
    m_state->setFont(bold);
    m_retry = new QPushButton(tr("Try again"), portal);
    stateRow->addWidget(m_state, 1);
    stateRow->addWidget(m_retry);
    portalColumn->addLayout(stateRow);
    auto* row = new QHBoxLayout;
    m_website = new QPushButton(tr("Open on the &website"), portal);
    m_elsewhere = new QPushButton(tr("Sign out on &other PCs"), portal);
    m_delete = new QPushButton(tr("&Delete account..."), portal);
    row->addWidget(m_website);
    row->addWidget(m_elsewhere);
    row->addWidget(m_delete);
    row->addStretch(1);
    portalColumn->addLayout(row);
    column->addWidget(portal);

    auto* modrinth = new QGroupBox(tr("Modrinth"), page);
    auto* modrinthColumn = new QVBoxLayout(modrinth);
    modrinthColumn->addWidget(words(tr("Sharing packs with friends uses Modrinth."), modrinth));
    auto* modrinthRow = new QHBoxLayout;
    m_modrinth = words({}, modrinth);
    m_modrinthButton = new QPushButton(modrinth);
    modrinthRow->addWidget(m_modrinth, 1);
    modrinthRow->addWidget(m_modrinthButton);
    modrinthColumn->addLayout(modrinthRow);
    column->addWidget(modrinth);
    column->addStretch(1);

    connect(m_use, &QCheckBox::toggled, this, [this](bool on) { m_together->setEnabled(on); });
    connect(m_retry, &QPushButton::clicked, m_together, &Portal::Together::retry);
    connect(m_website, &QPushButton::clicked, m_together, &Portal::Together::openWebsite);
    connect(m_elsewhere, &QPushButton::clicked, m_together, &Portal::Together::signOutOthers);
    connect(m_delete, &QPushButton::clicked, this, &PortalPage::removeAccount);
    connect(m_modrinthButton, &QPushButton::clicked, this, [this] {
        if (m_friends->signingIn())
            m_friends->cancelSignIn();
        else if (!m_friends->packsSignedIn())
            ModrinthSignIn::prompt(this);
        else if (sure(this, tr("Sign out of Modrinth?"), tr("Shared packs stop syncing until you sign in again."), tr("Sign out")))
            m_friends->signOut();
    });
    return page;
}

QWidget* PortalPage::makeProfile()
{
    auto* page = new QWidget(this);
    auto* column = new QVBoxLayout(page);
    m_tell = new QWidget(page);
    auto* tellRow = new QHBoxLayout(m_tell);
    tellRow->setContentsMargins(0, 0, 0, 0);
    auto* show = new QPushButton(tr("Show my profile"), m_tell);
    tellRow->addWidget(words(tr("Nobody can see your profile yet, only your names, badges, skins and capes. Choose who can, then select Show my profile."), m_tell), 1);
    tellRow->addWidget(show);
    column->addWidget(m_tell);
    connect(show, &QPushButton::clicked, m_people, &Portal::PeopleBackend::toldWhoSees);

    auto* seen = new QGroupBox(tr("Who sees your profile"), page);
    auto* form = new QFormLayout(seen);
    for (const Part& part : PARTS) {
        auto* box = new QComboBox(seen);
        if (part.open)
            box->addItem(tr("Everyone"), QStringLiteral("everyone"));
        box->addItem(tr("Friends only"), QStringLiteral("friends"));
        box->addItem(tr("Only you"), QStringLiteral("nobody"));
        form->addRow(tr(part.name), box);
        const QString key = QLatin1String(part.key);
        m_parts.insert(key, box);
        connect(box, &QComboBox::activated, this, [this, key, box] { setAudience(key, box->currentData().toString(), box); });
    }
    column->addWidget(seen);
    column->addWidget(words(tr("Your Minecraft name, badges, skins and capes always show."), page));
    column->addStretch(1);
    return page;
}

QWidget* PortalPage::makeFriends()
{
    auto* page = new QWidget(this);
    auto* column = new QVBoxLayout(page);
    auto* people = new QGroupBox(tr("Friends"), page);
    auto* peopleColumn = new QVBoxLayout(people);
    m_requests = new QCheckBox(tr("Others can send me friend &requests"), people);
    m_presence = new QCheckBox(tr("Let friends see when I'm &online and what I play"), people);
    m_messages = new QCheckBox(tr("Friends can write me &messages"), people);
    peopleColumn->addWidget(m_requests);
    peopleColumn->addWidget(m_presence);
    peopleColumn->addWidget(m_messages);
    column->addWidget(people);

    auto* world = new QGroupBox(tr("Your world"), page);
    auto* worldColumn = new QVBoxLayout(world);
    auto* worldRow = new QHBoxLayout;
    auto* label = new QLabel(tr("&Who can join the world you play:"), world);
    m_world = new QComboBox(world);
    m_world->addItem(tr("Nobody"), QStringLiteral("off"));
    m_world->addItem(tr("Friends, once I accept"), QStringLiteral("ask"));
    m_world->addItem(tr("Friends, without asking"), QStringLiteral("friends"));
    label->setBuddy(m_world);
    worldRow->addWidget(label);
    worldRow->addWidget(m_world);
    worldRow->addStretch(1);
    worldColumn->addLayout(worldRow);
    worldColumn->addWidget(words(tr("A friend who joins connects straight to this PC, so the two of you can see each other's internet address. Minecraft still checks that they own the game."), world));
    column->addWidget(world);

    auto* blocked = new QGroupBox(tr("Blocked players"), page);
    auto* blockedColumn = new QVBoxLayout(blocked);
    m_blocked = new QListWidget(blocked);
    m_unblock = new QPushButton(tr("U&nblock"), blocked);
    blockedColumn->addWidget(m_blocked);
    blockedColumn->addWidget(m_unblock, 0, Qt::AlignLeft);
    column->addWidget(blocked, 1);

    connect(m_requests, &QCheckBox::toggled, this, [this](bool on) { m_together->setPref(QStringLiteral("requests"), on ? QStringLiteral("everyone") : QStringLiteral("nobody")); });
    connect(m_presence, &QCheckBox::toggled, this, [this](bool on) { m_together->setPref(QStringLiteral("presence"), on ? QStringLiteral("friends") : QStringLiteral("nobody")); });
    connect(m_messages, &QCheckBox::toggled, this, [this](bool on) { m_chat->setMe(on); });
    connect(m_world, &QComboBox::activated, this, [this] { m_together->setAudience(m_world->currentData().toString()); });
    connect(m_blocked, &QListWidget::itemSelectionChanged, this, [this] { m_unblock->setEnabled(m_blocked->currentItem() != nullptr); });
    connect(m_unblock, &QPushButton::clicked, this, [this] {
        if (const auto* item = m_blocked->currentItem())
            m_together->unblock(item->data(Qt::UserRole).toString());
    });
    return page;
}

QWidget* PortalPage::makePrivacy()
{
    auto* page = new QWidget(this);
    auto* column = new QVBoxLayout(page);
    auto* sync = new QGroupBox(tr("Your other PCs"), page);
    auto* syncColumn = new QVBoxLayout(sync);
    m_keepSettings = new QCheckBox(tr("&Sync my launcher settings"), sync);
    syncColumn->addWidget(m_keepSettings);
    column->addWidget(sync);

    auto* stats = new QGroupBox(tr("Play statistics"), page);
    auto* statsColumn = new QVBoxLayout(stats);
    m_stats = new QCheckBox(tr("&Keep my play statistics with my account"), stats);
    m_forget = new QPushButton(tr("&Remove my statistics..."), stats);
    statsColumn->addWidget(m_stats);
    statsColumn->addWidget(words(tr("On by default with a Portal account. Saves each session to your account: when and how long, the pack and its mods, how long it took to start, the public servers you joined and the friends you played with, and Minecraft's own counts such as blocks mined and advancements earned. Never world names, seeds, coordinates or chat. The hours and numbers on your profile come from this, and Portal's admin can see it. Turning it off stops the recording, and Remove deletes what was saved."),
                                 stats));
    statsColumn->addWidget(m_forget, 0, Qt::AlignLeft);
    column->addWidget(stats);

    auto* better = new QGroupBox(tr("Making Portal better"), page);
    auto* betterColumn = new QVBoxLayout(better);
    m_help = new QCheckBox(tr("&Help make Portal better"), better);
    m_names = new QCheckBox(tr("&Name my processor and graphics card"), better);
    betterColumn->addWidget(m_help);
    betterColumn->addWidget(words(tr("On unless you turn it off. Sends how often you use Portal's features, where in Discover you installed something, how often a search found nothing (never what you searched for), what kind of PC you have (system, memory and how much the game gets, processor cores, graphics brand, screens, Java, Portal's version and your country), when you first had an instance, pressed Play and got into a game, how each start of the game went, how long it took and what stopped it, the frame rate, how many mods there were, which pack it was while you keep play statistics, installs, updates, imports, sign-ins and joining friends that failed and why, whether the PC or Portal shut down while you played, whether a server's statistics were counted, how each session ended, and when a game crashes, when it was, what kind of crash it was, the Minecraft version and loader, the exit code, the mod that caused it and whether Fix it worked. Portal's admin can see it. Never files, logs or chat. This is separate from your play statistics. Turning it off stops the sending and deletes what was sent before."),
                                  better));
    m_names->setToolTip(tr("Adds the names of your processor and graphics cards, such as AMD Ryzen 7 5800X, and which card the game ran on, so trouble with one kind of hardware can be found. Never a serial number, or the name of your PC or of you. Turning it off removes the names that were sent."));
    betterColumn->addWidget(m_names);
    column->addWidget(better);
    column->addStretch(1);

    connect(m_keepSettings, &QCheckBox::toggled, this, [this](bool on) { m_together->setKeepSettings(on); });
    connect(m_stats, &QCheckBox::toggled, this, [this](bool on) { m_together->setPref(QStringLiteral("stats"), on); });
    connect(m_forget, &QPushButton::clicked, this, [this] {
        if (sure(this, tr("Remove your play statistics?"),
                 tr("This deletes every session, all world and server counts, and what Help make Portal better sent from your account. This can't be undone. Your worlds and the play time shown on this PC stay."),
                 tr("Remove")))
            m_together->forgetStats();
    });
    connect(m_help, &QCheckBox::toggled, this, [this](bool on) {
        m_together->helpTold();  // what is sent is read right here
        m_together->answerHelp(on, false);
    });
    connect(m_names, &QCheckBox::toggled, this, [this](bool on) { m_together->answerNames(on); });
    return page;
}

void PortalPage::fill()
{
    const QString step = m_together->state();
    const bool on = m_together->signedIn();
    const bool there = m_together->available();
    set(m_use, m_together->enabled(), there);
    m_state->setText(!there                                   ? tr("This version of Portal has no accounts.")
                     : step == QLatin1String("noAccount")     ? tr("Add a Minecraft account first, under Accounts.")
                     : step == QLatin1String("connecting")    ? tr("Connecting...")
                     : step == QLatin1String("failed")        ? (m_together->accountStale()          ? tr("Your Minecraft sign-in expired. Sign in again under Accounts and Portal reconnects.")
                                                                 : m_together->problem().isEmpty() ? tr("Portal could not be reached.")
                                                                                                   : m_together->problem())
                     : on && m_together->online()             ? tr("Signed in as %1.").arg(m_together->name())
                     : on                                     ? tr("Signed in as %1. Reconnecting, so friends see you as offline for now.").arg(m_together->name())
                                                              : QString());
    m_state->setVisible(!m_state->text().isEmpty());
    m_retry->setVisible(step == QLatin1String("failed") && !m_together->accountStale());
    for (QPushButton* button : { m_website, m_elsewhere, m_delete })
        button->setEnabled(on);

    const bool modrinth = m_friends->packsSignedIn();
    m_modrinth->setText(m_friends->signingIn() ? tr("Finish signing in in your browser.")
                        : modrinth             ? tr("Signed in as %1.").arg(word(m_friends->packsMe(), "name"))
                                               : tr("Not signed in."));
    m_modrinthButton->setText(m_friends->signingIn() ? tr("Cancel") : modrinth ? tr("Sign out") : tr("Sign in..."));

    const QVariantMap prefs = m_together->prefs();
    set(m_requests, word(prefs, "requests") != QLatin1String("nobody"), on);
    set(m_presence, word(prefs, "presence") != QLatin1String("nobody"), on);
    set(m_messages, m_chat->me() == QLatin1String("friends"), on && m_chat->me() != QLatin1String("muted"));
    m_messages->setVisible(m_chat->on());
    m_world->setCurrentIndex(std::max(0, m_world->findData(m_together->audience())));
    m_world->setEnabled(on);
    m_blocked->clear();
    for (const QVariant& value : m_together->blocked()) {
        const QVariantMap one = value.toMap();
        auto* item = new QListWidgetItem(word(one, "name"), m_blocked);
        item->setData(Qt::UserRole, word(one, "userId"));
    }
    m_blocked->setEnabled(m_blocked->count() > 0);
    m_unblock->setEnabled(false);

    set(m_keepSettings, m_together->keepSettings(), on);
    set(m_stats, on && prefs.value(QStringLiteral("stats"), true).toBool(), on);
    m_forget->setEnabled(on);
    const bool helping = on && m_together->helpAnswer() == QLatin1String("yes");
    set(m_help, helping, on);
    set(m_names, helping && m_together->namesAnswer() == QLatin1String("yes"), helping);
    fillProfile();
}

void PortalPage::fillProfile()
{
    const QVariantMap mine = m_people->mine();
    const QVariantMap who = mine.value(QStringLiteral("who")).toMap();
    m_tell->setVisible(m_people->life().value(QStringLiteral("tell")).toBool());
    for (const Part& part : PARTS) {
        auto* box = m_parts.value(QLatin1String(part.key));
        const QString now = word(who, part.key);
        box->setCurrentIndex(std::max(0, box->findData(!now.isEmpty() ? now : part.late ? QStringLiteral("nobody") : QStringLiteral("friends"))));
        box->setEnabled(m_together->signedIn() && word(mine, "state") == QLatin1String("ready"));
    }
}

void PortalPage::setAudience(const QString& part, const QString& who, QComboBox* box)
{
    if (word(m_people->mine().value(QStringLiteral("who")).toMap(), qPrintable(part)) == who)
        return;
    const auto* label = qobject_cast<QFormLayout*>(box->parentWidget()->layout())->labelForField(box);
    const QString name = qobject_cast<const QLabel*>(label)->text().remove(QLatin1Char(':'));
    if (who == QLatin1String("everyone") &&
        !sure(this, tr("Show it to everyone?"),
              tr("%1: everyone with a Portal account will be able to see it, including people you don't know. You can change this back at any time, but people may already have seen it.").arg(name),
              tr("Show to everyone"))) {
        fillProfile();
        return;
    }
    m_people->change({ { QStringLiteral("who"), QVariantMap{ { part, who } } } });
}

void PortalPage::removeAccount()
{
    bool ok = false;
    const QString typed = QInputDialog::getText(this, tr("Delete your Portal account?"),
                                                tr("Your friends list, what you saved to the account and your statistics are deleted from Portal. This can't be undone.\nNothing is deleted from this PC, and "
                                                   "your Minecraft account isn't affected.\n\nType %1 to delete it:")
                                                    .arg(m_together->name()),
                                                QLineEdit::Normal, {}, &ok);
    if (!ok)
        return;
    if (typed.trimmed().compare(m_together->name(), Qt::CaseInsensitive) == 0)
        m_together->deleteAccount(typed);
    else
        QMessageBox::information(this, tr("Nothing was deleted"), tr("That is not the name of this account."));
}
