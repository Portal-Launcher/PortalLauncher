// SPDX-License-Identifier: GPL-3.0-only
#include "StoragePage.h"

#include <QCheckBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "Application.h"
#include "ClassicWords.h"
#include "icons/IconList.h"
#include "ui/shell/SettingsStorage.h"
#include "ui/shell/ShellWindow.h"

using namespace Classic;

namespace {
enum { IdRole = Qt::UserRole, ArchiveRole = Qt::UserRole + 2 };

QTreeWidget* table(QWidget* parent, const QStringList& columns)
{
    auto* tree = new QTreeWidget(parent);
    tree->setHeaderLabels(columns);
    tree->setRootIsDecorated(false);
    tree->setAlternatingRowColors(true);
    tree->setUniformRowHeights(true);
    tree->setAllColumnsShowFocus(true);
    tree->header()->setStretchLastSection(false);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int i = 1; i < columns.size(); i++) {
        tree->header()->setSectionResizeMode(i, QHeaderView::ResizeToContents);
        tree->headerItem()->setTextAlignment(i, Qt::AlignRight | Qt::AlignVCenter);
    }
    return tree;
}
}  // namespace

StoragePage::StoragePage(QWidget* parent) : QWidget(parent), m_storage(Portal::Window::active() ? Portal::Window::active()->storage() : nullptr)
{
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);

    auto* head = new QHBoxLayout;
    m_total = new QLabel(this);
    m_measure = new QPushButton(tr("&Measure again"), this);
    auto* clearButton = new QPushButton(tr("&Clear caches..."), this);
    head->addWidget(m_total, 1);
    head->addWidget(clearButton);
    head->addWidget(m_measure);
    column->addLayout(head);

    m_parts = table(this, { tr("Kept on this PC"), tr("Size") });
    m_parts->setSelectionMode(QAbstractItemView::NoSelection);
    m_parts->setFocusPolicy(Qt::NoFocus);
    m_parts->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    column->addWidget(m_parts);

    auto* instances = new QGroupBox(tr("Instances"), this);
    auto* instanceColumn = new QVBoxLayout(instances);
    m_instances = table(instances, { tr("Name"), tr("Last played"), tr("Size") });
    m_instances->setSelectionMode(QAbstractItemView::SingleSelection);
    m_instances->setSortingEnabled(true);
    m_instances->sortByColumn(2, Qt::DescendingOrder);
    instanceColumn->addWidget(m_instances, 1);
    auto* row = new QHBoxLayout;
    m_archive = new QPushButton(tr("&Archive"), instances);
    m_archive->setToolTip(tr("Pack the instance into one file and take it out of your library. You can restore it at any time."));
    m_restore = new QPushButton(tr("&Restore"), instances);
    m_restore->setToolTip(tr("Put an archived instance back into your library."));
    m_bin = new QPushButton(tr("Move to &trash..."), instances);
    m_said = new QLabel(instances);
    m_said->setTextFormat(Qt::PlainText);
    m_said->setWordWrap(true);
    row->addWidget(m_archive);
    row->addWidget(m_restore);
    row->addWidget(m_bin);
    row->addWidget(m_said, 1);
    instanceColumn->addLayout(row);
    column->addWidget(instances, 1);

    auto* shared = new QGroupBox(tr("Shared files"), this);
    auto* sharedColumn = new QVBoxLayout(shared);
    m_store = new QLabel(shared);
    m_store->setWordWrap(true);
    m_store->setTextFormat(Qt::PlainText);
    sharedColumn->addWidget(m_store);
    auto* storeRow = new QHBoxLayout;
    m_share = new QPushButton(tr("Look for &duplicates"), shared);
    m_check = new QPushButton(tr("Check &files"), shared);
    m_check->setToolTip(tr("Checks every stored file for damage and downloads damaged ones again."));
    storeRow->addWidget(m_share);
    storeRow->addWidget(m_check);
    storeRow->addStretch(1);
    sharedColumn->addLayout(storeRow);
    m_tidy = new QCheckBox(tr("Clean up a&utomatically"), shared);
    m_tidy->setToolTip(tr("Deletes old downloads, and Minecraft and Java versions none of your instances has needed for two weeks.\nThey are downloaded again if needed."));
    sharedColumn->addWidget(m_tidy);
    column->addWidget(shared);

    if (!m_storage)
        return;
    using Portal::Storage;
    connect(m_measure, &QPushButton::clicked, m_storage, &Storage::rescan);
    connect(clearButton, &QPushButton::clicked, this, &StoragePage::clear);
    connect(m_share, &QPushButton::clicked, m_storage, &Storage::shareNow);
    connect(m_check, &QPushButton::clicked, m_storage, &Storage::checkFiles);
    connect(m_tidy, &QCheckBox::toggled, m_storage, &Storage::setHousekeeping);
    connect(m_instances, &QTreeWidget::itemSelectionChanged, this, &StoragePage::updateButtons);
    const auto chosen = [this] { return m_instances->currentItem() ? m_instances->currentItem()->data(0, IdRole).toString() : QString(); };
    connect(m_archive, &QPushButton::clicked, this, [this, chosen] { m_storage->archive(chosen()); });
    connect(m_restore, &QPushButton::clicked, this, [this, chosen] { m_storage->restore(chosen()); });
    connect(m_bin, &QPushButton::clicked, this, [this, chosen] {
        const QString id = chosen();
        const QString name = m_instances->currentItem() ? m_instances->currentItem()->text(0) : QString();
        QMessageBox box(QMessageBox::Question, tr("Move to trash?"), tr("\"%1\" goes to the trash with its worlds, mods and settings.").arg(name), QMessageBox::Cancel, this);
        box.setTextFormat(Qt::PlainText);
        auto* go = box.addButton(tr("Move to trash"), QMessageBox::AcceptRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() == go)
            m_storage->moveToRecycleBin(id);
    });
    connect(m_storage, &Storage::archived, this, [this](const QString&, const QString& name, double freed) { m_said->setText(tr("Archived %1. %2 freed.").arg(name, Classic::size(freed))); });
    connect(m_storage, &Storage::restored, this, [this](const QString& name) { m_said->setText(tr("%1 is in your library again.").arg(name)); });
    connect(m_storage, &Storage::movedToRecycleBin, this, [this](const QString&, const QString& name, double) { m_said->setText(tr("%1 is in the trash.").arg(name)); });
    connect(m_storage, &Storage::scanningChanged, this, &StoragePage::fillParts);
    connect(m_storage, &Storage::measured, this, &StoragePage::fillParts);
    connect(m_storage, &Storage::instancesChanged, this, &StoragePage::fillInstances);
    connect(m_storage, &Storage::archivesChanged, this, &StoragePage::fillInstances);
    connect(m_storage, &Storage::workingChanged, this, &StoragePage::fillInstances);
    connect(m_storage, &Storage::storeChanged, this, &StoragePage::fillStore);
    connect(m_storage, &Storage::housekeepingChanged, this, &StoragePage::fillStore);
}

