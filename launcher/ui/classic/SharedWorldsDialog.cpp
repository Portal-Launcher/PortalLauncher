// SPDX-License-Identifier: GPL-3.0-only
#include "SharedWorldsDialog.h"

#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "Application.h"
#include "ClassicWords.h"
#include "InstanceList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/WorldList.h"
#include "ui/shell/FriendsBackend.h"
#include "ui/shell/SharedWorlds.h"
#include "ui/shell/ShellWindow.h"

using namespace Classic;
using Portal::SharedWorlds;

namespace {
enum { IdRole = Qt::UserRole, SaveRole = Qt::UserRole + 2 };

QString when(double ms)
{
    return ms > 0 ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(ms)), QLocale::ShortFormat) : QString();
}

QString gameOf(const QVariantMap& world)
{
    const QVariantMap game = world.value(QStringLiteral("game")).toMap();
    QStringList parts;
    if (const QString version = word(game, "minecraft"); !version.isEmpty())
        parts.append(SharedWorldsDialog::tr("Minecraft %1").arg(version));
    if (const QString loader = word(game, "loaderName"); !loader.isEmpty())
        parts.append(loader);
    return parts.join(QStringLiteral(", "));
}

bool yes(const QVariantMap& map, const char* name)
{
    return map.value(QLatin1String(name)).toBool();
}

bool mayGoOn(const QVariantMap& world)
{
    return yes(world, "without") && static_cast<double>(QDateTime::currentMSecsSinceEpoch()) >= number(world, "withoutFrom");
}

// How it stands, in one line. The same words as in the new window.
QString stateOf(const QVariantMap& w)
{
    const QString is = word(w, "state");
    const QString who = word(w, "who");
    if (is == QLatin1String("offered"))
        return SharedWorldsDialog::tr("%1 invited you to this world").arg(who);
    if (is == QLatin1String("noDrive"))
        return SharedWorldsDialog::tr("Finish setup to host it");
    if (is == QLatin1String("noPlace"))
        return yes(w, "placeGone") ? SharedWorldsDialog::tr("Its instance is missing") : SharedWorldsDialog::tr("Not in an instance yet");
    if (is == QLatin1String("free"))
        return SharedWorldsDialog::tr("It's free");
    if (is == QLatin1String("getting"))
        return number(w, "progress") > 0 ? SharedWorldsDialog::tr("Downloading, %1%").arg(qRound(number(w, "progress") * 100)) : SharedWorldsDialog::tr("Downloading");
    if (is == QLatin1String("missing"))
        return yes(w, "sealed") ? SharedWorldsDialog::tr("The latest save is in Google Drive") : !who.isEmpty() ? SharedWorldsDialog::tr("The latest save is on %1's PC").arg(who) : SharedWorldsDialog::tr("The latest save isn't here yet");
    if (is == QLatin1String("played"))
        return who.isEmpty() ? SharedWorldsDialog::tr("Someone is playing it") : SharedWorldsDialog::tr("%1 is playing it").arg(who);
    if (is == QLatin1String("left"))
        return SharedWorldsDialog::tr("%1's PC disconnected while playing").arg(who);
    static const QHash<QString, const char*> rest{
        { QStringLiteral("otherPc"), QT_TRANSLATE_NOOP("SharedWorldsDialog", "Open on your other PC") },
        { QStringLiteral("open"), QT_TRANSLATE_NOOP("SharedWorldsDialog", "You're playing it") },
        { QStringLiteral("starting"), QT_TRANSLATE_NOOP("SharedWorldsDialog", "Getting it ready") },
        { QStringLiteral("saving"), QT_TRANSLATE_NOOP("SharedWorldsDialog", "Saving your world") },
        { QStringLiteral("waiting"), QT_TRANSLATE_NOOP("SharedWorldsDialog", "Saved on this PC") },
        { QStringLiteral("question"), QT_TRANSLATE_NOOP("SharedWorldsDialog", "Minecraft closed unexpectedly") },
        { QStringLiteral("closed"), QT_TRANSLATE_NOOP("SharedWorldsDialog", "Nobody has it open") },
        { QStringLiteral("offline"), QT_TRANSLATE_NOOP("SharedWorldsDialog", "Portal is offline") },
        { QStringLiteral("over"), QT_TRANSLATE_NOOP("SharedWorldsDialog", "No longer shared") },
    };
    if (is == QLatin1String("unclear"))
        return yes(w, "gone") ? SharedWorldsDialog::tr("The folder with your latest save is missing") : SharedWorldsDialog::tr("Something is wrong with its folder");
    return rest.contains(is) ? SharedWorldsDialog::tr(rest.value(is)) : QString();
}

