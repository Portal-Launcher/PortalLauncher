// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace PortalSettings {

// The guides on portallauncher.com/help as the site's build lists them (help.json): what each is called, what it answers
// in a sentence, the words people look for it by, and its headings. Portal carries the list its release was made with.
struct Guide {
    struct Heading {
        QString title;
        QString id;
    };
    QString slug;
    QString title;
    QString answer;
    QString words;
    QList<Heading> headings;
    // Not translated yet: the English page is what there is.
    bool english = false;
};

struct GuideHit {
    int index = -1;
    double score = 0;
    // The part of the guide that answers it better than the guide's name does. Empty: the top.
    QString part;
    QString at;
};

struct HelpIndex {
    QString version;
    QList<Guide> guides;

    bool empty() const { return guides.isEmpty(); }
    const Guide* guide(const QString& slug) const;
    // The guides that answer `typed`, best first.
    QList<GuideHit> find(const QString& typed, int most) const;
};

// Empty for anything that is not such a list, or one made for a later Portal in a way this one cannot read.
HelpIndex readHelpIndex(const QByteArray& json);

// `page` with %1 filled in, in the language with this path ("" is English), told which Portal asks, so an older Portal is
// told what is newer in the guide. All of that is behind the #, which a browser keeps to itself.
QString guideUrl(const QString& page, const QString& languagePath, const QString& slug, const QString& version, const QString& system, const QString& at);

}  // namespace PortalSettings
