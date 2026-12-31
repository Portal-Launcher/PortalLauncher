// SPDX-License-Identifier: GPL-3.0-only
#include "ProfileDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

#include "ClassicWords.h"
#include "DesktopServices.h"
#include "ui/shell/ChatBackend.h"
#include "ui/shell/FriendsBackend.h"
#include "ui/shell/FriendsPlayers.h"
#include "ui/shell/PeopleBackend.h"
#include "ui/shell/ShellWindow.h"
#include "ui/shell/TogetherBackend.h"

using namespace Classic;

namespace {
constexpr int FACE = 48;
constexpr int LONGEST_COMMENT = 280;

struct Counted {
    const char* key;
    const char* name;
    bool length;  // in centimetres
};
const Counted COUNTS[] = {
    { "mined", QT_TRANSLATE_NOOP("ProfileDialog", "Blocks mined"), false },     { "placed", QT_TRANSLATE_NOOP("ProfileDialog", "Blocks placed"), false },
    { "crafted", QT_TRANSLATE_NOOP("ProfileDialog", "Items crafted"), false },  { "enchanted", QT_TRANSLATE_NOOP("ProfileDialog", "Items enchanted"), false },
    { "walked", QT_TRANSLATE_NOOP("ProfileDialog", "Walked"), true },           { "flown", QT_TRANSLATE_NOOP("ProfileDialog", "Flown with elytra"), true },
    { "sailed", QT_TRANSLATE_NOOP("ProfileDialog", "Traveled by boat"), true }, { "ridden", QT_TRANSLATE_NOOP("ProfileDialog", "Ridden"), true },
    { "swum", QT_TRANSLATE_NOOP("ProfileDialog", "Swum"), true },               { "jumped", QT_TRANSLATE_NOOP("ProfileDialog", "Jumps"), false },
    { "killed", QT_TRANSLATE_NOOP("ProfileDialog", "Monsters killed"), false }, { "raids", QT_TRANSLATE_NOOP("ProfileDialog", "Raids won"), false },
    { "fished", QT_TRANSLATE_NOOP("ProfileDialog", "Fish caught"), false },     { "bred", QT_TRANSLATE_NOOP("ProfileDialog", "Animals bred"), false },
    { "traded", QT_TRANSLATE_NOOP("ProfileDialog", "Villager trades"), false }, { "slept", QT_TRANSLATE_NOOP("ProfileDialog", "Nights slept"), false },
    { "advancements", QT_TRANSLATE_NOOP("ProfileDialog", "Advancements"), false }, { "deaths", QT_TRANSLATE_NOOP("ProfileDialog", "Deaths"), false },
};

// What each badge is called and what it is for: as in people/PeopleWords.js.
QString badgeName(const QVariantMap& badge)
{
    const QString id = word(badge, "id");
    const int years = badge.value(QStringLiteral("n")).toInt();
    return id == QLatin1String("staff")       ? ProfileDialog::tr("Portal staff")
           : id == QLatin1String("early")     ? ProfileDialog::tr("Early supporter")
           : id == QLatin1String("years")     ? ProfileDialog::tr("%n year(s) on Portal", "", std::max(1, years))
           : id == QLatin1String("creator")   ? ProfileDialog::tr("Creator")
           : id == QLatin1String("christmas") ? ProfileDialog::tr("Christmas")
           : id == QLatin1String("maker")     ? ProfileDialog::tr("Contributor")
           : id == QLatin1String("guide")     ? ProfileDialog::tr("Curator")
           : id == QLatin1String("bugs")      ? ProfileDialog::tr("Bug hunter")
           : id == QLatin1String("words")     ? ProfileDialog::tr("Translator")
           : id == QLatin1String("tester")    ? ProfileDialog::tr("Tester")
           : id == QLatin1String("lock")      ? ProfileDialog::tr("Locksmith")
                                              : ProfileDialog::tr("A badge");
}

// Every address is put together here, so a profile can never send anybody to a place of its owner's choosing (people/PeopleLinks.js).
struct Site {
    const char* key;
    const char* name;
    bool byRef;
    const char* is;
    const char* at;
};
const Site SITES[] = {
    { "youtube", "YouTube", true, "^UC[\\w-]{22}$", "https://www.youtube.com/channel/%1" },
    { "twitch", "Twitch", false, "^\\w{3,25}$", "https://www.twitch.tv/%1" },
    { "tiktok", "TikTok", false, "^[\\w.]{2,24}$", "https://www.tiktok.com/@%1" },
    { "instagram", "Instagram", false, "^[\\w.]{1,30}$", "https://www.instagram.com/%1/" },
    { "x", "X", true, "^\\d{1,25}$", "https://x.com/i/user/%1" },
    { "bluesky", "Bluesky", true, "^did:(plc|web):[\\w.-]{1,100}$", "https://bsky.app/profile/%1" },
    { "discord", "Discord", true, "^\\d{15,21}$", "https://discord.com/users/%1" },
    { "github", "GitHub", false, "^[a-zA-Z0-9-]{1,39}$", "https://github.com/%1" },
    { "modrinth", "Modrinth", true, "^\\w{1,16}$", "https://modrinth.com/user/%1" },
};

QString linkHtml(const QVariantMap& link)
{
    const QString name = word(link, "name");
    if (word(link, "ref").isEmpty() || name.isEmpty())
        return {};
    for (const Site& site : SITES) {
        if (word(link, "site") != QLatin1String(site.key))
            continue;
        const QString page = site.byRef ? word(link, "ref") : name;
        const QString said = QStringLiteral("%1: %2").arg(QLatin1String(site.name), name.toHtmlEscaped());
        if (!QRegularExpression(QLatin1String(site.is)).match(page).hasMatch())
            return said;
        return QStringLiteral("%1: <a href=\"%3\">%2</a>").arg(QLatin1String(site.name), name.toHtmlEscaped(), QString::fromLatin1(site.at).arg(page));
    }
    return {};
}

QString lines(const QString& text)
{
    return text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
}
// A value that may be one word or an object with the words in it.
QString plainOf(const QVariant& value)
{
    return value.typeId() == QMetaType::QVariantMap ? word(value.toMap(), "text") : value.toString();
}
}  // namespace