// The line under it: what went wrong, else what is going on, else who played last.
QString detailOf(const QVariantMap& w)
{
    const QString is = word(w, "state");
    const QString who = word(w, "who");
    const QString shelf = word(w, "shelf");
    if (const QString problem = word(w, "problem"); !problem.isEmpty())
        return problem;
    if (const QString to = word(w, "givingTo"); !to.isEmpty())
        return word(w, "givingLeft").isEmpty() ? SharedWorldsDialog::tr("Sending to %1").arg(to) : SharedWorldsDialog::tr("Sending to %1, %2").arg(to, word(w, "givingLeft"));
    if (shelf == QLatin1String("full"))
        return SharedWorldsDialog::tr("Your Google Drive is full, so friends can only host while your PC is on.");
    if (shelf == QLatin1String("refused"))
        return SharedWorldsDialog::tr("Your Google account isn't allowed to share files, so friends can only host while your PC is on.");
    if (shelf == QLatin1String("going") && is != QLatin1String("played"))
        return word(w, "shelfLeft").isEmpty() ? SharedWorldsDialog::tr("Uploading to your Google Drive") : SharedWorldsDialog::tr("Uploading to your Google Drive, %1").arg(word(w, "shelfLeft"));
    if (is == QLatin1String("offered"))
        return word(w, "offered") == QLatin1String("carry") ? SharedWorldsDialog::tr("You can host it when no one else is playing, or only join when someone has it open. If you host, a copy is saved on this PC.")
                                                            : SharedWorldsDialog::tr("You can join whenever someone has it open. No copy is saved on this PC.");
    if (is == QLatin1String("unclear") && yes(w, "gone"))
        return SharedWorldsDialog::tr("It was deleted or moved. Your earlier saves are safe.");
    if (is == QLatin1String("noDrive"))
        return SharedWorldsDialog::tr("With Google Drive you can play when everyone else is offline.");
    if (is == QLatin1String("waiting"))
        return SharedWorldsDialog::tr("The others get it when Portal is back online.");
    if (is == QLatin1String("closed"))
        return SharedWorldsDialog::tr("You can join when someone opens it.");
    if (is == QLatin1String("played") && !who.isEmpty() && !yes(w, "whoIsFriend"))
        return SharedWorldsDialog::tr("You and %1 aren't friends on Portal yet.").arg(who);
    if ((is == QLatin1String("missing") || is == QLatin1String("left")) && yes(w, "without") && !mayGoOn(w))
        return SharedWorldsDialog::tr("You can continue without it from %1.").arg(when(number(w, "withoutFrom")));
    if (is == QLatin1String("missing"))
        return yes(w, "sealed")         ? SharedWorldsDialog::tr("You can open it once a friend who has the key is online with you.")
               : yes(w, "unasked")      ? SharedWorldsDialog::tr("You appear offline, so Portal can't get it from your friends.")
               : !yes(w, "whoIsFriend") ? SharedWorldsDialog::tr("You and %1 aren't friends on Portal, so it can't come from their PC.").arg(who)
                                        : SharedWorldsDialog::tr("It downloads when you're both online.");
    if (is == QLatin1String("over"))
        return {};
    if (number(w, "lastAt") <= 0)
        return SharedWorldsDialog::tr("Nobody has played it yet.");
    return yes(w, "lastMine") ? SharedWorldsDialog::tr("You played last, on %1.").arg(when(number(w, "lastAt"))) : SharedWorldsDialog::tr("%1 played last, on %2.").arg(word(w, "lastBy"), when(number(w, "lastAt")));
}

// The one thing to do next: its key and its words. Both are empty when there is nothing but to wait.
std::pair<QString, QString> nextFor(const QVariantMap& w)
{
    const QString is = word(w, "state");
    const QString who = word(w, "who");
    const auto add = [&] { return std::pair{ QStringLiteral("add"), SharedWorldsDialog::tr("Add %1 as a friend").arg(who) }; };
    const auto without = [] { return std::pair{ QStringLiteral("without"), SharedWorldsDialog::tr("Continue without it...") }; };
    if (is == QLatin1String("offered"))
        return word(w, "offered") == QLatin1String("carry") ? std::pair{ QStringLiteral("host"), SharedWorldsDialog::tr("Join and host") } : std::pair{ QStringLiteral("accept"), SharedWorldsDialog::tr("Accept") };
    if (is == QLatin1String("noDrive"))
        return { QStringLiteral("drive"), SharedWorldsDialog::tr("Connect Google Drive...") };
    if (is == QLatin1String("noPlace"))
        return { QStringLiteral("play"), SharedWorldsDialog::tr("Choose an instance...") };
    if (is == QLatin1String("free"))
        return { QStringLiteral("play"), SharedWorldsDialog::tr("Play") };
    if (is == QLatin1String("played"))
        return who.isEmpty() ? (yes(w, "without") ? without() : std::pair<QString, QString>()) : yes(w, "whoIsFriend") ? std::pair{ QStringLiteral("join"), SharedWorldsDialog::tr("Join") } : add();
    if (is == QLatin1String("missing") || is == QLatin1String("left")) {
        if (mayGoOn(w))
            return without();
        if (is == QLatin1String("missing") && !who.isEmpty() && !yes(w, "whoIsFriend"))
            return add();
    }
    if (is == QLatin1String("offline") && yes(w, "alone"))
        return { QStringLiteral("alone"), SharedWorldsDialog::tr("Play anyway...") };
    if (is == QLatin1String("question"))
        return { QStringLiteral("question"), SharedWorldsDialog::tr("Choose...") };
    if (is == QLatin1String("unclear"))
        return yes(w, "gone") ? std::pair{ QStringLiteral("letGo"), SharedWorldsDialog::tr("Continue without it") } : std::pair{ QStringLiteral("again"), SharedWorldsDialog::tr("Check again") };
    if (is == QLatin1String("over"))
        return { QStringLiteral("over"), SharedWorldsDialog::tr("Choose...") };
    return {};
}

// What somebody in it may do, and how far their copy is.
QString standingOf(const QVariantMap& person, int newest)
{
    const bool carries = yes(person, "carries");
    if (!yes(person, "agreed"))
        return carries ? SharedWorldsDialog::tr("Invited to host, no answer yet") : SharedWorldsDialog::tr("Invited to join, no answer yet");
    if (yes(person, "out"))
        return SharedWorldsDialog::tr("Has it open now");
    if (!carries || newest == 0)
        return {};
    const int has = person.value(QStringLiteral("has")).toInt();
    return has == 0 ? SharedWorldsDialog::tr("Has no copy yet") : has >= newest ? SharedWorldsDialog::tr("Has the latest save") : SharedWorldsDialog::tr("%n save(s) behind", "", newest - has);
}