bool StoragePage::shouldDisplay() const
{
    const auto* window = Portal::Window::active();
    return window && window->behindClassic() && m_storage;
}

void StoragePage::openedImpl()
{
    if (!m_storage)
        return;
    m_storage->ensureScanned();
    fillParts();
    fillInstances();
    fillStore();
}

void StoragePage::fillParts()
{
    const bool measuring = m_storage->scanning();
    m_measure->setEnabled(!measuring);
    m_total->setText(measuring ? tr("Measuring...") : tr("Portal uses %1 on this PC.").arg(Classic::size(m_storage->totalBytes())));
    const QList<std::pair<QString, double>> parts{ { tr("Instances: worlds, mods, resource packs and settings"), m_storage->instancesBytes() },
                                                   { tr("Shared files: mods several instances use, and the game's own files"), m_storage->poolBytes() },
                                                   { tr("Caches: can be downloaded again"), m_storage->cachesBytes() },
                                                   { tr("Java versions"), m_storage->javaBytes() },
                                                   { tr("World backups"), m_storage->backupsBytes() },
                                                   { tr("Archived instances"), m_storage->archivesBytes() } };
    m_parts->clear();
    for (const auto& [name, bytes] : parts)
        (new Row(m_parts, QStringList{ name }))->set(1, Classic::size(bytes), bytes);
    // All of it shows, without a scroll bar of its own.
    m_parts->setFixedHeight(m_parts->header()->sizeHint().height() + m_parts->sizeHintForRow(0) * static_cast<int>(parts.size()) + 2 * m_parts->frameWidth() + 2);
}

