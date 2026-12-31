// SPDX-License-Identifier: GPL-3.0-only
#include "NoticeList.h"

#include <QAction>
#include <QDateTime>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

#include "Application.h"
#include "DesktopServices.h"
#include "icons/IconList.h"
#include "ui/shell/NoticesBackend.h"
#include "ui/shell/PortalUpdate.h"
#include "ui/shell/ShellApp.h"
#include "ui/shell/ShellWindow.h"
#include "ui/widgets/Badge.h"

namespace {
constexpr int WIDTH = 400;

QString word(const QVariantMap& row, const char* name)
{
    return row.value(QLatin1String(name)).toString();
}

QLabel* plainLabel(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

QString ago(double at)
{
    const auto then = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(at));
    const qint64 minutes = then.secsTo(QDateTime::currentDateTime()) / 60;
    if (minutes < 2)
        return NoticeList::tr("Just now");
    if (minutes < 60)
        return NoticeList::tr("%1 min ago").arg(minutes);
    if (minutes < 24 * 60)
        return NoticeList::tr("%1 h ago").arg(minutes / 60);
    if (minutes < 2 * 24 * 60)
        return NoticeList::tr("Yesterday");
    if (minutes < 14 * 24 * 60)
        return NoticeList::tr("%1 days ago").arg(minutes / (24 * 60));
    return QLocale().toString(then.date(), QLocale::ShortFormat);
}
}  // namespace

NoticeList::NoticeList(Portal::Window* backend, QWidget* parent)
    : QFrame(parent, Qt::Popup), m_backend(backend), m_update(Portal::PortalUpdate::of(backend))
{
    setObjectName(QStringLiteral("noticeList"));
    setFrameShape(QFrame::StyledPanel);
    setAccessibleName(tr("Notifications"));
    // Pressing the button while the list is open closes it, instead of opening it again.
    setAttribute(Qt::WA_NoMouseReplay);
    setFixedWidth(WIDTH);

    m_action = new QAction(tr("Notifications"), this);
    m_action->setToolTip(tr("What waits for you: requests, invites, updates and problems."));

    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);

    m_updateBox = new QWidget(this);
    auto* box = new QVBoxLayout(m_updateBox);
    box->setContentsMargins(12, 10, 12, 10);
    m_updateTitle = plainLabel({}, m_updateBox);
    QFont bold = m_updateTitle->font();
    bold.setBold(true);
    m_updateTitle->setFont(bold);
    m_updateText = plainLabel({}, m_updateBox);
    m_updateBar = new QProgressBar(m_updateBox);
    m_updateBar->setTextVisible(false);
    m_updateBar->setMaximumHeight(8);
    m_updateGo = new QPushButton(m_updateBox);
    m_updateOther = new QPushButton(m_updateBox);
    m_updateNotes = new QPushButton(tr("What's new"), m_updateBox);
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(m_updateGo);
    buttons->addWidget(m_updateOther);
    buttons->addWidget(m_updateNotes);
    buttons->addStretch(1);
    auto* line = new QFrame(m_updateBox);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    box->addWidget(m_updateTitle);
    box->addWidget(m_updateText);
    box->addWidget(m_updateBar);
    box->addLayout(buttons);
    box->addWidget(line);
    column->addWidget(m_updateBox);

    m_scroll = new QScrollArea(this);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    column->addWidget(m_scroll, 1);

    connect(m_updateGo, &QPushButton::clicked, this, [this] {
        const QString state = m_update->state();
        if (state == QLatin1String("ready"))
            m_update->restartNow();
        else if (state == QLatin1String("unopened"))
            m_update->goBack();
        else if (state == QLatin1String("pinned"))
            m_update->unpin();
        else
            m_update->update();
    });
    connect(m_updateOther, &QPushButton::clicked, this, [this] {
        if (m_update->restartArmed())
            m_update->cancelRestart();
        else if (m_update->state() == QLatin1String("unopened"))
            m_update->keep();
        else
            m_update->stopFetch();
    });
    connect(m_updateNotes, &QPushButton::clicked, this, [this] { DesktopServices::openUrl(QUrl(m_update->notesUrl())); });

    // Several sources can say something new in the same moment.
    m_soon.setSingleShot(true);
    m_soon.setInterval(0);
    connect(&m_soon, &QTimer::timeout, this, &NoticeList::refresh);
    connect(Portal::NoticeCentre::get(), &Portal::NoticeCentre::changed, &m_soon, qOverload<>(&QTimer::start));
    connect(m_update, &Portal::PortalUpdate::changed, this, [this] {
        if (isVisible()) {
            fillUpdate();
            place();
        }
        updateAction();
    });
    updateAction();
}

