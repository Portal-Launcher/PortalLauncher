// SPDX-License-Identifier: GPL-3.0-only
#include "PageView.h"

#include "CleanHtml.h"

void PageView::setHtml(const QString& html)
{
    QTextBrowser::setHtml(CleanHtml::rebuilt(html, m_pictures ? CleanHtml::Picture([](const QString& address) { return address; }) : nullptr,
                                             CleanHtml::Sizes::Kept));
}

void PageView::setText(const QString& text)
{
    if (Qt::mightBeRichText(text))
        setHtml(text);
    else
        setPlainText(text);
}

QVariant PageView::loadResource(int type, const QUrl& name)
{
    Q_UNUSED(type)
    Q_UNUSED(name)
    return {};
}
