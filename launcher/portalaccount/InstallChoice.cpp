// SPDX-License-Identifier: GPL-3.0-only
#include "InstallChoice.h"

#include <QtGlobal>

#ifdef Q_OS_WIN
#include <QSettings>
#endif

namespace PortalAccount::InstallChoice {

#ifdef Q_OS_WIN

namespace {

// The installer writes Statistics as a DWORD and StatisticsOffAt as a string (installer/host/src/registration.cpp).
QSettings& key()
{
    static QSettings settings(QStringLiteral("HKEY_CURRENT_USER\\Software\\PortalLauncher\\Privacy"), QSettings::NativeFormat);
    settings.sync();
    return settings;
}

}  // namespace

bool offPending()
{
    QSettings& k = key();
    if (k.value(QStringLiteral("Statistics"), 1).toInt() != 0)
        return false;
    const QString stamp = k.value(QStringLiteral("StatisticsOffAt")).toString();
    return !stamp.isEmpty() && stamp != k.value(QStringLiteral("StatisticsOffDone")).toString();
}

void markDone()
{
    QSettings& k = key();
    k.setValue(QStringLiteral("StatisticsOffDone"), k.value(QStringLiteral("StatisticsOffAt")).toString());
    k.sync();
}

void follow(bool on)
{
    QSettings& k = key();
    // Never over an off that is still to be taken up: that off is the newer choice.
    if (offPending() || k.value(QStringLiteral("Statistics")) == QVariant(on ? 1 : 0))
        return;
    k.setValue(QStringLiteral("Statistics"), on ? 1 : 0);
    k.sync();
}

#else

bool offPending()
{
    return false;
}

void markDone() {}

void follow(bool) {}

#endif

}  // namespace PortalAccount::InstallChoice