void NoticeList::updateAction()
{
    const int fresh = Portal::NoticeCentre::get()->unseen();
    if (fresh == m_counted)
        return;
    m_counted = fresh;
    const QIcon base = QIcon::fromTheme("news");
    m_action->setIcon(fresh > 0 ? badgedIcon(base, fresh) : base);
    m_action->setText(fresh > 0 ? tr("Notifications (%1)").arg(fresh) : tr("Notifications"));
}

void NoticeList::refresh()
{
    updateAction();
    if (!isVisible())
        return;
    fill();
    place();
    // What comes in while the list is open is read there.
    if (Portal::NoticeCentre::get()->unseen() > 0 && window()->isActiveWindow())
        Portal::NoticeCentre::get()->see();
}

void NoticeList::popUp(const QRect& button)
{
    m_button = button;
    fillUpdate();
    fill();
    place();
    show();
    m_scroll->verticalScrollBar()->setValue(0);
    Portal::NoticeCentre::get()->see();
}

// Under its button, or above it when the toolbar is at the bottom, and never off the screen.
void NoticeList::place()
{
    const QScreen* on = parentWidget()->screen();
    const QRect room = on->availableGeometry();
    int tall = (m_updateBox->isVisibleTo(this) ? m_updateBox->heightForWidth(WIDTH - 2) : 0) + 2;
    if (m_body)
        tall += std::max(m_body->heightForWidth(WIDTH - 2), m_body->minimumSizeHint().height());
    setFixedHeight(std::clamp(tall, 60, std::min(540, room.height() * 3 / 4)));
    int x = m_button.left();
    int y = m_button.bottom() + 1;
    if (y + height() > room.bottom())
        y = m_button.top() - height();
    x = std::clamp(x, room.left(), std::max(room.left(), room.right() - width()));
    y = std::max(y, room.top());
    move(x, y);
}

