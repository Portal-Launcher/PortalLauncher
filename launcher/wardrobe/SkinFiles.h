// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>
#include <QUrl>

#include <functional>

// Names and files for the skins the wardrobe keeps. A skin's name is its file
// name in the skins folder, so a name has to be something a file can be called,
// and anything that comes from outside has to be checked before it is kept.
// None of this touches the account or the network.
namespace Wardrobe {

// Skins are tiny; anything bigger than this is not one, whatever it is called.
constexpr qint64 MaxSkinBytes = 1024 * 1024;

// Why `name` cannot be used for a skin, in words for the person. Empty when it can.
QString nameProblem(const QString& name);

// `wanted` when nothing has it yet, otherwise "wanted 2", "wanted 3" and so on.
// `taken` decides what counts as the same; callers compare without case, as file names do on Windows.
QString uniqueName(const QString& wanted, const std::function<bool(const QString&)>& taken);

// A name for a file that came from somewhere: "copper-diver" becomes "Copper diver".
// Never empty and always usable as a skin name.
QString prettyName(const QString& fileBase);

// The same for a link: the last part of its path unless that is a hash or empty.
QString nameFromUrl(const QUrl& url, const QString& fallback);

// A Minecraft name: 3 to 16 letters, digits and underscores.
bool isPlayerName(const QString& name);

struct Check {
    bool ok = false;
    bool legacy = false;  // 64 by 32, the layout from before 1.8
    QString message;      // ready to show when not ok
};

// Whether a file on disk can be kept as a skin.
Check checkFile(const QString& path);
// The same for bytes that were downloaded. `what` says where they came from in the
// words of the message ("link" gives "That link does not lead to a PNG image.").
Check checkData(const QByteArray& data, const QString& what = QString());

// Whether a picture of skin size has legs to stand on. A cape file is 64 by 32 too, the
// size of an old skin, but has nothing below its cape and wings, so as a skin it is a
// floating head with no body. Every real skin has legs: the game draws that layer solid.
bool hasBody(const QImage& picture);
// Why a picture that is the right size still is not a skin. Empty when it is one.
QString bodyProblem(const QImage& picture);

}  // namespace Wardrobe
