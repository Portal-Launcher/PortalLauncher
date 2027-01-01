// SPDX-License-Identifier: GPL-3.0-only
#include "ModSettingsPage.h"

#include <QAbstractItemModel>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <functional>
#include <utility>

#include "BaseInstance.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "ui/shell/InstanceItem.h"
#include "ui/shell/InstanceModSettings.h"
#include "ui/shell/ShellLibrary.h"
#include "ui/shell/ShellWindow.h"

using Portal::ModSettingRows;

namespace {

enum Column { NameColumn, ValueColumn };
constexpr int RowNumber = Qt::UserRole;

// A list to pick from for what can only be a few things, a line for everything else.
class ValueDelegate : public QStyledItemDelegate {
   public:
    ValueDelegate(QAbstractItemModel* rows, std::function<void(int, const QString&)> change, QObject* parent) : QStyledItemDelegate(parent), m_rows(rows), m_change(std::move(change)) {}

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex& index) const override
    {
        const QModelIndex row = rowOf(index);
        if (index.column() != ValueColumn || !row.isValid())
            return nullptr;
        const QString kind = row.data(ModSettingRows::KindRole).toString();
        if (kind == QLatin1String("toggle") || kind == QLatin1String("choice")) {
            auto* box = new QComboBox(parent);
            if (kind == QLatin1String("toggle")) {
                box->addItem(ModSettingsPage::tr("On"), QStringLiteral("true"));
                box->addItem(ModSettingsPage::tr("Off"), QStringLiteral("false"));
            } else {
                for (const QString& choice : row.data(ModSettingRows::ChoicesRole).toStringList())
                    box->addItem(choice, choice);
            }
            auto* self = const_cast<ValueDelegate*>(this);
            connect(box, &QComboBox::activated, self, [self, box] {
                emit self->commitData(box);
                emit self->closeEditor(box);
            });
            return box;
        }
        return new QLineEdit(parent);
    }

    void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        const QString text = rowOf(index).data(ModSettingRows::TextRole).toString();
        if (auto* box = qobject_cast<QComboBox*>(editor))
            box->setCurrentIndex(box->findData(text));
        else if (auto* line = qobject_cast<QLineEdit*>(editor))
            line->setText(text);
    }

    void setModelData(QWidget* editor, QAbstractItemModel*, const QModelIndex& index) const override
    {
        const auto* box = qobject_cast<QComboBox*>(editor);
        const auto* line = qobject_cast<QLineEdit*>(editor);
        const QString text = box ? box->currentData().toString() : line ? line->text() : QString();
        if (rowOf(index).data(ModSettingRows::TextRole).toString() != text)
            m_change(index.siblingAtColumn(NameColumn).data(RowNumber).toInt(), text);
    }

   private:
    QModelIndex rowOf(const QModelIndex& index) const
    {
        const QVariant row = index.siblingAtColumn(NameColumn).data(RowNumber);
        return row.isValid() ? m_rows->index(row.toInt(), 0) : QModelIndex();
    }

    QAbstractItemModel* m_rows;
    std::function<void(int, const QString&)> m_change;
};

}  // namespace

ModSettingsPage::ModSettingsPage(BaseInstance* instance, QWidget* parent) : QWidget(parent), m_id(instance->id()) {}

QIcon ModSettingsPage::icon() const
{
    return QIcon::fromTheme("settings");
}

bool ModSettingsPage::shouldDisplay() const
{
    const auto* window = Portal::Window::active();
    auto* item = window && window->behindClassic() && window->library() ? window->library()->itemFor(m_id) : nullptr;
    auto* instance = item ? item->instance() : nullptr;
    return instance && !instance->getPackProfile()->getModLoaders().isEmpty();
}