void NoticeList::fillUpdate()
{
    using P = Portal::PortalUpdate;
    const P* u = m_update;
    const QString state = u->state();
    const bool out = state == QLatin1String("out");
    const bool ready = state == QLatin1String("ready");
    const bool fetching = state == QLatin1String("fetching");
    const bool failed = state == QLatin1String("failed");
    const bool pinned = state == QLatin1String("pinned");
    const bool unopened = state == QLatin1String("unopened");
    const bool back = u->goingBack();
    const bool shown = u->offered() && (ready || pinned || unopened || (failed && back) || (!u->version().isEmpty() && (out || fetching || failed)));
    m_updateBox->setVisible(shown);
    if (!shown)
        return;

    // The same words as PortalUpdateNotice.qml.
    const bool notIn = !back && !u->notIn().isEmpty() && u->notIn() == u->version() && (ready || out || fetching);
    const bool playing = u->game() != QLatin1String("none");
    const bool waits = u->restartArmed();
    m_updateTitle->setText(unopened            ? tr("Portal %1 had trouble opening after the update").arg(u->running())
                           : notIn             ? tr("Portal %1 couldn't be installed").arg(u->version())
                           : back && failed    ? tr("Couldn't go back to %1").arg(u->pinned())
                           : back && ready     ? tr("Ready to go back to %1").arg(u->version())
                           : back && fetching  ? tr("Downloading Portal %1 to go back").arg(u->version())
                           : ready             ? tr("Portal %1 is ready").arg(u->version())
                           : pinned            ? tr("Staying on %1").arg(u->pinned().isEmpty() ? u->running() : u->pinned())
                           : failed            ? tr("Couldn't download Portal %1").arg(u->version())
                           : fetching          ? tr("Downloading Portal %1").arg(u->version())
                                               : tr("Portal %1 is out").arg(u->version()));
    QString text = unopened ? tr("Portal closed while it was opening after the update. If it happens again, go back to %1 until a fixed version is out.").arg(u->backTo())
                   : notIn  ? (u->repaired() ? tr("The update failed partway, so the installer repaired Portal. You're on %1.").arg(u->running())
                                             : tr("The update was undone. You're still on %1.").arg(u->running()))
                   : failed ? tr("Nothing on this PC was changed. %1").arg(u->error())
                   : back   ? tr("You stay on it until you choose to go back to updates.")
                   : pinned ? tr("You chose to stay on this version, so Portal does not update.")
                   : u->summary().isEmpty() ? tr("A newer version of Portal.")
                                            : u->summary();
    QString more;
    if (fetching)
        more = u->paused()       ? tr("Paused while you play. It continues when the game closes.")
               : u->total() <= 0 ? tr("Preparing the download")
                                 : tr("%1 of %2").arg(QLocale().formattedDataSize(static_cast<qint64>(u->done())), QLocale().formattedDataSize(static_cast<qint64>(u->total())));
    else if (u->leftToInstaller() && ready)
        more = tr("The installer is using Portal right now, so this waits until it's done.");
    else if (waits)
        more = !playing ? tr("Portal restarts as soon as it has finished opening.") : ready ? tr("Portal restarts once you close Minecraft.") : tr("Portal updates once you close Minecraft.");
    else if (playing && ready)
        more = tr("Minecraft is running. A restart waits until it closes.");
    else if (ready && !u->error().isEmpty())
        more = u->error();
    else if (ready && !u->handedOver())
        more = notIn                                ? tr("It only installs when you try again.")
               : u->autoUpdate() || u->requested() ? tr("It installs when you close Portal, or now if you restart.")
                                                    : tr("It installs when you restart Portal.");
    if (!more.isEmpty())
        text += QLatin1Char('\n') + more;
    m_updateText->setText(text);

    m_updateBar->setVisible(fetching);
    if (fetching) {
        const double part = u->progress();
        m_updateBar->setRange(0, part < 0 ? 0 : 1000);
        m_updateBar->setValue(part < 0 ? 0 : static_cast<int>(part * 1000));
    }
    m_updateGo->setVisible(!fetching && !waits && !u->handedOver());
    m_updateGo->setText(ready && !notIn ? tr("Restart now")
                        : unopened      ? tr("Go back to %1").arg(u->backTo())
                        : pinned        ? tr("Go back to updates")
                        : ready || failed ? tr("Try again")
                                          : tr("Update"));
    m_updateOther->setVisible(waits || unopened || (fetching && u->requested() && !u->autoUpdate() && !back));
    m_updateOther->setText(waits ? (ready ? tr("Don't restart") : tr("Don't update")) : unopened ? tr("Keep %1").arg(u->running()) : tr("Stop"));
    m_updateNotes->setVisible(!pinned && !unopened && !back && !u->notesUrl().isEmpty());
}

void NoticeList::fill()
{
    // Where the keyboard was, so a row that comes or goes does not take it away.
    const QString held = focusWidget() ? focusWidget()->property("notice").toString() : QString();
    const int scrolled = m_scroll->verticalScrollBar()->value();

    auto* body = new QWidget;
    auto* column = new QVBoxLayout(body);
    column->setContentsMargins(0, 4, 0, 6);
    column->setSpacing(0);
    const QVariantList rows = Portal::NoticeCentre::get()->rows();
    for (const QVariant& one : rows)
        column->addWidget(makeRow(one.toMap()));
    if (rows.isEmpty() && !m_updateBox->isVisibleTo(this)) {
        auto* nothing = plainLabel(tr("Nothing is waiting for you."), body);
        nothing->setAlignment(Qt::AlignCenter);
        nothing->setContentsMargins(12, 16, 12, 16);
        column->addWidget(nothing);
    }
    column->addStretch(1);
    // Its button may be the one that was just pressed.
    if (QWidget* old = m_scroll->takeWidget())
        old->deleteLater();
    m_body = body;
    m_scroll->setWidget(body);
    m_scroll->verticalScrollBar()->setValue(scrolled);
    if (!held.isEmpty()) {
        const auto buttons = body->findChildren<QPushButton*>();
        for (QPushButton* button : buttons) {
            if (button->property("notice").toString() == held)
                button->setFocus();
        }
    }
}