QLabel* wrapped(QWidget* parent, bool bold = false)
{
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    if (bold) {
        QFont font = label->font();
        font.setBold(true);
        label->setFont(font);
    }
    return label;
}

QTreeWidget* table(const QStringList& columns, QWidget* parent)
{
    auto* tree = new QTreeWidget(parent);
    tree->setHeaderLabels(columns);
    tree->setRootIsDecorated(false);
    tree->setAlternatingRowColors(true);
    tree->setAllColumnsShowFocus(true);
    tree->header()->setStretchLastSection(false);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int i = 1; i < columns.size(); i++)
        tree->header()->setSectionResizeMode(i, QHeaderView::ResizeToContents);
    return tree;
}

QComboBox* accessBox(QWidget* parent)
{
    auto* box = new QComboBox(parent);
    box->addItem(SharedWorldsDialog::tr("No access"), QString());
    box->addItem(SharedWorldsDialog::tr("Can join"), QStringLiteral("play"));
    box->addItem(SharedWorldsDialog::tr("Can host"), QStringLiteral("carry"));
    return box;
}

// 1 for `go`, 0 for `stay`, -1 when it was only closed.
int choose(QWidget* parent, const QString& title, const QString& text, const QString& go, const QString& stay, bool careful)
{
    QMessageBox box(careful ? QMessageBox::Warning : QMessageBox::Question, title, title, QMessageBox::NoButton, parent);
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(text);
    auto* first = box.addButton(go, QMessageBox::AcceptRole);
    QPushButton* second = stay.isEmpty() ? nullptr : box.addButton(stay, QMessageBox::ActionRole);
    auto* close = box.addButton(QMessageBox::Cancel);
    box.setEscapeButton(close);
    if (careful)
        box.setDefaultButton(close);
    else
        box.setDefaultButton(first);
    box.exec();
    return box.clickedButton() == first ? 1 : second && box.clickedButton() == second ? 0 : -1;
}
}  // namespace

// ---- the list of worlds

SharedWorldsDialog::SharedWorldsDialog(Portal::Window* backend, QWidget* parent) : QDialog(parent), m_backend(backend), m_worlds(SharedWorlds::of(backend))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Shared Worlds"));
    auto* column = new QVBoxLayout(this);
    auto* row = new QHBoxLayout;
    m_list = table({ tr("World"), tr("State") }, this);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setMinimumWidth(330);
    row->addWidget(m_list, 1);

    m_side = new QGroupBox(this);
    auto* side = new QVBoxLayout(m_side);
    m_state = wrapped(m_side, true);
    m_detail = wrapped(m_side);
    m_bar = new QProgressBar(m_side);
    side->addWidget(m_state);
    side->addWidget(m_detail);
    side->addWidget(m_bar);
    auto* goRow = new QHBoxLayout;
    m_go = new QPushButton(m_side);
    m_other = new QPushButton(m_side);
    m_leave = new QPushButton(m_side);
    goRow->addWidget(m_go);
    goRow->addWidget(m_other);
    goRow->addStretch(1);
    goRow->addWidget(m_leave);
    side->addLayout(goRow);
    side->addWidget(new QLabel(tr("Members"), m_side));
    m_people = table({ tr("Name"), tr("Copy"), tr("Access") }, m_side);
    m_people->setSelectionMode(QAbstractItemView::NoSelection);
    side->addWidget(m_people, 2);
    auto* savesRow = new QHBoxLayout;
    savesRow->addWidget(new QLabel(tr("Earlier saves"), m_side), 1);
    m_restore = new QPushButton(tr("&Restore..."), m_side);
    savesRow->addWidget(m_restore);
    side->addLayout(savesRow);
    m_saves = table({ tr("Saved"), tr("By") }, m_side);
    side->addWidget(m_saves, 1);
    row->addWidget(m_side, 2);
    column->addLayout(row, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto* share = buttons->addButton(tr("&Share a world..."), QDialogButtonBox::ActionRole);
    auto* drive = buttons->addButton(tr("&Google Drive..."), QDialogButtonBox::ActionRole);
    column->addWidget(buttons);
    resize(900, 540);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(share, &QPushButton::clicked, this, [this] { (new ShareWorldDialog(m_worlds, this))->open(); });
    connect(drive, &QPushButton::clicked, this, [this] { (new DriveDialog(m_worlds, this))->open(); });
    drive->setVisible(SharedWorlds::driveOffered() || SharedWorlds::anyEnded());
    share->setEnabled(m_worlds->available());
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &SharedWorldsDialog::fillOne);
    connect(m_list, &QTreeWidget::itemDoubleClicked, this, [this] {
        if (m_go->isVisible())
            m_go->click();
    });
    connect(m_go, &QPushButton::clicked, this, [this] { act(m_go->property("key").toString()); });
    connect(m_other, &QPushButton::clicked, this, [this] { act(m_other->property("key").toString()); });
    connect(m_leave, &QPushButton::clicked, this, [this] { act(word(m_world, "state") == QLatin1String("offered") ? QStringLiteral("decline") : yes(m_world, "mine") ? QStringLiteral("end") : QStringLiteral("leave")); });
    connect(m_saves, &QTreeWidget::itemSelectionChanged, this, [this] { m_restore->setEnabled(m_saves->currentItem() && m_saves->currentItem()->isSelected()); });
    connect(m_restore, &QPushButton::clicked, this, [this] {
        const QVariantMap save = m_saves->currentItem() ? m_saves->currentItem()->data(0, SaveRole).toMap() : QVariantMap();
        if (!save.isEmpty())
            ask(m_worlds, chosen(), save.contains(QStringLiteral("batch")) ? QStringLiteral("undo") : QStringLiteral("back"), this, save);
    });
    connect(m_worlds, &SharedWorlds::changed, this, &SharedWorldsDialog::fill);
    connect(m_worlds, &SharedWorlds::idsChanged, this, &SharedWorldsDialog::fill);
    connect(m_worlds, &SharedWorlds::pastKnown, this, [this](const QString& id, const QVariantList& evenings) {
        if (id != chosen())
            return;
        m_past = evenings;
        fillOne();
    });
    // Going on without somebody's save is possible from a certain moment on.
    auto* clock = new QTimer(this);
    connect(clock, &QTimer::timeout, this, &SharedWorldsDialog::fill);
    clock->start(30000);
    fill();
}