void ModSettingsPage::build()
{
    m_settings = new Portal::InstanceModSettings(this);
    m_mods = new QComboBox(this);
    m_mods->setObjectName(QStringLiteral("modSettingsMods"));
    m_mods->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_mods->setAccessibleName(tr("Mod"));
    m_search = new QLineEdit(this);
    m_search->setObjectName(QStringLiteral("modSettingsSearch"));
    m_search->setPlaceholderText(tr("Search all mods..."));
    m_search->setClearButtonEnabled(true);
    m_changed = new QCheckBox(tr("&Changed only"), this);
    m_changed->setObjectName(QStringLiteral("modSettingsChanged"));
    auto* top = new QHBoxLayout();
    top->addWidget(m_mods, 1);
    top->addWidget(m_search, 1);
    top->addWidget(m_changed);

    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("modSettingsTree"));
    m_tree->setHeaderLabels({ tr("Setting"), tr("Value") });
    m_tree->setAlternatingRowColors(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setAllColumnsShowFocus(true);
    m_tree->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked);
    m_tree->header()->setStretchLastSection(true);
    m_tree->header()->resizeSection(NameColumn, 380);
    m_about = new QLabel(this);
    m_about->setWordWrap(true);
    m_about->setTextFormat(Qt::PlainText);
    m_about->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_about->setMinimumHeight(fontMetrics().lineSpacing() * 4);
    m_about->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    m_reset = new QPushButton(tr("&Reset"), this);
    m_undo = new QPushButton(tr("&Undo"), this);
    m_open = new QPushButton(tr("&Open File"), this);
    auto* bottom = new QHBoxLayout();
    bottom->addWidget(m_reset);
    bottom->addWidget(m_undo);
    bottom->addStretch(1);
    bottom->addWidget(m_open);

    auto* column = new QVBoxLayout(this);
    column->addLayout(top);
    column->addWidget(m_note);
    column->addWidget(m_tree, 1);
    column->addWidget(m_about);
    column->addLayout(bottom);

    auto* rows = qobject_cast<QAbstractItemModel*>(m_settings->rows());
    m_tree->setItemDelegate(new ValueDelegate(
        rows,
        [this, rows](int row, const QString& text) {
            const QModelIndex at = rows->index(row, 0);
            const int file = at.data(ModSettingRows::FileRole).toInt();
            const QString key = at.data(ModSettingRows::KeyRole).toString();
            // The editor closes first: a message over it would take its focus and ask twice.
            QTimer::singleShot(0, this, [this, file, key, text] { say(m_settings->set(file, key, text)); });
        },
        this));

    m_typed.setSingleShot(true);
    m_typed.setInterval(200);
    connect(m_search, &QLineEdit::textChanged, this, [this] { m_typed.start(); });
    connect(&m_typed, &QTimer::timeout, this, [this] { m_settings->setQuery(m_search->text()); });
    connect(m_changed, &QCheckBox::toggled, m_settings, &Portal::InstanceModSettings::setOnlyChanged);
    connect(m_mods, &QComboBox::activated, this, [this] { m_settings->setOwner(m_mods->currentData().toString()); });
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &ModSettingsPage::showChosen);
    connect(m_reset, &QPushButton::clicked, this, [this, rows] {
        const QModelIndex at = rows->index(chosen(), 0);
        if (at.isValid())
            say(m_settings->reset(at.data(ModSettingRows::FileRole).toInt(), at.data(ModSettingRows::KeyRole).toString()));
    });
    connect(m_undo, &QPushButton::clicked, m_settings, &Portal::InstanceModSettings::undo);
    connect(m_open, &QPushButton::clicked, this, [this, rows] {
        const QModelIndex at = rows->index(chosen(), 0);
        if (at.isValid())
            m_settings->openFile(at.data(ModSettingRows::FileRole).toInt());
    });

    connect(rows, &QAbstractItemModel::modelReset, this, &ModSettingsPage::fillRows);
    connect(rows, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex& from, const QModelIndex& to) {
        for (int i = from.row(); i <= to.row(); i++)
            fillRow(i);
        showChosen();
    });
    connect(m_settings, &Portal::InstanceModSettings::ownersChanged, this, &ModSettingsPage::fillMods);
    connect(m_settings, &Portal::InstanceModSettings::ownerChanged, this, &ModSettingsPage::fillMods);
    for (const auto signal : { &Portal::InstanceModSettings::stateChanged, &Portal::InstanceModSettings::lockedChanged, &Portal::InstanceModSettings::canUndoChanged,
                               &Portal::InstanceModSettings::queryChanged, &Portal::InstanceModSettings::onlyChangedChanged, &Portal::InstanceModSettings::cutChanged })
        connect(m_settings, signal, this, &ModSettingsPage::showState);
    connect(m_settings, &Portal::InstanceModSettings::failed, this, &ModSettingsPage::say);
}

void ModSettingsPage::openedImpl()
{
    auto* window = Portal::Window::active();
    auto* item = window && window->library() ? window->library()->itemFor(m_id) : nullptr;
    if (!item)
        return;
    if (!m_settings)
        build();
    m_settings->setInstance(item);
    m_settings->open();
    showState();
}

void ModSettingsPage::closedImpl()
{
    if (m_settings)
        m_settings->close();
}

void ModSettingsPage::fillMods()
{
    const QSignalBlocker quiet(m_mods);
    m_mods->clear();
    for (const QVariant& entry : m_settings->owners()) {
        const QVariantMap owner = entry.toMap();
        m_mods->addItem(owner.value(QStringLiteral("name")).toString(), owner.value(QStringLiteral("id")));
    }
    m_mods->setCurrentIndex(m_mods->findData(m_settings->owner()));
}