QPixmap NoticeList::picture(const QVariantMap& row) const
{
    constexpr int side = 24;
    const QUrl image = row.value(QStringLiteral("image")).toUrl();
    if (image.scheme() == QLatin1String("image") && image.host() == QLatin1String("icon")) {
        const QString key = QUrl::fromPercentEncoding(image.path(QUrl::FullyEncoded).mid(1).toUtf8());
        return APPLICATION->icons()->getIcon(key).pixmap(side, side);
    }
    if (image.isLocalFile()) {
        const QPixmap found(image.toLocalFile());
        if (!found.isNull())
            return found.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    const QString act = word(row, "act");
    if (!word(row, "person").isEmpty() || word(row, "icon").contains(QLatin1String("user")))
        return QIcon::fromTheme("accounts").pixmap(side, side);
    if (act == QLatin1String("fix"))
        return style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(side, side);
    if (act == QLatin1String("update"))
        return QIcon::fromTheme("checkupdate").pixmap(side, side);
    return style()->standardIcon(QStyle::SP_MessageBoxInformation).pixmap(side, side);
}

QWidget* NoticeList::makeRow(const QVariantMap& row)
{
    const QString type = word(row, "type");
    const QString key = word(row, "key");
    if (type == QLatin1String("head")) {
        auto* head = plainLabel(word(row, "title"), nullptr);
        head->setContentsMargins(12, 10, 12, 2);
        head->setEnabled(false);
        return head;
    }
    const bool fold = type == QLatin1String("fold");
    auto* line = new QWidget;
    auto* across = new QHBoxLayout(line);
    across->setContentsMargins(row.value(QStringLiteral("inside")).toBool() ? 30 : 12, 6, 8, 6);
    across->setSpacing(10);

    auto* icon = new QLabel(line);
    icon->setPixmap(picture(row));
    icon->setFixedWidth(24);
    across->addWidget(icon, 0, Qt::AlignTop);

    auto* words = new QVBoxLayout;
    words->setSpacing(1);
    auto* title = plainLabel(word(row, "title"), line);
    if (row.value(QStringLiteral("fresh")).toBool()) {
        QFont bold = title->font();
        bold.setBold(true);
        title->setFont(bold);
    }
    words->addWidget(title);
    if (const QString detail = word(row, "detail"); !detail.isEmpty())
        words->addWidget(plainLabel(detail, line));
    if (const double at = row.value(QStringLiteral("at")).toDouble(); at > 0 && !fold && word(row, "act") != QLatin1String("update")) {
        auto* when = plainLabel(ago(at), line);
        when->setEnabled(false);
        words->addWidget(when);
    }
    across->addLayout(words, 1);

    const QString lead = fold ? (word(row, "foldedPage").isEmpty() ? QString() : tr("Show")) : word(row, "button");
    if (!lead.isEmpty()) {
        auto* go = new QPushButton(lead, line);
        go->setProperty("notice", key);
        go->setAccessibleName(tr("%1: %2").arg(lead, word(row, "title")));
        connect(go, &QPushButton::clicked, this, [this, row] { press(row); });
        across->addWidget(go, 0, Qt::AlignTop);
    }
    if (fold) {
        auto* more = new QToolButton(line);
        const bool open = row.value(QStringLiteral("open")).toBool();
        more->setAutoRaise(true);
        more->setArrowType(open ? Qt::UpArrow : Qt::DownArrow);
        more->setToolTip(open ? tr("Show fewer") : tr("Show all of them"));
        connect(more, &QToolButton::clicked, this, [name = word(row, "fold")] { Portal::NoticeCentre::get()->unfold(name); });
        across->addWidget(more, 0, Qt::AlignTop);
    } else if (word(row, "act") != QLatin1String("answer")) {
        auto* away = new QToolButton(line);
        away->setAutoRaise(true);
        away->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
        away->setToolTip(tr("Dismiss"));
        connect(away, &QToolButton::clicked, this, [key] { Portal::NoticeCentre::get()->putAway(key); });
        across->addWidget(away, 0, Qt::AlignTop);
    }
    return line;
}

void NoticeList::press(const QVariantMap& row)
{
    hide();
    if (!m_backend)
        return;
    if (word(row, "type") == QLatin1String("fold")) {
        emit m_backend->app()->navigateRequested(word(row, "foldedPage"), row.value(QStringLiteral("foldedArgs")).toMap());
        return;
    }
    Portal::NoticeCentre::get()->open(word(row, "key"));
}

void NoticeList::hideEvent(QHideEvent* event)
{
    QFrame::hideEvent(event);
    updateAction();
}

void NoticeList::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape)
        hide();
    else
        QFrame::keyPressEvent(event);
}