ProfileDialog::ProfileDialog(Portal::Window* backend, const QString& id, const QString& name, QWidget* parent)
    : QDialog(parent), m_backend(backend), m_people(Portal::PeopleBackend::of(backend)), m_id(QString(id).remove(QLatin1Char('-')).toLower()), m_name(name)
{
    m_own = m_id == m_people->myId();
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowIcon(QIcon::fromTheme("accounts"));
    auto* column = new QVBoxLayout(this);

    auto* head = new QHBoxLayout;
    m_face = new QLabel(this);
    m_face->setFixedSize(FACE, FACE);
    head->addWidget(m_face, 0, Qt::AlignTop);
    auto* words = new QVBoxLayout;
    m_title = new QLabel(this);
    m_title->setTextFormat(Qt::PlainText);
    m_title->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont big = m_title->font();
    big.setBold(true);
    big.setPointSizeF(big.pointSizeF() * 1.4);
    m_title->setFont(big);
    m_under = new QLabel(this);
    m_under->setTextFormat(Qt::PlainText);
    m_under->setWordWrap(true);
    words->addWidget(m_title);
    words->addWidget(m_under);
    head->addLayout(words, 1);
    column->addLayout(head);
    m_state = new QLabel(this);
    m_state->setTextFormat(Qt::PlainText);
    m_state->setWordWrap(true);
    column->addWidget(m_state);

    m_tabs = new QTabWidget(this);
    m_about = new QTextBrowser(m_tabs);
    m_about->setOpenLinks(false);
    connect(m_about, &QTextBrowser::anchorClicked, this, [](const QUrl& url) { DesktopServices::openUrl(url); });
    m_tabs->addTab(m_about, tr("About"));
    const auto table = [this](const QStringList& columns) {
        auto* tree = new QTreeWidget(m_tabs);
        tree->setHeaderLabels(columns);
        tree->setRootIsDecorated(false);
        tree->setAlternatingRowColors(true);
        tree->header()->setStretchLastSection(false);
        tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tree->headerItem()->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        return tree;
    };
    m_stats = table({ tr("In Minecraft"), tr("Count") });
    m_tabs->addTab(m_stats, tr("Statistics"));
    m_packs = table({ tr("Pack"), tr("Time") });
    m_tabs->addTab(m_packs, tr("Played"));
    m_commentsTab = new QWidget(m_tabs);
    auto* commentColumn = new QVBoxLayout(m_commentsTab);
    m_comments = new QTextBrowser(m_commentsTab);
    m_comments->setOpenLinks(false);
    commentColumn->addWidget(m_comments, 1);
    auto* commentRow = new QHBoxLayout;
    m_comment = new QPlainTextEdit(m_commentsTab);
    m_comment->setTabChangesFocus(true);
    m_comment->setPlaceholderText(tr("Write a comment"));
    m_comment->setFixedHeight(m_comment->fontMetrics().lineSpacing() * 2 + 12);
    m_post = new QPushButton(tr("Post"), m_commentsTab);
    m_post->setAutoDefault(false);
    m_post->setEnabled(false);
    commentRow->addWidget(m_comment, 1);
    commentRow->addWidget(m_post, 0, Qt::AlignBottom);
    commentColumn->addLayout(commentRow);
    m_tabs->addTab(m_commentsTab, tr("Comments"));
    column->addWidget(m_tabs, 1);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_buttons->button(QDialogButtonBox::Close)->setText(tr("Close"));
    const auto button = [this](const QString& text) {
        auto* made = m_buttons->addButton(text, QDialogButtonBox::ActionRole);
        made->setAutoDefault(false);
        return made;
    };
    m_edit = button(tr("Edit description..."));
    m_friend = button(tr("Add friend"));
    m_message = button(tr("Message"));
    m_follow = button(tr("Follow"));
    m_report = button(tr("Report..."));
    auto* settings = button(tr("Who sees this..."));
    settings->setVisible(m_own);
    column->addWidget(m_buttons);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(settings, &QPushButton::clicked, this, &ProfileDialog::settingsWanted);
    connect(m_edit, &QPushButton::clicked, this, &ProfileDialog::editWords);
    connect(m_report, &QPushButton::clicked, this, &ProfileDialog::report);
    connect(m_message, &QPushButton::clicked, this, [this] { Portal::ChatBackend::of(m_backend)->open(m_id); });
    connect(m_follow, &QPushButton::clicked, this, [this] { m_people->follow(m_id, m_name, !m_shown.value(QStringLiteral("follows")).toBool()); });
    connect(m_friend, &QPushButton::clicked, this, [this] {
        auto* friends = Portal::Friends::forWindow(m_backend);
        for (const QVariant& one : friends->requests()) {
            if (word(one.toMap(), "userId") == m_id) {
                friends->accept(m_id);
                return;
            }
        }
        friends->add(m_name, m_id);
        m_friend->setEnabled(false);
    });
    connect(m_comment, &QPlainTextEdit::textChanged, this, [this] {
        const qsizetype length = m_comment->toPlainText().trimmed().size();
        m_post->setEnabled(length > 0 && length <= LONGEST_COMMENT);
    });
    connect(m_post, &QPushButton::clicked, this, [this] {
        m_post->setEnabled(false);
        m_people->writeGuest(m_id, m_comment->toPlainText().trimmed());
    });
    connect(m_comments, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        const QStringList what = url.path().split(QLatin1Char('/'));
        if (url.scheme() != QLatin1String("classic") || what.size() < 2)
            return;
        if (what.first() == QLatin1String("person")) {
            emit profileWanted(what.at(1), {});
        } else if (what.first() == QLatin1String("remove") &&
                   QMessageBox::question(this, tr("Delete this comment?"), tr("This can't be undone."), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
            m_people->removeGuest(m_id, what.at(1).toInt());
        }
    });
    connect(m_people, &Portal::PeopleBackend::guestWritten, this, [this](const QString& id) {
        if (id == m_id)
            m_comment->clear();
    });
    connect(m_people, &Portal::PeopleBackend::guestRefused, this, [this](const QString& id, const QString& message) {
        if (id != m_id)
            return;
        m_post->setEnabled(true);
        QMessageBox::warning(this, tr("Not posted"), message);
    });
    connect(m_people, &Portal::PeopleBackend::changed, this, &ProfileDialog::fill);
    connect(m_people, &Portal::PeopleBackend::accountChanged, this, &ProfileDialog::fill);
    connect(Portal::Friends::forWindow(backend), &Portal::Friends::changed, this, &ProfileDialog::fill);
    if (m_own) {
        connect(m_people, &Portal::PeopleBackend::mineChanged, this, &ProfileDialog::fill);
        m_people->loadMine();
        m_people->readGuests();
    }
    resize(560, 520);
    fill();
}