QString SharedWorldsDialog::chosen() const
{
    return m_list->currentItem() ? m_list->currentItem()->data(0, IdRole).toString() : QString();
}

void SharedWorldsDialog::showWorld(const QString& id)
{
    for (int i = 0; i < m_list->topLevelItemCount(); i++) {
        if (m_list->topLevelItem(i)->data(0, IdRole).toString() == id)
            m_list->setCurrentItem(m_list->topLevelItem(i));
    }
}

void SharedWorldsDialog::fill()
{
    const QString was = chosen();
    {
        const QSignalBlocker still(m_list);
        m_list->clear();
        for (const QString& id : m_worlds->ids()) {
            const QVariantMap world = m_worlds->world(id);
            auto* item = new QTreeWidgetItem(m_list, { word(world, "name"), stateOf(world) });
            item->setIcon(0, QIcon::fromTheme("worlds"));
            item->setData(0, IdRole, id);
            if (id == was)
                m_list->setCurrentItem(item);
        }
        if (!m_list->currentItem() && m_list->topLevelItemCount() > 0)
            m_list->setCurrentItem(m_list->topLevelItem(0));
        if (m_list->topLevelItemCount() == 0) {
            auto* none = new QTreeWidgetItem(m_list, { m_worlds->available() ? tr("No shared worlds yet") : tr("Sign in to Portal first"), QString() });
            none->setFlags(Qt::NoItemFlags);
        }
    }
    fillOne();
}

void SharedWorldsDialog::fillOne()
{
    const QString id = chosen();
    if (id != m_pastOf) {
        m_pastOf = id;
        m_past.clear();
        if (!id.isEmpty())
            m_worlds->askPast(id);
    }
    m_world = id.isEmpty() ? QVariantMap() : m_worlds->world(id);
    const bool there = !m_world.isEmpty();
    const bool mine = yes(m_world, "mine");
    const bool offered = word(m_world, "state") == QLatin1String("offered");
    m_side->setTitle(there ? word(m_world, "name") : tr("Play a world together"));
    m_state->setText(stateOf(m_world));
    m_state->setVisible(there);
    QStringList about;
    if (there) {
        about.append(detailOf(m_world));
        const QString place = word(m_world, "instanceName");
        const QString game = gameOf(m_world);
        if (!place.isEmpty())
            about.append(tr("Played in %1. %2").arg(place, game));
        else if (!game.isEmpty())
            about.append(game);
    } else {
        about.append(tr("You and your friends take turns hosting the world. The others join whoever has it open, and everyone gets the changes. Only one person can have it open at a time."));
    }
    about.removeAll(QString());
    m_detail->setText(about.join(QLatin1Char('\n')));

    const QString is = word(m_world, "state");
    const bool giving = !word(m_world, "givingTo").isEmpty();
    m_bar->setVisible(there && (giving || is == QLatin1String("getting") || is == QLatin1String("saving") || is == QLatin1String("starting")));
    const double part = number(m_world, giving ? "givingProgress" : "progress");
    m_bar->setRange(0, part > 0 ? 100 : 0);
    m_bar->setValue(qRound(part * 100));

    const auto [key, text] = nextFor(m_world);
    m_go->setText(text);
    m_go->setProperty("key", key);
    m_go->setVisible(!key.isEmpty());
    const bool onlyJoin = offered && word(m_world, "offered") == QLatin1String("carry");
    m_other->setText(tr("Only join"));
    m_other->setProperty("key", QStringLiteral("accept"));
    m_other->setVisible(onlyJoin);
    m_leave->setText(offered ? tr("No thanks") : mine ? tr("Stop sharing...") : tr("Leave..."));
    m_leave->setVisible(there && is != QLatin1String("over"));

    m_people->clear();
    const int newest = m_world.value(QStringLiteral("number")).toInt();
    const auto addPerson = [&](const QVariantMap& person, const QString& standing) {
        const QString name = word(person, "name");
        auto* item = new QTreeWidgetItem(m_people, { yes(person, "me") ? tr("%1 (you)").arg(name) : name, standing });
        if (yes(person, "owner")) {
            item->setText(2, tr("Owner"));
        } else if (!mine) {
            item->setText(2, yes(person, "carries") ? tr("Can host") : tr("Can join"));
        } else {
            auto* box = accessBox(m_people);
            const QString may = person.contains(QStringLiteral("may")) ? word(person, "may") : yes(person, "carries") ? QStringLiteral("carry") : QStringLiteral("play");
            box->setCurrentIndex(std::max(0, box->findData(may)));
            const QString who = word(person, "id");
            // Not from inside the box's own signal: the list is made again when the answer comes.
            connect(
                box, &QComboBox::activated, this,
                [this, id, who, box] {
                    const QString now = box->currentData().toString();
                    if (now.isEmpty())
                        m_worlds->unlet(id, who);
                    else
                        m_worlds->let(id, who, now == QLatin1String("carry"));
                },
                Qt::QueuedConnection);
            m_people->setItemWidget(item, 2, box);
        }
    };
    QStringList in;
    for (const QVariant& one : m_world.value(QStringLiteral("people")).toList()) {
        in.append(word(one.toMap(), "id"));
        addPerson(one.toMap(), standingOf(one.toMap(), newest));
    }
    if (mine) {
        for (const QVariant& one : m_worlds->friendsFor(id)) {
            if (!in.contains(word(one.toMap(), "id")))
                addPerson(one.toMap(), {});
        }
    }

    m_saves->clear();
    // The first is the save everybody plays on now.
    for (qsizetype i = 1; i < m_past.size(); i++) {
        const QVariantMap save = m_past.at(i).toMap();
        auto* item = new QTreeWidgetItem(m_saves, { when(number(save, "at")), word(save, "by") });
        item->setData(0, SaveRole, save);
    }
    for (const QVariant& one : m_world.value(QStringLiteral("aside")).toList()) {
        const QVariantMap left = one.toMap();
        auto* item = new QTreeWidgetItem(m_saves, { when(number(left, "at")), tr("%n save(s) left out", "", left.value(QStringLiteral("saves")).toInt()) });
        item->setData(0, SaveRole, left);
    }
    m_restore->setEnabled(false);
    for (QWidget* side : { static_cast<QWidget*>(m_people), static_cast<QWidget*>(m_saves) })
        side->setEnabled(there);
}

