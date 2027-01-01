// SPDX-License-Identifier: GPL-3.0-only
#include "MessagesDialog.h"

#include <QAbstractItemModel>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QTextCursor>
#include <QToolButton>
#include <QVBoxLayout>

#include "ClassicWords.h"
#include "ui/shell/ChatBackend.h"
#include "ui/shell/ChatLines.h"
#include "ui/shell/FriendsBackend.h"
#include "ui/shell/ShellWindow.h"

using namespace Classic;

namespace {
QString hex(const QColor& color)
{
    return color.name(QColor::HexRgb);
}
QColor between(const QColor& a, const QColor& b, float part)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * part, a.greenF() + (b.greenF() - a.greenF()) * part, a.blueF() + (b.blueF() - a.blueF()) * part);
}
}  // namespace

MessagesDialog::MessagesDialog(Portal::Window* backend, QWidget* parent)
    : QDialog(parent, Qt::Window), m_backend(backend), m_chat(Portal::ChatBackend::of(backend))
{
    setWindowTitle(tr("Messages"));
    setWindowIcon(QIcon::fromTheme("notes"));
    auto* column = new QVBoxLayout(this);
    auto* split = new QSplitter(this);
    split->setChildrenCollapsible(false);
    column->addWidget(split, 1);

    m_talks = new QListWidget(split);
    m_talks->setAlternatingRowColors(true);
    m_talks->setTextElideMode(Qt::ElideRight);
    m_talks->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_talks->setMinimumWidth(170);
    m_talks->setAccessibleName(tr("Conversations"));

    m_side = new QStackedWidget(split);
    auto* nobody = new QLabel(m_side);
    nobody->setAlignment(Qt::AlignCenter);
    nobody->setWordWrap(true);
    nobody->setText(tr("Choose a conversation, or right-click a friend in the Friends panel and choose Message."));
    m_side->addWidget(nobody);

    auto* talk = new QWidget(m_side);
    auto* talkColumn = new QVBoxLayout(talk);
    talkColumn->setContentsMargins(0, 0, 0, 0);
    auto* head = new QHBoxLayout;
    m_name = new QLabel(talk);
    m_name->setTextFormat(Qt::PlainText);
    QFont bold = m_name->font();
    bold.setBold(true);
    m_name->setFont(bold);
    m_more = new QToolButton(talk);
    m_more->setIcon(QIcon::fromTheme("settings"));
    m_more->setAutoRaise(true);
    m_more->setPopupMode(QToolButton::InstantPopup);
    m_more->setToolTip(tr("More for this conversation"));
    m_menu = new QMenu(m_more);
    m_more->setMenu(m_menu);
    head->addWidget(m_name, 1);
    head->addWidget(m_more);
    talkColumn->addLayout(head);
    m_lines = new QTextBrowser(talk);
    m_lines->setOpenLinks(false);
    m_lines->setAccessibleName(tr("Messages"));
    talkColumn->addWidget(m_lines, 1);
    m_note = new QLabel(talk);
    m_note->setTextFormat(Qt::PlainText);
    m_note->setWordWrap(true);
    talkColumn->addWidget(m_note);
    auto* foot = new QHBoxLayout;
    m_field = new QPlainTextEdit(talk);
    m_field->setTabChangesFocus(true);
    m_field->setPlaceholderText(tr("Write a message"));
    m_field->setAccessibleName(tr("Write a message"));
    m_field->setFixedHeight(m_field->fontMetrics().lineSpacing() * 3 + 12);
    m_field->installEventFilter(this);
    m_send = new QPushButton(tr("Send"), talk);
    m_send->setAutoDefault(false);
    foot->addWidget(m_field, 1);
    foot->addWidget(m_send, 0, Qt::AlignBottom);
    talkColumn->addLayout(foot);
    m_side->addWidget(talk);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 5);
    resize(680, 480);
    split->setSizes({ 200, 480 });

    connect(m_talks, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (item)
            m_chat->show(item->data(Qt::UserRole).toString());
    });
    connect(m_menu, &QMenu::aboutToShow, this, &MessagesDialog::fillMenu);
    connect(m_lines, &QTextBrowser::anchorClicked, this, &MessagesDialog::linkPressed);
    // The newest message stays in view while the window takes its size, until somebody scrolls up.
    auto* bar = m_lines->verticalScrollBar();
    connect(bar, &QScrollBar::valueChanged, this, [this, bar](int value) { m_atEnd = value >= bar->maximum() - fontMetrics().lineSpacing(); });
    connect(bar, &QScrollBar::rangeChanged, this, [this, bar](int, int most) {
        if (m_atEnd)
            bar->setValue(most);
    });
    connect(m_field, &QPlainTextEdit::textChanged, this, &MessagesDialog::fillFoot);
    connect(m_send, &QPushButton::clicked, this, &MessagesDialog::send);
    connect(m_chat, &Portal::ChatBackend::peerChanged, this, &MessagesDialog::turn);
    const auto anew = [this] {
        fillTalks();
        fillLines();
        fillFoot();
        look();
    };
    connect(m_chat, &Portal::ChatBackend::changed, this, anew);
    connect(m_chat, &Portal::ChatBackend::stateChanged, this, anew);
    // The words of the open conversation come before the rest of the list.
    for (const auto signal : { &QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved })
        connect(static_cast<Portal::ChatLines*>(m_chat->lines()), signal, this, &MessagesDialog::fillLines);
    connect(static_cast<Portal::ChatLines*>(m_chat->lines()), &QAbstractItemModel::dataChanged, this, &MessagesDialog::fillLines);
    connect(static_cast<Portal::ChatLines*>(m_chat->lines()), &QAbstractItemModel::modelReset, this, &MessagesDialog::fillLines);
    connect(m_chat, &Portal::ChatBackend::said, this, [this](const QString&, const QString& title, const QString& detail) {
        m_note->setText(detail.isEmpty() ? title : tr("%1. %2").arg(title, detail));
        m_note->show();
    });
    fillTalks();
    turn();
}