void ProfileDialog::fill()
{
    const QVariantMap answer = m_people->person(m_id);
    const QVariantMap profile = answer.value(QStringLiteral("profile")).toMap();
    m_shown = profile;
    if (const QString name = word(profile, "name"); !name.isEmpty())
        m_name = name;
    const QVariantMap person = Portal::Friends::forWindow(m_backend)->byId(m_id).toMap();
    if (m_name.isEmpty())
        m_name = word(person, "name");
    const QString shownAs = plainOf(profile.value(QStringLiteral("as")));
    const QString name = m_name.isEmpty() ? tr("Minecraft player") : m_name;
    m_title->setText(shownAs.isEmpty() || shownAs == name ? name : tr("%1 (%2)").arg(shownAs, name));
    setWindowTitle(m_own ? tr("Your profile") : tr("Profile of %1").arg(name));

    QStringList under;
    if (const QString pronouns = plainOf(profile.value(QStringLiteral("pronouns"))); !pronouns.isEmpty())
        under.append(pronouns);
    if (const QString place = plainOf(profile.value(QStringLiteral("place"))); !place.isEmpty())
        under.append(place);
    if (const QString presence = word(person, "presence"); !presence.isEmpty())
        under.append(presence == QLatin1String("offline")   ? tr("Offline")
                     : !word(person, "playing").isEmpty()   ? tr("Playing %1").arg(word(person, "playing"))
                     : presence == QLatin1String("playing") ? tr("In a game")
                                                            : tr("Online"));
    m_under->setText(under.join(QStringLiteral(", ")));
    m_under->setVisible(!under.isEmpty());

    const QPixmap face(QUrl(word(person, "avatar")).toLocalFile());
    m_face->setPixmap(face.isNull() ? QIcon::fromTheme("accounts").pixmap(FACE, FACE) : face.scaled(FACE, FACE, Qt::KeepAspectRatio, face.width() < FACE ? Qt::FastTransformation : Qt::SmoothTransformation));

    const QString state = word(answer, "state");
    const bool shown = profile.value(QStringLiteral("shown")).toBool();
    m_state->setText(state == QLatin1String("off")                       ? tr("You need a Portal account to see profiles. You can turn it on in the settings, under Portal Account.")
                     : state == QLatin1String("loading") && !shown       ? tr("Loading...")
                     : state == QLatin1String("offline")                 ? tr("Portal can't be reached right now.")
                     : state == QLatin1String("failed")                  ? (word(answer, "message").isEmpty() ? tr("The profile could not be opened.") : word(answer, "message"))
                     : state == QLatin1String("ready") && !shown && !m_own ? tr("They either don't use Portal or keep their profile private.")
                                                                         : QString());
    m_state->setVisible(!m_state->text().isEmpty());
    fillAbout(profile);

    const QVariantMap life = m_own ? m_people->life() : QVariantMap();
    const QVariantMap card = life.value(QStringLiteral("card")).toMap();
    const QVariantMap stats = card.contains(QStringLiteral("stats")) ? card.value(QStringLiteral("stats")).toMap() : profile.value(QStringLiteral("stats")).toMap();
    m_stats->clear();
    for (const Counted& one : COUNTS) {
        const double n = number(stats, one.key);
        if (n > 0)
            (new Row(m_stats, QStringList{ tr(one.name) }))->set(1, one.length ? distance(n) : count(n), n);
    }
    m_tabs->setTabVisible(m_tabs->indexOf(m_stats), m_stats->topLevelItemCount() > 0);

    m_packs->clear();
    const QVariantList packs = (card.contains(QStringLiteral("packs")) ? card : profile).value(QStringLiteral("packs")).toList();
    for (const QVariant& value : packs) {
        const QVariantMap pack = value.toMap();
        const QString title = word(m_people->pack(word(pack, "key")), "title");
        const double seconds = number(pack, "seconds");
        (new Row(m_packs, QStringList{ title.isEmpty() ? tr("Loading...") : title }))->set(1, seconds > 0 ? played(seconds) : QString(), seconds);
    }
    m_tabs->setTabVisible(m_tabs->indexOf(m_packs), !packs.isEmpty());
    fillComments(profile);
    fillButtons(profile);
}

