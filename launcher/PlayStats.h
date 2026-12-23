// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>
#include <optional>

// How long an instance was played, as it travels in an exported zip. Other launchers ignore the file,
// and an instance without it starts counting from zero, as imported instances always have.
struct PlayStats {
    qint64 totalSeconds = 0;
    qint64 lastSeconds = 0;
    // When it was started last, in milliseconds since 1970; 0 for never.
    qint64 lastLaunch = 0;
    // Which instance's time this is wherever a copy of it goes, how much of it no history has, and whose it is
    // (lifetime/Ledger.h). So that hours moved to another PC are counted once, and somebody else's never.
    QString origin;
    qint64 undated = 0;
    QString owner;

    static const QString FileName;

    bool isEmpty() const { return totalSeconds <= 0 && lastLaunch <= 0; }
    QByteArray toJson() const;
    // Nothing for a file that is not one of these. Numbers that cannot be are brought back to what can:
    // the file comes from somebody else's PC.
    static std::optional<PlayStats> fromJson(const QByteArray& bytes, qint64 nowMs);
    // Reads it from an unpacked export and takes the file away, so it does not stay in the instance.
    static std::optional<PlayStats> take(const QString& folder, qint64 nowMs);
    // An instance.cfg without its play time, for a zip that should not tell.
    static QByteArray without(const QByteArray& instanceCfg);
};