void ModSettingsPage::fillRows()
{
    m_tree->clear();
    m_rows.clear();
    const auto* rows = qobject_cast<QAbstractItemModel*>(m_settings->rows());
    QTreeWidgetItem* group = nullptr;
    for (int i = 0; i < rows->rowCount(); i++) {
        const QModelIndex at = rows->index(i, 0);
        const QString heading = at.data(ModSettingRows::GroupRole).toString();
        if (!group || group->text(NameColumn) != heading) {
            group = new QTreeWidgetItem(m_tree, { heading });
            group->setFirstColumnSpanned(true);
            group->setFlags(Qt::ItemIsEnabled);
            group->setExpanded(true);
        }
        auto* item = new QTreeWidgetItem(group);
        item->setData(NameColumn, RowNumber, i);
        m_rows.insert(i, item);
        fillRow(i);
    }
    showState();
    showChosen();
}

void ModSettingsPage::fillRow(int row)
{
    QTreeWidgetItem* item = m_rows.value(row);
    if (!item)
        return;
    const QModelIndex at = qobject_cast<QAbstractItemModel*>(m_settings->rows())->index(row, 0);
    const QString kind = at.data(ModSettingRows::KindRole).toString();
    const QString text = at.data(ModSettingRows::TextRole).toString();
    item->setText(NameColumn, at.data(ModSettingRows::TitleRole).toString());
    item->setText(ValueColumn, kind == QLatin1String("toggle") ? (text == QLatin1String("true") ? tr("On") : tr("Off")) : text);
    item->setToolTip(ValueColumn, text.size() > 60 ? text.left(1000) : QString());
    QFont font = m_tree->font();
    font.setBold(at.data(ModSettingRows::ChangedRole).toBool());
    item->setFont(ValueColumn, font);
    const bool fixed = kind == QLatin1String("other") || kind == QLatin1String("file") || m_settings->locked();
    item->setFlags(fixed ? item->flags() & ~Qt::ItemIsEditable : item->flags() | Qt::ItemIsEditable);
}

void ModSettingsPage::showState()
{
    const bool everywhere = !m_settings->query().trimmed().isEmpty() || m_settings->onlyChanged();
    QString note;
    if (m_settings->locked())
        note = tr("The game is running. Mod settings can be changed once it is closed, because many mods write theirs then.");
    else if (m_settings->state() == QLatin1String("reading"))
        note = tr("Reading...");
    else if (m_settings->state() == QLatin1String("none"))
        note = tr("There are no settings yet. Mods write their files when the game is started for the first time.");
    else if (m_settings->state() == QLatin1String("ready") && m_tree->topLevelItemCount() == 0)
        note = !m_settings->query().trimmed().isEmpty() ? tr("Nothing was found.") : m_settings->onlyChanged() ? tr("Nothing was changed.") : tr("This mod has no settings.");
    else if (m_settings->cut())
        note = tr("Only the first results are shown.");
    m_note->setText(note);
    m_note->setVisible(!note.isEmpty());
    m_mods->setEnabled(!everywhere && m_mods->count() > 0);
    m_undo->setEnabled(m_settings->canUndo());
    for (auto it = m_rows.cbegin(); it != m_rows.cend(); ++it)
        fillRow(it.key());
    showChosen();
}

int ModSettingsPage::chosen() const
{
    const auto* item = m_tree->currentItem();
    const QVariant row = item ? item->data(NameColumn, RowNumber) : QVariant();
    return row.isValid() ? row.toInt() : -1;
}

void ModSettingsPage::showChosen()
{
    const QModelIndex at = qobject_cast<QAbstractItemModel*>(m_settings->rows())->index(chosen(), 0);
    QStringList lines;
    if (at.isValid()) {
        lines.append(at.data(ModSettingRows::NoteRole).toString());
        const QVariant from = at.data(ModSettingRows::FromRole);
        const QVariant to = at.data(ModSettingRows::ToRole);
        if (from.isValid() && to.isValid())
            lines.append(tr("From %1 to %2.").arg(from.toString(), to.toString()));
        lines.removeAll(QString());
    }
    m_about->setText(lines.join(QLatin1Char('\n')).left(600));
    m_reset->setEnabled(at.isValid() && at.data(ModSettingRows::ChangedRole).toBool() && !m_settings->locked());
    m_reset->setToolTip(at.isValid() ? at.data(ModSettingRows::OriginalRole).toString() : QString());
    m_open->setEnabled(at.isValid());
}

void ModSettingsPage::say(const QString& problem)
{
    if (!problem.isEmpty())
        QMessageBox::warning(this, tr("Mod Settings"), problem);
}