void ProfileDialog::fillAbout(const QVariantMap& profile)
{
    QStringList parts;
    if (const QString words = plainOf(profile.value(QStringLiteral("words"))); !words.isEmpty())
        parts.append(lines(words));
    else if (m_own)
        parts.append(tr("You haven't written anything about yourself yet."));
    QStringList facts;
    const QVariantMap hours = m_own ? m_people->life() : profile.value(QStringLiteral("hours")).toMap();
    if (const double total = number(hours, "total"); total >= 3600)
        facts.append(tr("Played Minecraft for %1").arg(played(total)));
    if (const double since = number(profile, "minecraft"); since > 0)
        facts.append(tr("In Minecraft since %1").arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(since), QTimeZone::UTC).date(), QStringLiteral("MMMM yyyy"))));
    if (const double since = number(profile, "joined"); since > 0)
        facts.append(tr("On Portal since %1").arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(since), QTimeZone::UTC).date(), QStringLiteral("MMMM yyyy"))));
    const QVariantMap counts = profile.value(QStringLiteral("counts")).toMap();
    if (counts.contains(QStringLiteral("friends")))
        facts.append(tr("Friends: %1").arg(count(number(counts, "friends"))));
    if (counts.contains(QStringLiteral("followers")))
        facts.append(tr("Followers: %1").arg(count(number(counts, "followers"))));
    if (!facts.isEmpty())
        parts.append(facts.join(QStringLiteral("<br>")));
    QStringList badges;
    for (const QVariant& one : profile.value(QStringLiteral("badges")).toList())
        badges.append(badgeName(one.toMap()).toHtmlEscaped());
    if (!badges.isEmpty())
        parts.append(QStringLiteral("<b>%1</b><br>%2").arg(tr("Badges"), badges.join(QStringLiteral(", "))));
    QStringList links;
    for (const QVariant& one : profile.value(QStringLiteral("links")).toList())
        if (const QString link = linkHtml(one.toMap()); !link.isEmpty())
            links.append(link);
    if (!links.isEmpty())
        parts.append(QStringLiteral("<b>%1</b><br>%2").arg(tr("Links"), links.join(QStringLiteral("<br>"))));
    QStringList names;
    for (const QVariant& one : profile.value(QStringLiteral("names")).toList())
        if (const QString name = one.typeId() == QMetaType::QVariantMap ? word(one.toMap(), "name") : one.toString(); !name.isEmpty())
            names.append(name.toHtmlEscaped());
    if (!names.isEmpty())
        parts.append(QStringLiteral("<b>%1</b><br>%2").arg(tr("Earlier names"), names.join(QStringLiteral(", "))));
    const QString html = QStringLiteral("<p>%1</p>").arg(parts.join(QStringLiteral("</p><p>")));
    if (m_about->property("said").toString() != html) {
        m_about->setProperty("said", html);
        m_about->setHtml(html);
    }
}

