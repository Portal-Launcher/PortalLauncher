// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QTextBrowser>

// Shows a page that somebody else wrote. Whatever it is given is written anew first (CleanHtml), so what it can name is
// the web, and the only thing it can do is link there.
class PageTextView : public QTextBrowser {
    Q_OBJECT

   public:
    explicit PageTextView(QWidget* parent = nullptr) : QTextBrowser(parent) {}

   public slots:
    void setHtml(const QString& html);
    // Rich text or plain, whichever it is, like the one it stands in for.
    void setText(const QString& text);

   protected:
    // A view that fetches the pictures of a page itself says so; without that they are left out.
    explicit PageTextView(bool pictures, QWidget* parent) : QTextBrowser(parent), m_pictures(pictures) {}

    // Nothing is read from this PC or the network while the page is laid out.
    QVariant loadResource(int type, const QUrl& name) override;

   private:
    bool m_pictures = false;
};