void MessagesDialog::fillTalks()
{
    const QSignalBlocker still(m_talks);
    const int scrolled = m_talks->verticalScrollBar()->value();
    m_talks->clear();
    bool there = false;
    for (const QVariant& one : m_chat->talks()) {
        const QVariantMap talk = one.toMap();
        const QString id = word(talk, "id");
        const int unread = talk.value(QStringLiteral("unread")).toInt();
        const QString draft = word(talk, "draft");
        const QString words = !draft.isEmpty() ? tr("Draft: %1").arg(draft) : talk.value(QStringLiteral("mine")).toBool() ? tr("You: %1").arg(word(talk, "words")) : word(talk, "words");
        const QString name = unread > 0 ? tr("%1 (%2 new)").arg(word(talk, "name")).arg(unread) : word(talk, "name");
        auto* item = new QListWidgetItem(name + QLatin1Char('\n') + words, m_talks);
        item->setData(Qt::UserRole, id);
        item->setToolTip(word(talk, "when"));
        if (unread > 0) {
            QFont bold = item->font();
            bold.setBold(true);
            item->setFont(bold);
        }
        if (id == m_chat->peer()) {
            there = true;
            m_talks->setCurrentItem(item);
        }
    }
    // Somebody who was never written to is not kept yet, and still has to be seen as the one who is open.
    if (!there && !m_chat->peer().isEmpty()) {
        auto* item = new QListWidgetItem(m_chat->peerName() + QLatin1Char('\n') + tr("No messages yet"));
        item->setData(Qt::UserRole, m_chat->peer());
        m_talks->insertItem(0, item);
        m_talks->setCurrentItem(item);
    }
    m_talks->verticalScrollBar()->setValue(scrolled);
}

void MessagesDialog::turn()
{
    m_peer = m_chat->peer();
    {
        const QSignalBlocker still(m_field);
        m_field->setPlainText(m_peer.isEmpty() ? QString() : m_chat->draft());
        m_field->moveCursor(QTextCursor::End);
    }
    m_linesAre.clear();
    m_side->setCurrentIndex(m_peer.isEmpty() ? 0 : 1);
    fillTalks();
    fillLines();
    fillFoot();
    if (!m_peer.isEmpty())
        m_field->setFocus();
    look();
}