void ProfileDialog::fillComments(const QVariantMap& profile)
{
    const bool open = m_own || profile.value(QStringLiteral("guests")).toBool();
    m_tabs->setTabVisible(m_tabs->indexOf(m_commentsTab), open);
    if (!open)
        return;
    const QVariantMap said = m_people->guests(m_id);
    const bool may = said.value(QStringLiteral("mayWrite")).toBool();
    m_comment->setVisible(may);
    m_post->setVisible(may);
    QHash<int, QStringList> answers;
    QStringList html;
    const auto write = [](const QVariantMap& line, bool under) {
        const QVariantMap by = line.value(QStringLiteral("by")).toMap();
        const QString remove = line.value(QStringLiteral("mayRemove")).toBool() ? QStringLiteral(" <a href=\"classic:remove/%1\">%2</a>").arg(line.value(QStringLiteral("id")).toInt()).arg(tr("Delete")) : QString();
        return QStringLiteral("<p style=\"margin-left:%1px\"><a href=\"classic:person/%2\"><b>%3</b></a> %4%5<br>%6</p>")
            .arg(under ? 24 : 0)
            .arg(word(by, "id").toHtmlEscaped(), word(by, "name").toHtmlEscaped(), day(number(line, "at")).toHtmlEscaped(), remove, lines(word(line, "words")));
    };
    const QVariantList all = said.value(QStringLiteral("lines")).toList();
    for (const QVariant& one : all)
        if (const int to = one.toMap().value(QStringLiteral("to")).toInt(); to > 0)
            answers[to].prepend(write(one.toMap(), true));
    for (const QVariant& one : all) {
        const QVariantMap line = one.toMap();
        if (line.value(QStringLiteral("to")).toInt() > 0)
            continue;
        html.append(write(line, false));
        html.append(answers.value(line.value(QStringLiteral("id")).toInt()));
    }
    const QString text = !html.isEmpty()                                ? html.join(QString())
                         : word(said, "state") == QLatin1String("loading") ? tr("Loading...")
                                                                         : tr("No comments yet.");
    if (m_comments->property("said").toString() == text)
        return;
    const int at = m_comments->verticalScrollBar()->value();
    m_comments->setProperty("said", text);
    m_comments->setHtml(text);
    m_comments->verticalScrollBar()->setValue(at);
}

