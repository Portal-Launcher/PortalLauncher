// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArrayView>
#include <QString>

// The text of a log or crash report the game wrote, one line of it or many. Java 18 and later write UTF-8, older ones the
// PC's own encoding, and the file does not say which: a line that is no UTF-8 is read as the PC's own.
QString gameLogText(QByteArrayView bytes);