void SharedWorldsDialog::act(const QString& key)
{
    const QString id = chosen();
    if (id.isEmpty())
        return;
    if (key == QLatin1String("play"))
        m_worlds->play(id);
    else if (key == QLatin1String("join"))
        m_worlds->join(id);
    else if (key == QLatin1String("again"))
        m_worlds->again(id);
    else if (key == QLatin1String("letGo"))
        m_worlds->letGo(id);
    else if (key == QLatin1String("host") || key == QLatin1String("accept"))
        m_worlds->agree(id, true, key == QLatin1String("host"));
    else if (key == QLatin1String("decline"))
        m_worlds->agree(id, false, false);
    else if (key == QLatin1String("add"))
        Portal::Friends::forWindow(m_backend)->add(word(m_world, "who"), word(m_world, "whoId"));
    else if (key == QLatin1String("drive"))
        (new DriveDialog(m_worlds, this))->open();
    else
        ask(m_worlds, id, key, this);
}

// ---- questions

void SharedWorldsDialog::ask(SharedWorlds* worlds, const QString& id, const QString& what, QWidget* parent, const QVariantMap& extra)
{
    const QVariantMap w = worlds->world(id);
    if (w.isEmpty())
        return;
    const QString name = word(w, "name");
    const QString who = word(w, "who");
    const bool mine = yes(w, "mine");
    const int here = w.value(QStringLiteral("here")).toInt();
    if (what == QLatin1String("without")) {
        const int behind = std::max(1, w.value(QStringLiteral("number")).toInt() - here);
        const QString why = who.isEmpty()                                   ? tr("Someone has %1 open, or their PC disconnected while they were playing.").arg(name)
                            : word(w, "state") == QLatin1String("left") ? tr("%1's PC disconnected while they had %2 open. Anything built since then is only on their PC.").arg(who, name)
                                                                            : tr("The latest save of %1 is only on %2's PC. The one on this PC is %n save(s) older.", "", behind).arg(name, who);
        if (choose(parent, who.isEmpty() ? tr("Continue without the latest save?") : tr("Continue without %1's latest save?").arg(who),
                   why + QLatin1Char(' ') + tr("If you continue now, everyone continues from the save on this PC. Theirs isn't lost. It becomes a separate world.") +
                       (mine ? QLatin1Char(' ') + tr("You can undo this for 30 days.") : QString()),
                   tr("Continue without it"), {}, false) == 1)
            worlds->goOnWithout(id);
    } else if (what == QLatin1String("alone")) {
        if (choose(parent, tr("Play %1 without Portal?").arg(name),
                   tr("Portal can't check if someone else is playing it. If no one is, your progress syncs when Portal is back online. If someone is, yours becomes a separate world."), tr("Play anyway"), {}, false) == 1)
            worlds->playUnseen(id);
    } else if (what == QLatin1String("question")) {
        const QStringList damage = w.value(QStringLiteral("damage")).toStringList();
        QString text = tr("Use this save, or go back to the one before it? If you use it, everyone continues from it. If you go back, it stays on this PC as a separate world.");
        if (!damage.isEmpty())
            text += QStringLiteral("\n\n") + tr("Portal checked this save and found:") + QLatin1Char('\n') + damage.mid(0, 4).join(QLatin1Char('\n'));
        const int answer = choose(parent, tr("Minecraft closed unexpectedly in %1").arg(name), text, tr("Use this save"), tr("Go back"), !damage.isEmpty());
        if (answer == 1)
            worlds->useEvening(id);
        else if (answer == 0)
            worlds->leaveEvening(id);
    } else if (what == QLatin1String("back")) {
        if (choose(parent, tr("Restore an earlier save?"),
                   tr("%1 goes back to how it was on %2, for everyone. The newer saves stay on this PC for now, so you can undo this.").arg(name, when(number(extra, "at"))), tr("Restore"), {}, true) == 1)
            worlds->goBack(id, word(extra, "mark"));
    } else if (what == QLatin1String("undo")) {
        if (choose(parent, tr("Restore %n save(s)?", "", extra.value(QStringLiteral("saves")).toInt()),
                   tr("%1 goes back to where it was before someone continued without it, for everyone. What was played since is kept too, so you can undo this.").arg(name), tr("Restore"), {}, false) == 1)
            worlds->bringBack(id, extra.value(QStringLiteral("batch")).toInt());
    } else if (what == QLatin1String("end")) {
        QString text = here > 0 ? tr("It stays on your PC as your own world. Friends who can host keep their copy, and Portal can't delete it from their PCs.") : tr("There is no copy of it on this PC.");
        if (here > 0 && yes(w, "inMyDrive") && word(worlds->drive(), "state") == QLatin1String("connected"))
            text += QLatin1Char(' ') + tr("Your copy in Google Drive stays for 30 days.");
        if (choose(parent, tr("Stop sharing %1?").arg(name), text, tr("Stop sharing"), {}, true) == 1)
            worlds->end(id);
    } else if (what == QLatin1String("leave")) {
        if (choose(parent, tr("Leave %1?").arg(name),
                   yes(w, "carries") ? tr("The others keep playing without you. You can keep your copy as your own world or delete it.")
                                     : tr("The others keep playing without you. %1 can add you again.").arg(word(w, "ownerName")),
                   tr("Leave"), {}, true) == 1)
            worlds->agree(id, false, false);
    } else if (what == QLatin1String("over")) {
        if (here > 0) {
            const int answer = choose(parent, tr("%1 is no longer shared with you").arg(name),
                                      tr("You can keep the copy on this PC as your own world in Singleplayer, or delete it. Deleting it can't be undone."), tr("Keep as my own world"), tr("Delete it"), false);
            if (answer == 1)
                worlds->keepAsOwn(id);
            else if (answer == 0)
                worlds->forget(id);
        } else {
            QMessageBox::information(parent, tr("Shared Worlds"), tr("%1 is no longer shared with you. There is no copy of it on this PC.").arg(name));
            worlds->forget(id);
        }
    } else if (what == QLatin1String("scripts")) {
        const QString title = tr("%1 needs the same pack").arg(name);
        const QString text = tr("You have the same mods, but different pack scripts and default settings, and those change the rules of the world. Portal can't copy them from another PC, so get the same version of the pack as the others.");
        if (!mine) {
            QMessageBox::information(parent, title, text);
        } else if (choose(parent, title, text + QLatin1Char(' ') + tr("If you changed them on purpose, you can still play, but the others need the same changes to open it."), tr("Play anyway"), {}, true) == 1) {
            worlds->playAsIs(id);
        }
    }
}