void ProfileDialog::fillButtons(const QVariantMap& profile)
{
    auto* friends = Portal::Friends::forWindow(m_backend);
    const auto among = [this](const QVariantList& people) {
        return std::any_of(people.begin(), people.end(), [this](const QVariant& one) { return word(one.toMap(), "userId") == m_id; });
    };
    const bool isFriend = !friends->byId(m_id).toMap().isEmpty();
    const bool asks = among(friends->requests());
    const bool asked = among(friends->outgoing());
    const bool canAdd = !m_own && !isFriend && m_people->available();
    m_friend->setVisible(canAdd);
    m_friend->setText(asks ? tr("Accept request") : asked ? tr("Request sent") : tr("Add friend"));
    m_friend->setEnabled(!asked && !m_name.isEmpty());
    auto* chat = Portal::ChatBackend::of(m_backend);
    m_message->setVisible(isFriend && chat->on());
    m_message->setEnabled(chat->standing(m_id) == QLatin1String("yes"));
    m_message->setToolTip(chat->standingWords(m_id));
    const bool shown = profile.value(QStringLiteral("shown")).toBool();
    m_follow->setVisible(!m_own && shown);
    m_follow->setText(profile.value(QStringLiteral("follows")).toBool() ? tr("Unfollow") : tr("Follow"));
    m_report->setVisible(!m_own && shown && !plainOf(profile.value(QStringLiteral("words"))).isEmpty());
    m_edit->setVisible(m_own && m_people->available());
}

