// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "playflow/PastedThing.h"

namespace Portal {

class App;
class Library;

// The one way in for files, links and codes: what is dropped on the window, pasted with
// Ctrl V, typed into the palette, handed to the launcher by Windows (portal:// and
// modrinth:// links, a pack opened with it) or put in the create dialog's file source.
// Each is read once (PlayFlow::readPasted) and answered with the same first action.
class WayIn : public QObject {
    Q_OBJECT

   public:
    WayIn(App* app, Library* library, QObject* parent = nullptr);
    ~WayIn() override;

    static WayIn* current();

    // { kind, id, title, hint, icon, actions: [{ key, title, hint, icon }] } for text; kind is
    // "" when it is nothing Portal can use.
    Q_INVOKABLE QVariantMap read(const QString& text) const;
    // The same for a drag: its addresses (files come as file:// urls) and its text.
    Q_INVOKABLE QVariantMap readDrop(const QVariantList& urls, const QString& text) const;
    // Rows for the palette, the first action first.
    Q_INVOKABLE QVariantList offers(const QString& text) const;
    // Does what reading `text` offers (the action named, or the first). False when it was nothing.
    Q_INVOKABLE bool act(const QString& text, const QString& actionKey = QString());
    Q_INVOKABLE bool actOnDrop(const QVariantList& urls, const QString& text);
    // Ctrl V with no text field in front: what is on the clipboard, as a link or a copied file.
    Q_INVOKABLE bool paste();

    // A link Windows or a second launcher process handed over. Portal's own social links
    // go to Friends first (FriendsLinks); the rest land here.
    void open(const QUrl& url);
    // A start asked for from outside (a desktop shortcut, a second launcher process) while
    // the new window is up: it goes through Play like a press, so it asks in the window.
    // False when there is no such window or no such instance, and the caller does it the old way.
    static bool play(const QString& instanceId, const QVariantMap& target);

   signals:
    void navigateRequested(const QString& page, const QVariantMap& args);
    // The create dialog, starting from a pack: a path, an address or a share code.
    void importRequested(const QString& source);
    // pack (an invite id), friend or instance, for the Friends overlay.
    void linkRequested(const QString& kind, const QString& id);

   private:
    QVariantMap describe(const PlayFlow::Pasted& read) const;
    bool run(const PlayFlow::Pasted& read, const QString& actionKey);
    void openProject(const QString& slugOrId, const QString& type, const QString& version, bool pick);
    void openVersion(const QString& versionId);
    void claimLinkHandler();
    void openWaiting();

    App* m_app;
    Library* m_library;
    // Links that came before the window was listening.
    QList<QUrl> m_waiting;
    int m_waitedTurns = 0;
    static WayIn* s_current;
};

}  // namespace Portal
