// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArrayView>
#include <QFlags>
#include <QString>

// What the code of a mod can do besides being a mod. Plenty of honest ones start a program or read the sign-in, so having
// it says little. An update that suddenly can is another matter: that is what it looks like when somebody else got hold
// of a mod's page and put up a version of their own.
namespace LinkCheck {

enum class Reach {
    Programs = 1,  // starts other programs
    SignIn = 2,    // reads the token the player is signed in with
    Code = 4,      // runs code that is not in the jar
};
Q_DECLARE_FLAGS(Reaches, Reach)
Q_DECLARE_OPERATORS_FOR_FLAGS(Reaches)

// With the jars inside it. `whole` turns false when part of it could not be read.
Reaches reachOf(QByteArrayView jar, bool* whole);

// What the new version of a mod can do that the old one could not. Nothing when the old one cannot be read to its end,
// since there is nothing to compare with then.
Reaches newReach(const QString& oldPath, const QString& newPath);

}  // namespace LinkCheck
