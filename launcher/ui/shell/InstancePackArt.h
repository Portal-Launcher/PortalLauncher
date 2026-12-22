// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QObject>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <memory>

namespace Portal {

class Store;

// The picture a modpack shows on Modrinth or CurseForge, for the instances that
// were made from one. The answer is kept between runs with the day it was given,
// so a pack is asked about once a week at most. Everything that is due goes out
// in one request per site, a few seconds after the library is up, and the
// pictures are fetched two at a time into the folder Discover keeps its own in.
class PackArt : public QObject {
    Q_OBJECT

   public:
    struct Answer {
        // Where the picture is; empty when the pack has none.
        QString picture;
        // The picture is the pack's square logo rather than a wide one from its gallery.
        bool logo = false;
        // The square logo itself, whichever picture was picked; Discord shows it beside the pack's name.
        QString icon;
        // False for an answer an older build wrote down, which never looked at the logo.
        bool iconKnown = true;
        // False for an answer from before the full-size picture was asked for: those hold Modrinth's
        // 350 pixel copy, which is too small to fill a card.
        bool whole = true;
        // The picture the page puts first, when that one was too small and another was taken. A new one is looked at again.
        QString lead;
        // Known once the picture has been fetched and looked at.
        QSize size;
        QList<QColor> swatches;
        QString title;
        QString author;
        QString summary;
        QString page;
        // When the site was asked, in ms since the epoch. 0: never.
        qint64 at = 0;
        bool operator==(const Answer&) const = default;
    };

    // How long an answer stands before the site is asked again.
    static constexpr qint64 kFreshMs = 7LL * 24 * 60 * 60 * 1000;
    // A picture that would not download is tried again after this long.
    static constexpr qint64 kRetryMs = 6LL * 60 * 60 * 1000;

    static QString keyFor(const QString& type, const QString& project);
    static Answer fromJson(const QJsonValue& value);
    static QJsonValue toJson(const Answer& answer);
    // True when the site should be asked (again).
    static bool due(const Answer& answer, qint64 now);
    // What a project's description says its picture is: the featured gallery picture, else the
    // first one of the game and not of its menus, else the logo. `modrinth` false reads CurseForge's shape.
    static Answer pick(const QJsonObject& project, bool modrinth);
    // Every picture of the project's own page, the one to use first. The next is tried when one turns out
    // too small to fill a card.
    static QStringList pictures(const QJsonObject& project, bool modrinth);

    explicit PackArt(Store* store, QObject* parent = nullptr);

    Answer answer(const QString& type, const QString& project) const;
    // Asks later, with everything else that is waiting. Nothing happens for an answer that is still fresh.
    void want(const QString& type, const QString& project);

    // For scripted checks: how many requests went out to the sites since the start.
    int requestsSent() const { return m_requests; }

   signals:
    void answered(const QString& type, const QString& project);

   private:
    struct Picture {
        QString type;
        QString project;
        Answer answer;
        // What is left to try, and the first one, which stands when none is large enough.
        QStringList others;
        std::shared_ptr<const Answer> first = {};
    };
    void begin();
    void ask(const QString& type, const QStringList& projects);
    void settle(const QString& type, const QString& project, const Answer& answer);
    void nextPicture();
    void measure(const Picture& job, const QString& file);
    void finishPicture(const Picture& job);

    Store* m_store;
    QTimer m_start;
    // type -> projects waiting for the next request.
    QHash<QString, QStringList> m_waiting;
    // Asked this session already, whatever came of it.
    QSet<QString> m_asked;
    QList<Picture> m_pictures;
    int m_fetching = 0;
    bool m_asking = false;
    int m_requests = 0;
};

}  // namespace Portal
