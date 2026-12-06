// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>

#include "ShellCovers.h"

namespace Portal {

// What the library view needs to know about one instance to filter, sort and
// group it. InstanceItem is the real one; a test can use a plain stand-in.
class Listed {
   public:
    enum class Kind { Unknown, Vanilla, Modded };

    virtual ~Listed() = default;

    // What the interface receives.
    virtual QObject* object() = 0;
    virtual QString id() const = 0;
    virtual QString name() const = 0;
    virtual QString mcVersion() const = 0;
    virtual QString loader() const = 0;
    // Unknown until the facts have been read, and when they cannot be read.
    virtual Kind kind() const = 0;
    virtual QString group() const = 0;
    virtual bool pinned() const = 0;
    virtual bool shared() const = 0;
    virtual bool hasUpdate() const = 0;
    virtual double lastPlayed() const = 0;
    virtual double created() const = 0;
    virtual double playedSeconds() const = 0;
    virtual bool usesDefaultCover() const = 0;
    // The default picture the view picked for it (a name from the CoverPicker).
    virtual void setDefaultArt(const QString& art) = 0;
    // Bytes on disk, or -1 while that has not been measured.
    virtual double sizeBytes() const { return -1; }
    // A version file that cannot be read, or anything else that wants the person's eyes.
    virtual bool needsAttention() const { return false; }
};

// The list of instances, as far as the library view is concerned. Library is
// the real one, a test brings its own.
class ItemSource : public QObject {
    Q_OBJECT

   public:
    using QObject::QObject;

    virtual QList<Listed*> items() const = 0;
    // [{ name, title, count, icon, color, collapsed }] in the order the groups are shown
    virtual QVariantList groups() const = 0;
    virtual const CoverPicker& covers() const = 0;
    // Somebody wants to sort or show by size: measure what has not been measured yet.
    // The answers come back as `invalidated`.
    virtual void wantSizes() {}

   signals:
    // Something an instance is filtered or sorted by changed; the view starts over.
    void invalidated();
    // Said at once, while the item still exists, so the view can let go of it
    // before it is deleted.
    void itemAdded(Portal::Listed* item);
    void itemRemoving(Portal::Listed* item);
};

}  // namespace Portal
