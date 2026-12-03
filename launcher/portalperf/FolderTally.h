// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

namespace PortalPerf {

// How many instances sit in each instance folder. `parents` holds the folder each
// instance is in, one entry per instance, written however the instance list wrote
// it. `solid` turns a path into the form two paths are compared in (it may look at
// the disk), and is asked once for each distinct path, not once per instance.
QList<int> countByFolder(const QStringList& folders, const QStringList& parents, const std::function<QString(const QString&)>& solid);

// The key two folders are the same under: separators and case as the system treats them.
QString folderKey(const QString& path);

}  // namespace PortalPerf
