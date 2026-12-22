// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QCoreApplication>
#include <QFileInfo>
#include <QObject>
#include <QPointer>
#include <QtConcurrent>

#include <functional>

#include "care/TidyFiles.h"
#include "java/JavaCare.h"

namespace Java {

// JavaCare::putInPlace on a worker thread. `done` is called back on the interface thread with what went wrong,
// "" when nothing did, unless `context` is gone by then.
inline void placeJava(QObject* context, const QString& staged, const QString& finalPath, std::function<void(const QString& error)> done)
{
    QPointer<QObject> guard(context);
    (void)QtConcurrent::run([guard, staged, finalPath, done = std::move(done)] {
        const QString error = JavaCare::putInPlace(staged, finalPath);
        // So housekeeping can tell a Java Portal fetched from one a person put there.
        if (error.isEmpty())
            Care::markJava(finalPath);
        JavaCare::tidyStaging(QFileInfo(finalPath).path());
        QMetaObject::invokeMethod(
            qApp,
            [guard, error, done] {
                if (guard)
                    done(error);
            },
            Qt::QueuedConnection);
    });
}

}  // namespace Java
