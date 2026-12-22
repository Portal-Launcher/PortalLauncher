// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

#include <functional>

// Pages that strangers wrote (a mod's description, what changed in a version), made ready for Qt's own text, which
// fetches whatever a page names while it draws it: pictures, backgrounds, style sheets, from the web, from this PC or
// from another one on the network.
namespace CleanHtml {

// Whether an address is one a browser opens: http or https, and a host.
bool isWeb(const QString& address);

// What `picture` answers is written as the picture's address (the web's, or one of our own that stands for it), and
// empty leaves it out. It is only asked about web ones.
using Picture = std::function<QString(const QString& address)>;

// The page written anew. What comes out has only the tags on the list here, and on them only what is on the list:
// a link's web address, a picture's web address, how a paragraph or a cell is laid out. Everything else goes and the
// words stay; a "<" that starts no tag is a "<" to read.
// `sizes` keeps how large a picture is meant to be, for a view that draws it that way.
enum class Sizes { Dropped, Kept };
QString rebuilt(const QString& html, const Picture& picture, Sizes sizes = Sizes::Dropped);

}  // namespace CleanHtml
