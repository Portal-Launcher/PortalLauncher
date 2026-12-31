// SPDX-License-Identifier: GPL-3.0-only
#include "JoinDialogs.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "Application.h"
#include "ClassicWords.h"
#include "icons/IconList.h"
#include "ui/shell/JoinMods.h"
#include "ui/shell/TogetherBackend.h"

using namespace Classic;

namespace {
QLabel* wrapped(QWidget* parent)
{
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}
QLabel* heading(QWidget* parent)
{
    auto* label = wrapped(parent);
    QFont bold = label->font();
    bold.setBold(true);
    label->setFont(bold);
    return label;
}
}  // namespace

// ---- which instance

ChooseInstanceDialog::ChooseInstanceDialog(Portal::Together* together, const QString& friendName, const QVariantMap& game, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Join %1").arg(friendName));
    auto* column = new QVBoxLayout(this);
    auto* title = heading(this);
    auto* detail = wrapped(this);
    column->addWidget(title);
    column->addWidget(detail);
    m_list = new QListWidget(this);
    m_list->setAlternatingRowColors(true);
    column->addWidget(m_list, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto* join = buttons->addButton(tr("Join"), QDialogButtonBox::AcceptRole);
    column->addWidget(buttons);

    QStringList wanted;
    if (const QString version = word(game, "minecraft"); !version.isEmpty())
        wanted.append(tr("Minecraft %1").arg(version));
    if (const QString loader = word(game, "loaderName"); !loader.isEmpty())
        wanted.append(loader);
    const QString version = wanted.join(QStringLiteral(", "));
    const QString pack = word(game, "name");
    for (const QVariant& value : together->choices(game)) {
        const QVariantMap one = value.toMap();
        const QString fit = word(one, "fit");
        const QString how = fit == QLatin1String("pack")     ? tr("the same pack")
                            : fit == QLatin1String("loader") ? tr("same version and loader")
                                                             : tr("same version, but another loader, so mods may not match");
        auto* item = new QListWidgetItem(APPLICATION->icons()->getIcon(word(one, "icon")), tr("%1 (%2)").arg(word(one, "name"), how), m_list);
        item->setData(Qt::UserRole, word(one, "instanceId"));
    }
    if (m_list->count() > 0) {
        m_list->setCurrentRow(0);
        title->setText(tr("Which instance joins %1?").arg(friendName));
        detail->setText(tr("%1 is playing %2. The game has to be the same on both sides, mods included.").arg(friendName, pack.isEmpty() ? version : version.isEmpty() ? pack : tr("%1 (%2)").arg(pack, version)));
    } else {
        m_list->hide();
        join->hide();
        title->setText(tr("Nothing here can join %1 yet").arg(friendName));
        detail->setText(tr("%1 is playing on %2, and none of your instances has that game version. Make one with the same version and loader, then join again.").arg(friendName, version));
    }
    // One that is published can be had from the site it is on.
    if (const QString key = word(game, "pack"); key.startsWith(QLatin1String("mr:")) || key.startsWith(QLatin1String("cf:")) || key.startsWith(QLatin1String("modrinth:")) || key.startsWith(QLatin1String("curseforge:"))) {
        auto* get = buttons->addButton(tr("Get the pack..."), QDialogButtonBox::ActionRole);
        connect(get, &QPushButton::clicked, this, [this] {
            m_pack = true;
            accept();
        });
    }
    connect(m_list, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    resize(440, m_list->count() > 0 ? 300 : 150);
}

QString ChooseInstanceDialog::instanceId() const
{
    return m_list->currentItem() ? m_list->currentItem()->data(Qt::UserRole).toString() : QString();
}

// ---- the mods of a world

JoinModsDialog::JoinModsDialog(Portal::JoinMods* join, QWidget* parent) : QDialog(parent), m_join(join)
{
    setAttribute(Qt::WA_DeleteOnClose);
    auto* column = new QVBoxLayout(this);
    m_title = heading(this);
    m_detail = wrapped(this);
    column->addWidget(m_title);
    column->addWidget(m_detail);
    m_bar = new QProgressBar(this);
    column->addWidget(m_bar);
    m_mods = new QTreeWidget(this);
    m_mods->setHeaderLabels({ tr("Mod"), tr("From"), tr("Version"), tr("Size") });
    m_mods->setRootIsDecorated(false);
    m_mods->setAlternatingRowColors(true);
    m_mods->header()->setStretchLastSection(false);
    m_mods->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int i = 1; i < 4; i++)
        m_mods->header()->setSectionResizeMode(i, QHeaderView::ResizeToContents);
    column->addWidget(m_mods, 1);
    m_looks = new QCheckBox(this);
    m_looks->setToolTip(tr("They only change your own game, such as performance, maps and lighting. You get in without them."));
    column->addWidget(m_looks);
    m_warning = wrapped(this);
    column->addWidget(m_warning);
    auto* buttons = new QDialogButtonBox(this);
    m_page = buttons->addButton(tr("Open page"), QDialogButtonBox::ActionRole);
    m_again = buttons->addButton(tr("Try again"), QDialogButtonBox::ActionRole);
    m_asIs = buttons->addButton(tr("Join without them"), QDialogButtonBox::ActionRole);
    m_get = buttons->addButton(tr("Get them and join"), QDialogButtonBox::ActionRole);
    m_back = buttons->addButton(tr("Not now"), QDialogButtonBox::RejectRole);
    m_get->setDefault(true);
    column->addWidget(buttons);
    resize(580, 400);

    connect(m_get, &QPushButton::clicked, m_join, &Portal::JoinMods::get);
    connect(m_asIs, &QPushButton::clicked, m_join, &Portal::JoinMods::goAnyway);
    connect(m_again, &QPushButton::clicked, m_join, &Portal::JoinMods::again);
    connect(buttons, &QDialogButtonBox::rejected, this, &JoinModsDialog::reject);
    connect(m_looks, &QCheckBox::toggled, this, [this](bool on) { m_join->setWithLooks(on); });
    connect(m_page, &QPushButton::clicked, this, [this] {
        if (const auto* item = m_mods->currentItem(); item && !item->data(0, Qt::UserRole).toString().isEmpty())
            m_join->openPage(item->data(0, Qt::UserRole).toString());
    });
    connect(m_mods, &QTreeWidget::itemSelectionChanged, this, [this] { m_page->setEnabled(m_mods->currentItem() && !m_mods->currentItem()->data(0, Qt::UserRole).toString().isEmpty()); });
    connect(m_join, &Portal::JoinMods::changed, this, &JoinModsDialog::fill);
    connect(m_join, &Portal::JoinMods::progressed, this, [this] {
        m_bar->setRange(0, m_join->progress() > 0 ? 1000 : 0);
        m_bar->setValue(qRound(m_join->progress() * 1000));
        if (m_join->phase() == QLatin1String("getting") && !m_join->stage().isEmpty())
            m_detail->setText(m_join->stage());
    });
    fill();
}

void JoinModsDialog::fill()
{
    const QString phase = m_join->phase();
    if (phase.isEmpty()) {
        QDialog::accept();
        return;
    }
    const bool offer = phase == QLatin1String("offer");
    const bool byHand = phase == QLatin1String("byHand");
    const bool getting = phase == QLatin1String("getting");
    const bool failed = phase == QLatin1String("failed");
    const bool named = !m_join->worldName().isEmpty();
    const QString place = named ? m_join->worldName() : tr("%1's world").arg(m_join->friendName());
    const QString asked = m_join->friendName().isEmpty() ? tr("your friends") : m_join->friendName();
    const int coming = m_join->fetchable() + m_join->byHand();
    setWindowTitle(tr("Join %1").arg(place));

    m_title->setText(phase == QLatin1String("asking") ? tr("Looking at what %1 runs").arg(place)
                     : getting                        ? tr("Getting ready for %1").arg(place)
                     : byHand                         ? tr("Some mods have to be downloaded by you")
                     : failed                         ? tr("The mods are not all here yet")
                     : coming > 0                     ? tr("%1 runs mods you don't have").arg(place)
                     : m_join->unknown() > 0          ? tr("Couldn't reach the mod sites")
                     : m_join->notListed() > 0        ? tr("Portal can't get the mods of %1").arg(place)
                     : m_join->targetNew()            ? tr("%1 needs another instance").arg(place)
                                                      : tr("%1 has changed").arg(place));
    m_detail->setText(phase == QLatin1String("asking") ? tr("It runs %1. Portal is asking Modrinth and CurseForge for the mods you don't have.").arg(m_join->game())
                      : getting                        ? tr("The game starts by itself when everything is here. Your own instances stay as they are.")
                      : byHand ? tr("Their authors only allow downloads from CurseForge itself. Open each page and download the file. Portal finds it in your Downloads folder and goes on by itself.")
                      : failed ? m_join->problem()
                      : coming > 0 && m_join->targetNew()
                          ? tr("It runs %1. Portal can put the same mods into an instance of their own, \"%2\". Your other instances stay as they are.").arg(m_join->game(), m_join->target())
                      : coming > 0              ? tr("It runs %1, and something changed since you last played there. Portal brings \"%2\" up to date.").arg(m_join->game(), m_join->target())
                      : m_join->unknown() > 0   ? tr("Modrinth or CurseForge did not answer, so Portal can't say where these mods come from.")
                      : m_join->notListed() > 0 ? tr("Neither Modrinth nor CurseForge lists them. Ask %1 where they come from.").arg(asked)
                      : m_join->targetNew()     ? tr("It runs %1. Portal makes an instance for it, \"%2\", and takes you there.").arg(m_join->game(), m_join->target())
                                                : tr("Portal brings \"%1\" up to date.").arg(m_join->target()));

    m_mods->clear();
    if (byHand) {
        for (const QVariant& value : m_join->manual()) {
            const QVariantMap one = value.toMap();
            const bool found = word(one, "state") == QLatin1String("found");
            auto* row = new QTreeWidgetItem(m_mods, { word(one, "title"), QStringLiteral("CurseForge"), word(one, "name"), found ? tr("Found") : tr("Needed") });
            row->setData(0, Qt::UserRole, found ? QString() : word(one, "url"));
        }
    } else {
        for (const QVariant& value : m_join->rows()) {
            const QVariantMap one = value.toMap();
            const QString where = word(one, "where");
            const QString from = where == QLatin1String("modrinth")     ? QStringLiteral("Modrinth")
                                 : where == QLatin1String("curseforge") ? QStringLiteral("CurseForge")
                                 : where == QLatin1String("page")       ? tr("CurseForge's page")
                                 : where == QLatin1String("unknown")    ? tr("Could not be checked")
                                                                        : tr("Not listed anywhere");
            const QString have = word(one, "have");
            auto* row = new QTreeWidgetItem(m_mods, { one.value(QStringLiteral("looks")).toBool() ? tr("%1 (optional)").arg(word(one, "name")) : word(one, "name"), from,
                                                      have.isEmpty() ? word(one, "version") : tr("%1, you have %2").arg(word(one, "version"), have), number(one, "size") > 0 ? Classic::size(number(one, "size")) : QString() });
            if (one.value(QStringLiteral("looks")).toBool() && !m_join->withLooks())
                row->setDisabled(true);
        }
    }
    m_mods->setVisible(m_mods->topLevelItemCount() > 0 && (offer || byHand || failed));
    m_bar->setVisible(getting || phase == QLatin1String("asking"));
    if (phase == QLatin1String("asking"))
        m_bar->setRange(0, 0);
    {
        const QSignalBlocker still(m_looks);
        m_looks->setVisible(offer && m_join->looks() > 0);
        m_looks->setText(tr("Also get the %n optional mod(s)", "", m_join->looks()));
        m_looks->setChecked(m_join->withLooks());
    }
    const bool asIs = !m_join->chosen().isEmpty() && (offer || failed);
    QStringList warnings;
    if (offer && coming > 0 && m_join->notListed() > 0)
        warnings.append(tr("%n of them aren't on Modrinth or CurseForge, so Portal can't download them. You may not get in without them.", "", m_join->notListed()));
    if (asIs)
        warnings.append(named ? tr("Playing without them in \"%1\" removes everything those mods added to the world, for everyone.").arg(m_join->chosen())
                              : tr("Joining without them uses \"%1\" as it is, and the world may not let you in.").arg(m_join->chosen()));
    m_warning->setText(warnings.join(QLatin1Char('\n')));
    m_warning->setVisible(!warnings.isEmpty());
    m_page->setVisible(byHand);
    m_page->setEnabled(false);
    m_again->setVisible(failed || (offer && m_join->unknown() > 0));
    m_asIs->setVisible(asIs);
    m_asIs->setText(named ? tr("Play without them") : tr("Join without them"));
    m_get->setVisible(offer && (coming > 0 || (m_join->notListed() == 0 && m_join->unknown() == 0)));
    m_get->setText(m_join->bytes() > 0 ? tr("Get them and join (%1)").arg(Classic::size(m_join->bytes())) : named ? tr("Play") : tr("Join"));
    m_back->setText(getting || byHand ? tr("Stop") : tr("Not now"));
}

void JoinModsDialog::reject()
{
    // It closes once JoinMods has nothing on screen any more.
    m_join->turnBack();
}

// ---- before a start

QVariantMap askLaunchQuestion(const QVariantMap& question, QWidget* parent)
{
    QDialog box(parent);
    // By this it is found when the question is over before anybody answers.
    box.setObjectName(QStringLiteral("ask.") + word(question, "id"));
    const QString name = word(question, "instanceName");
    box.setWindowTitle(name.isEmpty() ? word(question, "title") : name);
    auto* column = new QVBoxLayout(&box);
    auto* title = heading(&box);
    title->setText(word(question, "title"));
    auto* detail = wrapped(&box);
    detail->setText(word(question, "detail"));
    detail->setMinimumWidth(380);
    column->addWidget(title);
    column->addWidget(detail);
    const QStringList items = question.value(QStringLiteral("items")).toStringList();
    const QVariantList notes = question.value(QStringLiteral("notes")).toList();
    if (!items.isEmpty()) {
        auto* list = new QListWidget(&box);
        list->setSelectionMode(QAbstractItemView::NoSelection);
        for (qsizetype i = 0; i < items.size(); i++) {
            const QString note = notes.value(i).toString();
            list->addItem(note.isEmpty() ? items.at(i) : items.at(i) + QLatin1Char('\n') + note);
        }
        list->setMaximumHeight(200);
        column->addWidget(list);
    }
    auto* buttons = new QDialogButtonBox(&box);
    QVariantMap chosen;
    // Accounts to play with stand under each other, everything else in the row of buttons.
    for (const QVariant& value : question.value(QStringLiteral("choices")).toList()) {
        const QVariantMap one = value.toMap();
        const QString tone = word(one, "tone");
        QPushButton* button = nullptr;
        if (tone == QLatin1String("account")) {
            button = new QPushButton(QIcon::fromTheme("accounts"), QString(word(one, "label")).replace(QLatin1Char('&'), QLatin1String("&&")), &box);
            column->addWidget(button);
        } else {
            button = buttons->addButton(word(one, "label"), tone == QLatin1String("primary") ? QDialogButtonBox::AcceptRole : QDialogButtonBox::ActionRole);
            if (tone == QLatin1String("primary"))
                button->setDefault(true);
        }
        QObject::connect(button, &QPushButton::clicked, &box, [&box, &chosen, one] {
            chosen = one;
            box.accept();
        });
    }
    auto* cancel = buttons->addButton(question.value(QStringLiteral("blocked")).toBool() ? QDialogButtonBox::Close : QDialogButtonBox::Cancel);
    QObject::connect(cancel, &QPushButton::clicked, &box, &QDialog::reject);
    column->addWidget(buttons);
    box.exec();
    return chosen;
}
