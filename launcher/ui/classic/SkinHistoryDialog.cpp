// SPDX-License-Identifier: GPL-3.0-only
#include "SkinHistoryDialog.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include "ui/shell/WardrobeBackend.h"
#include "ui/shell/WardrobeHistory.h"

using Portal::WardrobeHistory;

namespace {
const int PIXEL = 4;

// The front of the skin with its second layer, laid flat: head, arms, body and legs.
QPixmap frontOf(const QImage& skin, bool slim)
{
    QImage out(16, 32, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    if (skin.width() < 64)
        return {};
    // One of 128 pixels has two for every one.
    const int scale = skin.width() / 64;
    const bool old = skin.height() < skin.width();
    const int arm = slim ? 3 : 4;
    QPainter painter(&out);
    const auto put = [&](int x, int y, int fromX, int fromY, int w, int h) { painter.drawImage(QRect(x, y, w, h), skin, QRect(fromX * scale, fromY * scale, w * scale, h * scale)); };
    put(4, 0, 8, 8, 8, 8);
    put(4, 8, 20, 20, 8, 12);
    put(4 - arm, 8, 44, 20, arm, 12);
    put(4, 20, 4, 20, 4, 12);
    if (old) {
        put(12, 8, 44, 20, arm, 12);
        put(8, 20, 4, 20, 4, 12);
    } else {
        put(12, 8, 36, 52, arm, 12);
        put(8, 20, 20, 52, 4, 12);
        put(4, 8, 20, 36, 8, 12);
        put(4 - arm, 8, 44, 36, arm, 12);
        put(12, 8, 52, 52, arm, 12);
        put(4, 20, 4, 36, 4, 12);
        put(8, 20, 4, 52, 4, 12);
    }
    put(4, 0, 40, 8, 8, 8);
    painter.end();
    return QPixmap::fromImage(out.scaled(out.size() * PIXEL));
}
}  // namespace

SkinHistoryDialog::SkinHistoryDialog(Portal::WardrobeBackend* wardrobe, QWidget* parent) : QDialog(parent), m_wardrobe(wardrobe)
{
    setWindowTitle(tr("Skin History"));
    auto* column = new QVBoxLayout(this);
    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    column->addWidget(m_note);
    m_list = new QListWidget(this);
    m_list->setViewMode(QListView::IconMode);
    m_list->setIconSize({ 16 * PIXEL, 32 * PIXEL });
    m_list->setGridSize({ 150, 32 * PIXEL + 44 });
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setUniformItemSizes(true);
    m_list->setWordWrap(true);
    column->addWidget(m_list, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_use = buttons->addButton(tr("Add to my skins"), QDialogButtonBox::AcceptRole);
    column->addWidget(buttons);
    resize(660, 480);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    connect(m_list, &QListWidget::itemSelectionChanged, this, [this] { m_use->setEnabled(m_list->currentItem() != nullptr); });
    if (auto* history = qobject_cast<WardrobeHistory*>(m_wardrobe->history())) {
        connect(history, &WardrobeHistory::stateChanged, this, &SkinHistoryDialog::fill);
        connect(history, &WardrobeHistory::countChanged, this, &SkinHistoryDialog::fill);
    }
    m_wardrobe->historyShown(true);
    fill();
}

SkinHistoryDialog::~SkinHistoryDialog()
{
    m_wardrobe->historyShown(false);
}

QString SkinHistoryDialog::file() const
{
    return m_list->currentItem() ? m_list->currentItem()->data(Qt::UserRole).toString() : QString();
}

void SkinHistoryDialog::fill()
{
    m_list->clear();
    m_use->setEnabled(false);
    const auto* history = qobject_cast<WardrobeHistory*>(m_wardrobe->history());
    const int rows = history ? history->rowCount({}) : 0;
    for (int i = 0; i < rows; i++) {
        const QModelIndex index = history->index(i);
        const QString file = index.data(WardrobeHistory::FileRole).toUrl().toLocalFile();
        const QPixmap front = frontOf(QImage(file), index.data(WardrobeHistory::SlimRole).toBool());
        if (front.isNull())
            continue;
        auto* item = new QListWidgetItem(QIcon(front), index.data(WardrobeHistory::TitleRole).toString(), m_list);
        item->setToolTip(index.data(WardrobeHistory::DetailRole).toString());
        item->setData(Qt::UserRole, file);
    }
    const QString who = history ? history->accountName() : QString();
    m_note->setText(m_list->count() == 0 ? tr("Nothing here yet. Portal remembers every skin you wear from now on.")
                    : who.isEmpty()      ? tr("Skins this account has worn.")
                                         : tr("Skins %1 has worn.").arg(who));
}