void SharedWorldsDialog::askPlace(SharedWorlds* worlds, const QString& id, const QVariantList& options, QWidget* parent)
{
    // One that ended is not among the shared ones any more, and comes back out of Google Drive.
    QVariantMap world = worlds->world(id);
    const bool ended = world.isEmpty();
    if (ended) {
        for (const QVariant& one : worlds->drive().value(QStringLiteral("resting")).toList()) {
            if (word(one.toMap(), "id") == id)
                world = one.toMap();
        }
    }
    const QString game = gameOf(world);
    const QString make = tr("Create an instance for it");
    QStringList names;
    for (const QVariant& value : options) {
        const QVariantMap one = value.toMap();
        const QString fit = word(one, "fit");
        names.append(tr("%1 (%2)").arg(word(one, "name"), fit == QLatin1String("pack") ? tr("the same pack") : fit == QLatin1String("loader") ? tr("same version and mod loader") : tr("same version, another mod loader")));
    }
    names.append(make);
    const QString text = ended ? tr("It's added to your own worlds in the instance you choose, and nothing that's there is replaced.")
                               : tr("The world is added to the instance you choose. If the mods don't match, Portal sets up a separate instance with the right ones.");
    bool ok = false;
    const QString picked = QInputDialog::getItem(parent, tr("Choose an instance for %1").arg(word(world, "name")), (game.isEmpty() ? QString() : tr("It runs %1.").arg(game) + QLatin1Char(' ')) + text, names, 0, false, &ok);
    const qsizetype at = names.indexOf(picked);
    if (ok && at == names.size() - 1) {
        worlds->placeAnswered(id, true);
        worlds->makePlace(id);
        return;
    }
    if (ok && at >= 0)
        worlds->setPlace(id, word(options.at(at).toMap(), "instanceId"));
    worlds->placeAnswered(id, false);
}

// ---- sharing one

ShareWorldDialog::ShareWorldDialog(SharedWorlds* worlds, QWidget* parent) : QDialog(parent), m_worlds(worlds)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Share a World"));
    auto* column = new QVBoxLayout(this);
    auto* about = wrapped(this);
    about->setText(tr("You and your friends take turns hosting the world. Everyone who can host gets a copy of it and can keep it. The others join whoever has it open."));
    column->addWidget(about);
    auto* form = new QFormLayout;
    m_instance = new QComboBox(this);
    m_world = new QComboBox(this);
    form->addRow(tr("&Instance:"), m_instance);
    form->addRow(tr("&World:"), m_world);
    column->addLayout(form);
    m_friends = table({ tr("Friend"), tr("Access") }, this);
    m_friends->setSelectionMode(QAbstractItemView::NoSelection);
    column->addWidget(m_friends, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_share = buttons->addButton(tr("Share world"), QDialogButtonBox::AcceptRole);
    column->addWidget(buttons);
    resize(440, 420);

    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); i++) {
        BaseInstance* instance = list->at(i);
        if (qobject_cast<MinecraftInstance*>(instance))
            m_instance->addItem(instance->name(), instance->id());
    }
    for (const QVariant& one : m_worlds->friendsFor({})) {
        const QVariantMap person = one.toMap();
        auto* item = new QTreeWidgetItem(m_friends, { word(person, "name") });
        auto* box = accessBox(m_friends);
        m_friends->setItemWidget(item, 1, box);
        m_may.append({ word(person, "id"), box });
        connect(box, &QComboBox::currentIndexChanged, this, &ShareWorldDialog::updateButton);
    }
    if (m_may.isEmpty()) {
        auto* none = new QTreeWidgetItem(m_friends, { tr("Add friends in the Friends panel first") });
        none->setFlags(Qt::NoItemFlags);
    }
    connect(m_instance, &QComboBox::currentIndexChanged, this, &ShareWorldDialog::fillWorlds);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        QVariantList people;
        for (const auto& [id, box] : m_may) {
            if (const QString may = box->currentData().toString(); !may.isEmpty())
                people.append(QVariantMap{ { QStringLiteral("id"), id }, { QStringLiteral("carries"), may == QLatin1String("carry") } });
        }
        m_worlds->share(m_instance->currentData().toString(), m_world->currentData().toString(), m_world->currentText(), people);
        accept();
    });
    fillWorlds();
}

