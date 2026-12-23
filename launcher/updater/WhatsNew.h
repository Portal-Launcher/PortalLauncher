// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>

#include "SelfUpdate.h"

namespace SelfUpdate {

// One line of a release's notes. `lead` is what the line begins with in bold, `go` the page of Portal it is about.
struct NoteLine {
    QString lead;
    QString text;
    QString go;
    // One of a list, and not a paragraph between them.
    bool item = false;
};

struct NoteSection {
    QString title;
    QList<NoteLine> lines;
};

struct Notes {
    QString intro;
    QList<NoteSection> sections;

    bool empty() const { return intro.isEmpty() && sections.isEmpty(); }
};

// Release notes are Markdown written by hand, with a part below them that the build adds (files, sums). This reads the
// written part as plain words. A line may end with a hidden comment that names a page, "<!-- go:discover -->" or
// "<!-- go:settings/storage -->". Nobody sees it on GitHub.
Notes readNotes(const QString& markdown);

struct KeptNotes {
    QString version;
    QString published;
    QString notes;
};

// What the last versions brought, kept on this PC so it can be read after the update and without a connection, and which
// of it the player has not been told about yet.
class WhatsNew {
   public:
    // Without a file nothing is kept.
    explicit WhatsNew(QString file = {});

    // What a check found. Pre-releases only for somebody who gets them.
    void learn(const QList<Release>& releases, bool beta);
    // Portal went from one version to a newer one, and the new one opened.
    void went(const QString& from, const QString& to);
    // The version that runs now. With `tell`, a newer one than the last time counts as an update.
    void ran(const QString& running, bool tell);

    // Everything between the version before and `running`, newest first. Empty when no update went in, or when nothing is
    // known about `running` itself yet.
    QList<KeptNotes> since(const QString& running) const;
    // Everything after `running` up to `next`, newest first: what an update will bring. Empty without the notes of `next`.
    QList<KeptNotes> between(const QString& running, const QString& next) const;
    // Everything up to `running`, newest first.
    QList<KeptNotes> upTo(const QString& running) const;
    QString from() const { return m_from; }

    // The player has yet to hear about `running`, and there is something to read.
    bool waiting(const QString& running) const;
    void said();

   private:
    void write() const;

    QString m_file;
    QList<KeptNotes> m_kept;
    QString m_from;
    QString m_to;
    QString m_ran;
    bool m_said = true;
    bool m_writable = true;
};

}  // namespace SelfUpdate
