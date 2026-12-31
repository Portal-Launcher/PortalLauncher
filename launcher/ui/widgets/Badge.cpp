// SPDX-License-Identifier: GPL-3.0-only
#include "Badge.h"

#include <QFont>
#include <QPainter>
#include <QPixmap>

QIcon badgedIcon(const QIcon& base, int count)
{
    QPixmap pm = base.pixmap(32, 32);
    if (pm.isNull()) {
        pm = QPixmap(32, 32);
        pm.fill(Qt::transparent);
    }
    // The pixmap may be larger than it says on a sharp screen.
    pm.setDevicePixelRatio(1);
    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing);
    const int d = pm.width() * 7 / 16;
    const QRect bubble(pm.width() - d, 0, d, d);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0xe5, 0x48, 0x4d));
    painter.drawEllipse(bubble);
    QFont font = painter.font();
    font.setBold(true);
    font.setPixelSize(d * 7 / 10);
    painter.setFont(font);
    painter.setPen(Qt::white);
    painter.drawText(bubble, Qt::AlignCenter, count > 9 ? QStringLiteral("9+") : QString::number(count));
    painter.end();
    return QIcon(pm);
}
