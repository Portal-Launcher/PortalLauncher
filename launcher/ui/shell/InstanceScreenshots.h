// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>

namespace Portal {

class InstanceItem;

// The screenshots folder of one instance, newest first. Each entry is
// { shotId, file, thumbnail, name, taken, width, height, world }; the
// thumbnails are decoded small by the image provider, only when shown.
class InstanceScreenshots : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(QVariantList all READ all NOTIFY allChanged)

   public:
    explicit InstanceScreenshots(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QVariantList all() const { return m_all; }

    Q_INVOKABLE void useAsCover(const QVariant& shot);
    Q_INVOKABLE void copy(const QVariant& shot);
    Q_INVOKABLE void open(const QVariant& shot);
    Q_INVOKABLE void openFolder();
    Q_INVOKABLE void remove(const QVariant& shot);
    // Brings back the screenshot that `removed` gave this number for, when the recycle bin still has it.
    Q_INVOKABLE bool undoRemove(int token);

    // "2026-10-02_14.31.52.png" is when it was taken; anything else falls back to the file's time.
    static double takenFromName(const QString& fileName, double fallback);

   signals:
    void instanceChanged();
    void allChanged();
    // A screenshot was deleted. `token` is what undoRemove takes to bring it back, or 0 when it is gone for good.
    void removed(const QString& name, int token);

   private:
    QString folder() const;
    void reload();

    QPointer<InstanceItem> m_item;
    QVariantList m_all;
    QFileSystemWatcher m_watcher;
    QTimer m_timer;
    int m_generation = 0;
    // Where each deleted screenshot was, and where the recycle bin put it.
    struct Binned {
        QString path;
        QString inBin;
    };
    QHash<int, Binned> m_binned;
    int m_lastToken = 0;
};

}  // namespace Portal
