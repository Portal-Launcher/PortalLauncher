// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QWindow>

class QWidget;

namespace Portal {

class Library;

// Things the interface asks of the application as a whole: messages to show,
// links to open, and the launcher's older dialogs for everything that has
// not been rebuilt yet.
class App : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(bool customChrome READ customChrome CONSTANT)
    Q_PROPERTY(QStringList pages READ pages CONSTANT)
    Q_PROPERTY(QString discordUrl READ discordUrl CONSTANT)
    // The classic window is the main one, and there is no other.
    Q_PROPERTY(bool classic READ classic CONSTANT)

   public:
    App(Library* library, QObject* parent = nullptr);
    ~App() override;

    // The one the window made, for the backend objects that need to say something.
    static App* current() { return s_current; }

    void setWindow(QWindow* window) { m_window = window; }
    void setCustomChrome(bool on) { m_customChrome = on; }
    void setClassic(bool on) { m_classic = on; }
    bool classic() const { return m_classic; }
    // Scripted runs leave the older dialogs and the browser alone.
    void setHeadless(bool on) { m_headless = on; }
    bool headless() const { return m_headless; }

    QString version() const;
    // The pages that have a working backend; the interface offers only these.
    QStringList pages() const;
    bool customChrome() const { return m_customChrome; }
    // Portal's Discord invite, empty in a build without one (every place that offers it hides then).
    QString discordUrl() const;

    Q_INVOKABLE void toast(const QString& kind, const QString& title, const QString& detail = QString());
    // A toast with one button. Pressing it emits toastActionTriggered(actionKey);
    // whoever asked for the toast listens for its key.
    Q_INVOKABLE void toastAction(const QString& kind, const QString& title, const QString& detail, const QString& actionLabel,
                                 const QString& actionKey);
    // Takes back the messages whose key starts with `prefix`, shown or waiting: their button would do nothing now.
    Q_INVOKABLE void withdrawToasts(const QString& prefix) { emit toastsWithdrawn(prefix); }
    // A shortcut on the desktop that starts an instance, or goes straight into a world or a server of it:
    // { instanceId, kind: "" | "world" | "server", name, folder | address }.
    Q_INVOKABLE void makeShortcut(const QVariantMap& entry);
    Q_INVOKABLE void openLegacy(const QString& what, const QString& arg = QString());
    // Opens a web page in the browser, and nothing but a web page.
    Q_INVOKABLE void openExternal(const QString& url);
    // Opens a folder on this PC in the file manager.
    Q_INVOKABLE void openFolder(const QString& path);
    // The page on portallauncher.com/help for an article slug (or one of Prism's old page names); the help home without one.
    Q_INVOKABLE QString helpUrl(const QString& article = QString()) const;
    // The one pixel edge Windows draws round the window takes this tone, so it
    // belongs to the interface instead of showing up as a pale line on a dark window.
    Q_INVOKABLE void tintFrame(const QColor& edge, bool dark) { emit frameTinted(edge, dark); }
    // Every toast asked for so far, kept only in a scripted run so a script can check what was said.
    Q_INVOKABLE QVariantList toastLog() const { return m_toastLog; }
    // Sets a property the way C++ does, which leaves a binding the caller has on it in place.
    // An assignment in QML ends it.
    Q_INVOKABLE void put(QObject* object, const QString& property, const QVariant& value) const;
    // Hands memory the window no longer uses back to the system (see ShellRest.cpp).
    Q_INVOKABLE void rest(bool page = true);
    // A game is running and the window is not in front (Main.qml says so): see Sleeper.
    Q_INVOKABLE void stepAside(bool aside)
    {
        if (m_aside == aside)
            return;
        m_aside = aside;
        emit asideChanged();
    }
    bool aside() const { return m_aside; }
    // A page that could not be loaded is read anew the next time it is asked for (see PageLoader.qml).
    Q_INVOKABLE void forgetFailedPages();


    bool eventFilter(QObject* watched, QEvent* event) override;

   signals:
    void asideChanged();
    void toastRequested(const QString& kind, const QString& title, const QString& detail);
    void toastActionRequested(const QString& kind, const QString& title, const QString& detail, const QString& actionLabel,
                              const QString& actionKey);
    void toastsWithdrawn(const QString& prefix);
    // The same for the classic window's message bar. Without a button both of the last are empty.
    void classicToast(const QString& kind, const QString& title, const QString& detail, const QString& actionLabel, const QString& actionKey);
    // Emitted by the toast itself when its button is pressed.
    void toastActionTriggered(const QString& actionKey);
    // The message with this button is gone from the screen, pressed or not.
    void toastLeft(const QString& actionKey);
    void legacyRequested(const QString& what, const QString& arg);
    void externalRequested(const QString& url);
    void navigateRequested(const QString& page, const QVariantMap& args);
    void frameTinted(const QColor& edge, bool dark);

   private:
    bool m_aside = false;
    void runOnMainWindow(const char* slot, const QString& instanceId = QString());
    void adopt(QWidget* dialog);

    static App* s_current;

    Library* m_library;
    QPointer<QWindow> m_window;
    bool m_customChrome = false;
    bool m_classic = false;
    bool m_headless = false;
    QVariantList m_toastLog;
};

}  // namespace Portal