void ShareWorldDialog::fillWorlds()
{
    m_world->clear();
    const QString id = m_instance->currentData().toString();
    if (auto* instance = qobject_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(id))) {
        WorldList* worlds = instance->worldList();
        worlds->update();
        const QStringList shared = m_worlds->foldersIn(id);
        for (qsizetype i = 0; i < worlds->size(); i++) {
            const World& world = (*worlds)[i];
            if (!shared.contains(world.folderName()))
                m_world->addItem(world.name(), world.folderName());
        }
    }
    updateButton();
}

void ShareWorldDialog::updateButton()
{
    const bool anybody = std::any_of(m_may.begin(), m_may.end(), [](const auto& one) { return one.second->currentIndex() > 0; });
    m_share->setEnabled(anybody && m_world->currentIndex() >= 0);
    m_world->setEnabled(m_world->count() > 0);
}

// ---- Google Drive

DriveDialog::DriveDialog(SharedWorlds* worlds, QWidget* parent) : QDialog(parent), m_worlds(worlds)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Google Drive"));
    auto* column = new QVBoxLayout(this);
    auto* about = wrapped(this);
    about->setText(tr("Friends can play your shared worlds while your PC is off. The latest save of each world is kept in your Google Drive, and Portal gets it from there.\n\n"
                      "Portal sees only its own folder. A world takes up its full size once, then only what changes, and 2 GB always stay free. "
                      "The worlds are encrypted: only friends who can host can open them. Google could too, because the key is in your Drive. "
                      "Friends may see the name, the picture and perhaps the address of your Google account."));
    column->addWidget(about);
    auto* row = new QHBoxLayout;
    m_state = wrapped(this, true);
    m_connect = new QPushButton(this);
    row->addWidget(m_state, 1);
    row->addWidget(m_connect);
    column->addLayout(row);

    m_ended = new QGroupBox(tr("Worlds that ended"), this);
    auto* ended = new QVBoxLayout(m_ended);
    auto* note = wrapped(m_ended);
    note->setText(tr("When a shared world ends, your copy stays in Google Drive for 30 days."));
    ended->addWidget(note);
    m_list = table({ tr("World"), tr("Until"), tr("Size") }, m_ended);
    ended->addWidget(m_list, 1);
    auto* endedRow = new QHBoxLayout;
    m_get = new QPushButton(m_ended);
    m_before = new QPushButton(tr("Get the save before it"), m_ended);
    m_delete = new QPushButton(tr("Delete now..."), m_ended);
    endedRow->addWidget(m_get);
    endedRow->addWidget(m_before);
    endedRow->addWidget(m_delete);
    endedRow->addStretch(1);
    ended->addLayout(endedRow);
    column->addWidget(m_ended, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    column->addWidget(buttons);
    resize(520, 380);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_connect, &QPushButton::clicked, this, [this] {
        const QString state = word(m_worlds->drive(), "state");
        if (state == QLatin1String("connecting"))
            m_worlds->stopConnectingDrive();
        else if (state == QLatin1String("connected"))
            leave();
        else
            m_worlds->connectDrive();
    });
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &DriveDialog::fill, Qt::QueuedConnection);
    connect(m_get, &QPushButton::clicked, this, [this] {
        const QVariantMap world = chosen();
        const QString id = word(world, "id");
        if (yes(world, "empty"))
            m_worlds->dropRest(id);
        else if (yes(world, "getting") || yes(world, "wanted"))
            stopBack(m_worlds, id, this);
        else
            m_worlds->getBack(id);
    });
    connect(m_before, &QPushButton::clicked, this, [this] { m_worlds->getBefore(word(chosen(), "id")); });
    connect(m_delete, &QPushButton::clicked, this, &DriveDialog::remove);
    connect(m_worlds, &SharedWorlds::driveChanged, this, &DriveDialog::fill);
    connect(m_worlds, &SharedWorlds::driveLeft, this, [this](bool gone) {
        if (gone)
            return;
        const QVariantList only = m_worlds->drive().value(QStringLiteral("only")).toList();
        if (only.isEmpty()) {
            QMessageBox::warning(this, windowTitle(), tr("Google didn't answer, so not everything there is deleted yet. Try again in a moment."));
            return;
        }
        QStringList names;
        for (const QVariant& one : only)
            names.append(word(one.toMap(), "name"));
        const int answer = choose(this, tr("%n world(s) aren't fully on this PC", "", static_cast<int>(only.size())),
                                  tr("Portal hasn't deleted anything in Google Drive. Get these worlds first, or leave them there.") + QStringLiteral("\n\n") + names.join(QLatin1Char('\n')), tr("Get them first"),
                                  tr("Leave them there and disconnect"), false);
        if (answer == 1)
            m_worlds->getFirst();
        else if (answer == 0)
            m_worlds->leaveDrive(false);
    });
    fill();
}

QVariantMap DriveDialog::chosen() const
{
    return m_list->currentItem() ? m_list->currentItem()->data(0, SaveRole).toMap() : QVariantMap();
}