void ProfileDialog::editWords()
{
    bool ok = false;
    const QString now = plainOf(m_people->mine().value(QStringLiteral("words")));
    const QString words = QInputDialog::getMultiLineText(this, tr("Edit description"), tr("What others read about you on your profile:"), now, &ok);
    if (ok && words.trimmed() != now)
        m_people->change({ { QStringLiteral("words"), words.trimmed() } });
}

void ProfileDialog::report()
{
    const QStringList why{ tr("It is mean or hateful"), tr("It is sexual"), tr("It gives away something private"), tr("Something else") };
    const QStringList keys{ QStringLiteral("rude"), QStringLiteral("sexual"), QStringLiteral("private"), QStringLiteral("other") };
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, tr("Report this profile"), tr("What is wrong with what they wrote? Portal's staff look at it. They aren't told."), why, 0, false, &ok);
    if (ok)
        m_people->report(m_id, keys.at(std::max<qsizetype>(0, why.indexOf(chosen))), word(m_shown, "version"));
}

// ---- by name

FindPlayerDialog::FindPlayerDialog(Portal::PeopleBackend* people, QWidget* parent) : QDialog(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Find a Player"));
    auto* column = new QVBoxLayout(this);
    auto* label = new QLabel(tr("&Minecraft name. They don't have to use Portal."), this);
    auto* name = new QLineEdit(this);
    name->setMaxLength(40);
    label->setBuddy(name);
    auto* answer = new QLabel(this);
    answer->setWordWrap(true);
    answer->setTextFormat(Qt::PlainText);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto* find = buttons->addButton(tr("Find"), QDialogButtonBox::AcceptRole);
    find->setDefault(true);
    find->setEnabled(false);
    column->addWidget(label);
    column->addWidget(name);
    column->addWidget(answer);
    column->addWidget(buttons);
    setMinimumWidth(380);

    connect(name, &QLineEdit::textChanged, this, [find, answer](const QString& text) {
        static const QRegularExpression fits(QStringLiteral("^[A-Za-z0-9_]{1,16}$"));
        const QString typed = text.trimmed();
        const bool odd = !typed.isEmpty() && !fits.match(typed).hasMatch();
        find->setEnabled(!typed.isEmpty() && !odd);
        answer->setText(odd ? tr("Minecraft names have up to 16 letters, numbers and underscores.") : QString());
    });
    connect(buttons, &QDialogButtonBox::accepted, this, [people, name] { people->lookUp(name->text().trimmed()); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(people, &Portal::PeopleBackend::lookingChanged, this, [people, find, answer] {
        const QVariantMap looking = people->looking();
        const QString state = word(looking, "state");
        find->setEnabled(state != QLatin1String("asking"));
        answer->setText(state == QLatin1String("asking")    ? tr("Looking...")
                        : state == QLatin1String("nobody")  ? tr("Minecraft has no player called \"%1\". They may have changed their name.").arg(word(looking, "name"))
                        : state == QLatin1String("limited") ? tr("Mojang's servers are busy. Try again in a minute.")
                        : state == QLatin1String("offline") ? tr("Mojang could not be reached. Try again in a moment.")
                                                            : QString());
    });
    connect(people, &Portal::PeopleBackend::openRequested, this, &QDialog::accept);
    connect(this, &QDialog::finished, people, &Portal::PeopleBackend::stopLooking);
}
