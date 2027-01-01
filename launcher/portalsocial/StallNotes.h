// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include "crashfix/CrashTrace.h"

// In whose code a game stood when its picture froze, told from what the runtime's helper noted meanwhile (FrameMeter.java).
// Text in, facts out.
namespace PortalSocial {

struct Stall {
    qint64 at = 0;  // when it was over, ms since Java started
    int ms = 0;
    // The calls it was in each time somebody looked, innermost first.
    QList<QStringList> samples;
};

// The freezes of one game that are worth a question: none while a world loads, and none in which Java tidied its memory.
QList<Stall> stallsOf(const QByteArray& frames);

// The mod one of them was in, by its name. Empty when fewer than half of the looks agree: a wrong name is worse than none.
QString modIn(const Stall& stall, const CrashTrace::Owners& owners);

// How many of them were in which mod.
QMap<QString, int> blame(const QList<Stall>& stalls, const CrashTrace::Owners& owners);

}  // namespace PortalSocial