void StoragePage::fillInstances()
{
    const QString chosen = m_instances->currentItem() ? m_instances->currentItem()->data(0, IdRole).toString() : QString();
    const QVariantMap working = m_storage->working();
    {
        const QSignalBlocker still(m_instances);
        m_instances->setSortingEnabled(false);
        m_instances->clear();
        const auto add = [&](const QVariantMap& one, const char* idKey, bool archive) {
            const QString id = word(one, idKey);
            auto* row = new Row(m_instances);
            row->setText(0, archive ? tr("%1 (archived)").arg(word(one, "name")) : word(one, "name"));
            row->setIcon(0, archive ? QIcon::fromTheme("export") : APPLICATION->icons()->getIcon(word(one, "icon")));
            row->setData(0, IdRole, id);
            row->setData(0, ArchiveRole, archive);
            const double last = number(one, archive ? "archivedAt" : "lastPlayed");
            row->set(1, archive ? tr("archived %1").arg(day(last)) : last > 0 ? day(last) : tr("Never"), last);
            row->set(2, working.contains(id) ? tr("%1%").arg(qRound(working.value(id).toDouble() * 100)) : one.value(QStringLiteral("pending")).toBool() ? tr("Measuring...") : Classic::size(number(one, "bytes")),
                     number(one, "bytes"));
            if (id == chosen)
                m_instances->setCurrentItem(row);
        };
        for (const QVariant& one : m_storage->instances())
            add(one.toMap(), "instanceId", false);
        for (const QVariant& one : m_storage->archives())
            add(one.toMap(), "archiveId", true);
        m_instances->setSortingEnabled(true);
    }
    updateButtons();
}

void StoragePage::updateButtons()
{
    const auto* item = m_instances->currentItem();
    const bool free = item && !m_storage->working().contains(item->data(0, IdRole).toString());
    const bool archive = item && item->data(0, ArchiveRole).toBool();
    m_archive->setEnabled(free && !archive);
    m_restore->setEnabled(free && archive);
    m_bin->setEnabled(free);
}

void StoragePage::fillStore()
{
    const QVariantMap sharing = m_storage->sharing();
    const QVariantMap check = m_storage->fileCheck();
    const QString state = m_storage->storeState();
    QStringList said;
    if (state == QLatin1String("sharing"))
        said.append(tr("Looking through your instances..."));
    else if (state == QLatin1String("checking"))
        said.append(tr("Checking the stored files, %1%...").arg(qRound(m_storage->storeProgress() * 100)));
    else if (sharing.value(QStringLiteral("known")).toBool())
        said.append(tr("%n file(s) used by more than one instance are stored once. That saves %1.", "", sharing.value(QStringLiteral("sharedFiles")).toInt()).arg(Classic::size(number(sharing, "savedBytes"))));
    else
        said.append(tr("Mods that several instances use are stored once. Portal looks for them shortly after it starts."));
    if (check.value(QStringLiteral("done")).toBool()) {
        const QStringList lost = check.value(QStringLiteral("lost")).toStringList();
        const int damaged = check.value(QStringLiteral("damaged")).toInt();
        if (!lost.isEmpty())
            said.append(tr("Damaged and not found online: %1.").arg(lost.join(QStringLiteral(", "))));
        else
            said.append(damaged > 0 ? tr("%n file(s) were damaged. Portal gets good copies.", "", damaged) : tr("The last check found no damage."));
    }
    m_store->setText(said.join(QLatin1Char(' ')));
    const bool idle = state != QLatin1String("sharing") && state != QLatin1String("checking");
    m_share->setEnabled(idle);
    m_check->setEnabled(idle);
    const QSignalBlocker still(m_tidy);
    m_tidy->setChecked(m_storage->housekeeping().value(QStringLiteral("on")).toBool());
}

void StoragePage::clear()
{
    QMessageBox box(QMessageBox::Question, tr("Clear caches"), tr("What should be cleared? Portal downloads what it needs again, so you have to be online the next time you start a game."), QMessageBox::Cancel, this);
    auto* column = new QWidget(&box);
    auto* boxes = new QVBoxLayout(column);
    boxes->setContentsMargins(0, 0, 0, 0);
    QList<std::pair<QString, QCheckBox*>> choices;
    const QHash<QString, QString> names{ { QStringLiteral("downloads"), tr("Downloaded packs and pictures") }, { QStringLiteral("metadata"), tr("Version lists") },
                                         { QStringLiteral("logs"), tr("Logs and crash reports older than 30 days") } };
    for (const QVariant& value : m_storage->caches()) {
        const QVariantMap one = value.toMap();
        const QString key = word(one, "key");
        auto* choice = new QCheckBox(tr("%1 (%2)").arg(names.value(key, key), Classic::size(number(one, "bytes"))), column);
        choice->setEnabled(number(one, "bytes") > 0);
        choice->setChecked(choice->isEnabled() && key == QLatin1String("downloads"));
        boxes->addWidget(choice);
        choices.append({ key, choice });
    }
    if (auto* grid = qobject_cast<QGridLayout*>(box.layout()))
        grid->addWidget(column, 1, grid->columnCount() - 1);
    auto* go = box.addButton(tr("Clear"), QMessageBox::AcceptRole);
    box.exec();
    if (box.clickedButton() != go)
        return;
    for (const auto& [key, choice] : choices)
        if (choice->isChecked())
            m_storage->clearCache(key);
}