void MessagesDialog::fillLines()
{
    m_name->setText(m_chat->peerName());
    if (m_peer.isEmpty())
        return;
    using Lines = Portal::ChatLines;
    auto* lines = static_cast<Lines*>(m_chat->lines());
    const QPalette& colors = palette();
    const QColor text = colors.color(QPalette::Text);
    const QString quiet = hex(between(text, colors.color(QPalette::Base), 0.4F));
    const QString link = hex(colors.color(QPalette::Link));
    QString html;
    if (m_chat->more())
        html += QStringLiteral("<p align=\"center\"><a href=\"classic:older\">%1</a></p>").arg(tr("Show earlier messages"));
    // The newest comes first in the list.
    for (int i = lines->rowCount() - 1; i >= 0; i--) {
        const auto says = [&](int role) { return lines->data(lines->index(i), role); };
        const bool mine = says(Lines::MineRole).toBool();
        const QString id = says(Lines::MessageIdRole).toString().toHtmlEscaped();
        if (const QString day = says(Lines::DayRole).toString(); !day.isEmpty())
            html += QStringLiteral("<p align=\"center\" style=\"color:%1\">%2</p>").arg(quiet, day.toHtmlEscaped());
        if (says(Lines::FreshRole).toBool())
            html += QStringLiteral("<p align=\"center\"><b>%1</b></p>").arg(tr("New"));
        const bool first = says(Lines::FirstRole).toBool();
        if (first)
            html += QStringLiteral("<p style=\"margin-top:8px; margin-bottom:0px\"><b>%1</b> <span style=\"color:%2\">%3</span></p>")
                        .arg((mine ? tr("You") : m_chat->peerName()).toHtmlEscaped(), quiet, says(Lines::ClockRole).toString().toHtmlEscaped());
        html += QStringLiteral("<p style=\"margin-top:1px; margin-bottom:0px\">%1</p>").arg(m_chat->rich(says(Lines::WordsRole).toString(), link));
        const QString state = says(Lines::StateRole).toString();
        QString how;
        if (state == QLatin1String("failed") || state == QLatin1String("unsure")) {
            const QString why = says(Lines::WhyRole).toString();
            how = (why.isEmpty() ? tr("Not sent.") : tr("Not sent. %1").arg(why)).toHtmlEscaped() +
                  QStringLiteral(" <a href=\"classic:again/%1\">%2</a> <a href=\"classic:drop/%1\">%3</a>").arg(id, tr("Send again"), tr("Remove"));
        } else if (says(Lines::NewestMineRole).toBool()) {
            how = state == QLatin1String("sending") ? tr("Sending...") : state == QLatin1String("delivered") ? tr("Delivered") : state == QLatin1String("sent") ? tr("Sent") : QString();
        }
        if (!how.isEmpty())
            html += QStringLiteral("<p style=\"margin-top:0px; margin-bottom:0px; color:%1\">%2</p>").arg(quiet, how);
    }
    if (lines->rowCount() == 0)
        html = QStringLiteral("<p align=\"center\" style=\"color:%1\">%2</p>")
                   .arg(quiet, tr("Nothing written yet. Messages are kept on both of your PCs, and for %n day(s) on Portal until they are delivered.", "", m_chat->keptDays()).toHtmlEscaped());
    if (html == m_linesAre)
        return;
    auto* bar = m_lines->verticalScrollBar();
    const bool atEnd = m_linesAre.isEmpty() || m_atEnd;
    const int fromEnd = bar->maximum() - bar->value();
    m_linesAre = html;
    m_lines->setHtml(html);
    // What was being read stays where it was when older ones come in above it.
    // The browser scrolls to its cursor when it is first shown, so that goes to the end too.
    if (atEnd)
        m_lines->moveCursor(QTextCursor::End);
    bar->setValue(atEnd ? bar->maximum() : bar->maximum() - fromEnd);
    m_atEnd = atEnd;
}

