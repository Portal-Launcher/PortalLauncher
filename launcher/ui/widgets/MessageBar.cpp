// SPDX-License-Identifier: GPL-3.0-only
#include "MessageBar.h"

#include <QAccessible>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

#include "Application.h"

namespace {
constexpr int TICK_MS = 200;
constexpr int MOST_WAITING = 5;
}  // namespace

bool MessageBar::Message::same(const Message& other) const
{
    return kind == other.kind && title == other.title && detail == other.detail && button == other.button && key == other.key;
}

MessageBar::MessageBar(QWidget* parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("messageBar"));
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Button);

    m_icon = new QLabel(this);
    // Names of packs and players end up in here, so none of it is read as markup.
    m_title = new QLabel(this);
    m_title->setTextFormat(Qt::PlainText);
    m_title->setWordWrap(true);
    QFont bold = m_title->font();
    bold.setBold(true);
    m_title->setFont(bold);
    m_detail = new QLabel(this);
    m_detail->setTextFormat(Qt::PlainText);
    m_detail->setWordWrap(true);
    m_button = new QPushButton(this);
    m_close = new QToolButton(this);
    m_close->setAutoRaise(true);
    m_close->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
    m_close->setToolTip(tr("Dismiss"));

    auto* words = new QVBoxLayout;
    words->setSpacing(1);
    words->addWidget(m_title);
    words->addWidget(m_detail);

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(10, 6, 6, 6);
    row->setSpacing(10);
    row->addWidget(m_icon);
    row->addLayout(words, 1);
    row->addWidget(m_button);
    row->addWidget(m_close);

    connect(m_button, &QPushButton::clicked, this, [this] {
        const QString key = m_current.key;
        // Pressed is not let go by.
        m_current.key.clear();
        advance();
        emit pressed(key);
    });
    connect(m_close, &QToolButton::clicked, this, &MessageBar::advance);
    m_clock.setInterval(TICK_MS);
    connect(&m_clock, &QTimer::timeout, this, &MessageBar::tick);
    hide();
}

void MessageBar::say(const QString& kind, const QString& title, const QString& detail, const QString& button, const QString& key)
{
    const Message message{ kind, title, detail, button, key };
    // The same again is said once, with how often.
    if (m_showing && m_current.same(message)) {
        m_current.times++;
        show(m_current);
        return;
    }
    const auto known = std::find_if(m_waiting.begin(), m_waiting.end(), [&message](const Message& one) { return one.same(message); });
    if (known != m_waiting.end()) {
        known->times++;
        return;
    }
    m_waiting.append(message);
    if (m_waiting.size() > MOST_WAITING) {
        // One that went wrong, or has a button, is never lost unseen.
        const auto spare = std::find_if(m_waiting.begin(), m_waiting.end(), [](const Message& one) {
            return one.button.isEmpty() && (one.kind == QLatin1String("success") || one.kind == QLatin1String("info"));
        });
        if (spare != m_waiting.end())
            m_waiting.erase(spare);
    }
    if (!m_showing)
        advance();
}

void MessageBar::withdraw(const QString& prefix)
{
    QStringList gone;
    for (auto it = m_waiting.begin(); it != m_waiting.end();) {
        if (!it->key.isEmpty() && it->key.startsWith(prefix)) {
            gone.append(it->key);
            it = m_waiting.erase(it);
        } else {
            ++it;
        }
    }
    for (const QString& key : std::as_const(gone))
        emit left(key);
    if (m_showing && !m_current.key.isEmpty() && m_current.key.startsWith(prefix))
        advance();
}

void MessageBar::advance()
{
    const QString gone = m_showing ? m_current.key : QString();
    if (m_waiting.isEmpty()) {
        m_showing = false;
        m_clock.stop();
        hide();
    } else {
        m_showing = true;
        m_current = m_waiting.takeFirst();
        show(m_current);
    }
    if (!gone.isEmpty())
        emit left(gone);
}

void MessageBar::show(const Message& message)
{
    const QString heading = message.times > 1 ? tr("%1 (%2 times)").arg(message.title).arg(message.times) : message.title;
    const auto sign = message.kind == QLatin1String("error")     ? QStyle::SP_MessageBoxCritical
                      : message.kind == QLatin1String("warning") ? QStyle::SP_MessageBoxWarning
                      : message.kind == QLatin1String("success") ? QStyle::SP_DialogApplyButton
                                                                 : QStyle::SP_MessageBoxInformation;
    m_icon->setPixmap(style()->standardIcon(sign, nullptr, this).pixmap(18, 18));
    m_title->setText(heading);
    m_detail->setText(message.detail);
    m_detail->setVisible(!message.detail.isEmpty());
    m_button->setText(message.button);
    m_button->setVisible(!message.button.isEmpty());
    m_left = life();
    setAccessibleName(message.detail.isEmpty() ? heading : heading + QStringLiteral(". ") + message.detail);
    QFrame::show();
    m_clock.start();
#ifndef QT_NO_ACCESSIBILITY
    QAccessibleEvent alert(this, QAccessible::Alert);
    QAccessible::updateAccessibility(&alert);
#endif
}

int MessageBar::life() const
{
    if (m_current.mustBeRead())
        return 16000;
    if (m_current.kind == QLatin1String("error"))
        return 8000;
    return m_current.button.isEmpty() ? 4200 : 7000;
}

void MessageBar::tick()
{
    // Held while the pointer or the keyboard is on it, and while a game or something else is in front and nobody reads it.
    const bool front = window()->isActiveWindow();
    if (underMouse() || m_button->hasFocus() || m_close->hasFocus() || window()->isMinimized())
        return;
    if (!front && (m_current.mustBeRead() || !APPLICATION->updatesAreAllowed()))
        return;
    m_left -= TICK_MS;
    // With others waiting, one that only says something gives way sooner.
    const bool sooner = !m_waiting.isEmpty() && m_current.button.isEmpty() && life() - m_left >= 2400;
    if (m_left <= 0 || sooner)
        advance();
}

void MessageBar::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::StyleChange && m_showing && m_close)
        m_close->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
    QFrame::changeEvent(event);
}
