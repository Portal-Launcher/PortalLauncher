// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QUrl>

// Whether an address is a web page's: http or https, and a host. Every link that a stranger wrote is asked this before
// it is shown or opened, since the system opens anything else too: a program, a folder on another computer.
inline bool isWebAddress(const QUrl& url)
{
    return url.isValid() && !url.host().isEmpty() && (url.scheme() == QLatin1String("https") || url.scheme() == QLatin1String("http"));
}
