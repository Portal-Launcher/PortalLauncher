// SPDX-License-Identifier: GPL-3.0-only
#include "PageTextView.h"

#include "CleanHtml.h"

void PageTextView::setHtml(const QString& html)
{
    QTextBrowser::setHtml(CleanHtml::rebuilt(html, m_pictures ? CleanHtml::Picture([](const QString& address) { return address; }) : nullptr,
                                             CleanHtml::Sizes::Kept));
}

void PageTextView::setText(const QString& text)
{
    if (Qt::mightBeRichText(text))
        setHtml(text);
    else
        setPlainText(text);
}

QVariant PageTextView::loadResource(int type, const QUrl& name)
{
    Q_UNUSED(type)
    Q_UNUSED(name)
    return {};
}