void MessagesDialog::fillFoot()
{
    if (m_peer.isEmpty())
        return;
    const QString typed = m_field->toPlainText();
    const int over = m_chat->lengthOf(typed) - m_chat->longest();
    const QString standing = m_chat->standing(m_peer);
    const bool may = standing == QLatin1String("yes") && m_chat->me() == QLatin1String("friends");
    QString note;
    if (m_chat->me() == QLatin1String("nobody"))
        note = tr("You switched messages off. You can turn them on in the settings, under Portal Account.");
    else if (m_chat->me() == QLatin1String("muted"))
        note = tr("Portal staff turned off posting for this account.");
    else if (standing != QLatin1String("yes"))
        note = m_chat->standingWords(m_peer);
    else if (over > 0)
        note = tr("%n character(s) too long.", "", over);
    else if (m_chat->looksSecret(typed))
        note = tr("This looks like a password or a sign-in. Whoever has it can use your account.");
    else if (!m_chat->up())
        note = tr("Portal can't be reached right now. What you write goes out when it can.");
    m_note->setText(note);
    m_note->setVisible(!note.isEmpty());
    m_field->setEnabled(may);
    m_send->setEnabled(may && over <= 0 && !typed.trimmed().isEmpty());
}

void MessagesDialog::send()
{
    const QString typed = m_field->toPlainText();
    if (!m_send->isEnabled())
        return;
    if (m_chat->looksSecret(typed) &&
        QMessageBox::warning(this, tr("Send this?"), tr("This looks like a password or a sign-in. Whoever has it can use your account."), QMessageBox::Yes | QMessageBox::Cancel,
                             QMessageBox::Cancel) != QMessageBox::Yes)
        return;
    if (m_chat->send(typed)) {
        m_field->clear();
        m_lines->verticalScrollBar()->setValue(m_lines->verticalScrollBar()->maximum());
    } else {
        m_note->setText(tr("The message could not be kept, so it was not sent. Try again."));
        m_note->show();
    }
}

// Read once somebody really looks at it.
void MessagesDialog::look()
{
    if (isActiveWindow() && !m_peer.isEmpty())
        m_chat->look();
}

void MessagesDialog::linkPressed(const QUrl& url)
{
    if (url.scheme() == QLatin1String("classic")) {
        const QString what = url.path();
        if (what == QLatin1String("older"))
            m_chat->older();
        else if (what.startsWith(QLatin1String("again/")))
            m_chat->again(what.mid(6));
        else if (what.startsWith(QLatin1String("drop/")))
            m_chat->drop(what.mid(5));
        return;
    }
    const QVariantMap link = m_chat->linkAt(url.toString());
    // Somebody else's address is shown whole before it is opened.
    if (!link.value(QStringLiteral("own")).toBool()) {
        QMessageBox box(QMessageBox::Question, tr("Open this link?"), tr("It leads to %1:\n\n%2").arg(word(link, "host"), word(link, "address")), QMessageBox::Cancel, this);
        box.setTextFormat(Qt::PlainText);
        auto* open = box.addButton(tr("Open"), QMessageBox::AcceptRole);
        box.exec();
        if (box.clickedButton() != open)
            return;
    }
    m_chat->follow(url.toString());
}

