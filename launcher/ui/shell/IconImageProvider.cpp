// SPDX-License-Identifier: GPL-3.0-only
#include "IconImageProvider.h"

#include <QIcon>
#include <QUrl>

#include "Application.h"
#include "icons/IconList.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"

namespace Portal {

namespace {

QString keyOf(const QString& id)
{
    const qsizetype query = id.indexOf(QLatin1Char('?'));
    // What a url may not hold plainly arrives encoded: "Better MC [FORGE]" as "Better MC %5BFORGE%5D".
    return QUrl::fromPercentEncoding((query < 0 ? id : id.left(query)).toUtf8());
}

}  // namespace

QMutex& iconLock()
{
    static QMutex lock;
    return lock;
}

IconImageProvider::IconImageProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

QPixmap IconImageProvider::requestPixmap(const QString& id, QSize* size, const QSize& requestedSize)
{
    const int side = requestedSize.isValid() ? std::max(requestedSize.width(), requestedSize.height()) : 64;
    const QMutexLocker locked(&iconLock());
    const QIcon icon = APPLICATION->icons()->getIcon(keyOf(id));
    QPixmap pixmap = icon.pixmap(QSize(side, side));
    // Small pixel art icons should stay crisp when shown larger than they are.
    if (!pixmap.isNull() && pixmap.width() < side)
        pixmap = pixmap.scaled(side, side, Qt::KeepAspectRatio, Qt::FastTransformation);
    if (size)
        *size = pixmap.size();
    return pixmap;
}

FaceImageProvider::FaceImageProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

QPixmap FaceImageProvider::requestPixmap(const QString& id, QSize* size, const QSize& requestedSize)
{
    const int side = requestedSize.isValid() ? std::max(requestedSize.width(), requestedSize.height()) : 64;
    QPixmap pixmap;
    AccountList* accounts = APPLICATION->accounts();
    const int row = accounts->findAccountByProfileId(keyOf(id));
    if (row >= 0)
        pixmap = accounts->at(row)->getFace(side, side);
    if (size)
        *size = pixmap.size();
    return pixmap;
}

}  // namespace Portal