void DriveDialog::fill()
{
    const QVariantMap drive = m_worlds->drive();
    const QString state = word(drive, "state");
    const int kept = drive.value(QStringLiteral("worlds")).toInt();
    const QString address = word(drive, "address");
    m_state->setText(state == QLatin1String("connecting")  ? tr("Finish in your browser. This window continues automatically.")
                     : state == QLatin1String("lost")      ? tr("Google disconnected %1. Friends can only keep playing while your PC is on.").arg(address)
                     : state == QLatin1String("connected") ? (kept > 0 ? tr("Connected as %1. %n world(s) from this PC are stored there, %2.", "", kept).arg(address, Classic::size(number(drive, "bytes"))) : tr("Connected as %1.").arg(address))
                     : word(drive, "problem").isEmpty()    ? tr("Not connected.")
                                                           : word(drive, "problem"));
    m_connect->setText(state == QLatin1String("connecting") ? tr("Cancel") : state == QLatin1String("lost") ? tr("Connect again") : state == QLatin1String("connected") ? tr("Disconnect...") : tr("Connect"));
    m_connect->setEnabled(!yes(drive, "leaving") && yes(drive, "offered"));

    const QVariantList resting = drive.value(QStringLiteral("resting")).toList();
    m_ended->setVisible(!resting.isEmpty());
    const QString was = word(chosen(), "id");
    {
        const QSignalBlocker still(m_list);
        m_list->clear();
        for (const QVariant& one : resting) {
            const QVariantMap world = one.toMap();
            QString name = word(world, "name");
            if (yes(world, "getting"))
                name = word(world, "left").isEmpty() ? tr("%1 (getting it back)").arg(name) : tr("%1 (getting it back, %2 left)").arg(name, word(world, "left"));
            else if (yes(world, "empty"))
                name = tr("%1 (nothing left of it)").arg(name);
            auto* item = new QTreeWidgetItem(m_list, { name, day(number(world, "until")), Classic::size(number(world, "bytes")) });
            item->setToolTip(0, word(world, "problem"));
            item->setData(0, SaveRole, world);
            if (word(world, "id") == was)
                m_list->setCurrentItem(item);
        }
    }
    const QVariantMap world = chosen();
    const bool going = yes(world, "getting") || yes(world, "wanted");
    m_get->setText(yes(world, "empty") ? tr("Remove from this list") : going ? tr("Stop") : tr("Get it back"));
    m_get->setEnabled(!world.isEmpty());
    m_before->setVisible(yes(world, "offered"));
    m_delete->setEnabled(!world.isEmpty() && !yes(world, "empty") && (yes(world, "connected") || yes(world, "here")));
}

// Stopped, the newest save isn't asked for any more. When it lies here and nowhere else, it goes with that.
void DriveDialog::stopBack(SharedWorlds* worlds, const QString& id, QWidget* parent)
{
    for (const QVariant& one : worlds->drive().value(QStringLiteral("resting")).toList()) {
        const QVariantMap world = one.toMap();
        if (word(world, "id") != id)
            continue;
        const QString name = word(world, "name");
        const bool older = !qFuzzyIsNull(number(world, "before"));
        if (yes(world, "here")) {
            const QString text = older ? tr("The newest save of %1 is only on this PC, and Portal can't get it back after this. An older save stays in Google Drive for now.").arg(name)
                                       : tr("This is the only complete copy of %1, and it's on this PC. Once it's deleted, Portal can't get the world back.").arg(name);
            if (choose(parent, older ? tr("Delete the newest save?") : tr("Delete the only copy?"), text, tr("Stop and delete"), {}, true) != 1)
                return;
        } else if (older && choose(parent, tr("Stop getting %1 back?").arg(name), tr("Google Drive also has an older save. Both stay there until %1, and you can get them back until then.").arg(day(number(world, "until"))), tr("Stop"), {}, false) != 1) {
            return;
        }
        worlds->stopBack(id);
        return;
    }
}

void DriveDialog::leave()
{
    if (m_worlds->drive().value(QStringLiteral("worlds")).toInt() == 0) {
        if (choose(this, tr("Disconnect Google Drive?"), tr("Your worlds stay on this PC. Friends can only get them while it's on."), tr("Disconnect"), {}, false) == 1)
            m_worlds->leaveDrive(false);
        return;
    }
    const int answer = choose(this, tr("Disconnect Google Drive?"),
                              tr("Your worlds stay on this PC. Friends can only get them while it's on. Portal can also delete the copies in Google Drive, and checks first that every world is on this PC."), tr("Disconnect"),
                              tr("Delete them and disconnect"), false);
    if (answer >= 0)
        m_worlds->leaveDrive(answer == 0);
}

void DriveDialog::remove()
{
    const QVariantMap world = chosen();
    const QString name = word(world, "name");
    const double older = number(world, "older");
    const double before = number(world, "before");
    QString text;
    if (yes(world, "here"))
        text = !qFuzzyIsNull(before) && !yes(world, "connected") ? tr("The newest save of %1 is only on this PC, and Portal can't get it back after this. An older save stays in Google Drive until %2.").arg(name, day(number(world, "until")))
               : !qFuzzyIsNull(before)                           ? tr("The newest save of %1 is only on this PC. It's deleted together with the older save in Google Drive, and Portal can't get the world back after this.").arg(name)
                                                                 : tr("This is the only complete copy of %1, and it's on this PC. Once it's deleted, Portal can't get the world back.").arg(name);
    else if (older > 0)
        text = tr("The newest saves of %1 are already gone. If you delete this one too, the save from %2 is left only on this PC.").arg(name, day(older));
    else
        text = tr("After that, Portal can't get %1 back. Worlds on this PC stay as they are.").arg(name);
    if (choose(this, tr("Delete %1 for good?").arg(name), text, tr("Delete now"), {}, true) == 1)
        m_worlds->dropRest(word(world, "id"));
}