void MessagesDialog::fillMenu()
{
    m_menu->clear();
    const QString id = m_peer;
    const QString name = m_chat->peerName();
    m_menu->addAction(tr("View profile"), this, [this, id, name] { emit profileWanted(id, name); });
    auto* friends = Portal::Friends::forWindow(m_backend);
    if (friends && friends->canJoin(friends->byId(id)))
        m_menu->addAction(tr("Join them"), this, [friends, id] { friends->join(id); });
    m_menu->addSeparator();
    const bool quiet = m_chat->quiet(id);
    m_menu->addAction(quiet ? tr("Unmute") : tr("Mute"), this, [this, id, quiet] { m_chat->mute(id, !quiet); });
    m_menu->addAction(tr("Report..."), this, &MessagesDialog::report)->setEnabled(!m_chat->reportable().isEmpty());
    m_menu->addAction(tr("Delete conversation..."), this, [this, id, name] {
        if (QMessageBox::question(this, tr("Delete conversation?"), tr("All messages with %1 are deleted from this PC. This can't be undone. They keep their copy.").arg(name),
                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes)
            m_chat->clear(id);
    });
}

void MessagesDialog::report()
{
    QDialog ask(this);
    ask.setWindowTitle(tr("Report %1").arg(m_chat->peerName()));
    auto* column = new QVBoxLayout(&ask);
    auto* words = new QLabel(tr("Choose the messages Portal's staff should see. Only those are sent. %1 isn't told.").arg(m_chat->peerName()), &ask);
    words->setTextFormat(Qt::PlainText);
    words->setWordWrap(true);
    column->addWidget(words);
    auto* list = new QListWidget(&ask);
    for (const QVariant& one : m_chat->reportable()) {
        const QVariantMap line = one.toMap();
        const bool mine = line.value(QStringLiteral("mine")).toBool();
        auto* item = new QListWidgetItem(tr("%1, %2: %3").arg(word(line, "clock"), mine ? tr("You") : m_chat->peerName(), word(line, "words")), list);
        item->setData(Qt::UserRole, word(line, "id"));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
        item->setCheckState(Qt::Unchecked);
    }
    column->addWidget(list, 1);
    auto* why = new QComboBox(&ask);
    why->addItem(tr("It is mean or hateful"), QStringLiteral("rude"));
    why->addItem(tr("It is sexual"), QStringLiteral("sexual"));
    why->addItem(tr("It gives away something private"), QStringLiteral("private"));
    why->addItem(tr("It pretends to be someone else"), QStringLiteral("pretending"));
    why->addItem(tr("Something else"), QStringLiteral("other"));
    column->addWidget(why);
    // Why it did not go through. The dialog stays with what was picked, so it can be sent again.
    auto* problem = new QLabel(&ask);
    problem->setTextFormat(Qt::PlainText);
    problem->setWordWrap(true);
    problem->hide();
    column->addWidget(problem);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &ask);
    auto* go = buttons->addButton(tr("Report"), QDialogButtonBox::ActionRole);
    go->setDefault(true);
    go->setEnabled(false);
    column->addWidget(buttons);
    const auto chosen = [list] {
        QStringList ids;
        for (int i = 0; i < list->count(); i++)
            if (list->item(i)->checkState() == Qt::Checked)
                ids.append(list->item(i)->data(Qt::UserRole).toString());
        return ids;
    };
    connect(list, &QListWidget::itemChanged, &ask, [go, chosen] { go->setEnabled(!chosen().isEmpty()); });
    connect(buttons, &QDialogButtonBox::rejected, &ask, &QDialog::reject);
    connect(go, &QPushButton::clicked, &ask, [this, go, why, list, problem, chosen, about = m_peer] {
        go->setEnabled(false);
        list->setEnabled(false);
        problem->hide();
        m_chat->report(about, chosen(), why->currentData().toString());
    });
    connect(m_chat, &Portal::ChatBackend::reportAnswered, &ask, [&ask, go, list, problem](bool sent, const QString& reason) {
        if (sent) {
            ask.accept();
            return;
        }
        problem->setText(tr("The report was not sent. %1").arg(reason));
        problem->show();
        go->setText(tr("Try again"));
        go->setEnabled(true);
        list->setEnabled(true);
    });
    ask.resize(460, 360);
    ask.exec();
}

bool MessagesDialog::event(QEvent* event)
{
    if (event->type() == QEvent::WindowActivate)
        look();
    else if (event->type() == QEvent::PaletteChange)
        fillLines();
    return QDialog::event(event);
}

bool MessagesDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_field && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && !key->modifiers().testFlag(Qt::ShiftModifier)) {
            send();
            return true;
        }
    } else if (watched == m_field && event->type() == QEvent::FocusOut) {
        m_chat->setDraft(m_field->toPlainText());
    }
    return QDialog::eventFilter(watched, event);
}

void MessagesDialog::closeEvent(QCloseEvent* event)
{
    if (!m_peer.isEmpty())
        m_chat->setDraft(m_field->toPlainText());
    m_chat->close();
    QDialog::closeEvent(event);
}

void MessagesDialog::reject()
{
    close();
}
