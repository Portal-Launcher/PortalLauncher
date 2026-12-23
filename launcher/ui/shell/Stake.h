// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>

namespace Portal::Stake {

// What a player would miss of an instance: worlds they spent evenings in, and screenshots they marked as favorites.
struct Inside {
    struct World {
        QString name;
        int hours = 0;
    };
    // Longest played first.
    QList<World> worlds;
    int pictures = 0;

    bool nothing() const { return worlds.isEmpty() && pictures == 0; }
    void add(const Inside& other);
};

// A world played for less is not worth a question: the recycle bin and Undo are there for it.
constexpr int kHoursWorthAsking = 10;

// Reads the drive, so on a worker. Gives up after a moment and says what it found by then.
Inside look(const QString& instanceRoot, const QString& gameRoot);

// "It holds the world Riverside (40 hours) and 14 favorite screenshots." Empty when there is nothing.
QString said(const Inside& inside, bool many = false);

}  // namespace Portal::Stake
