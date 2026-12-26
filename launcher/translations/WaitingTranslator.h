// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QTranslator>
#include <mutex>

// Qt's own translator gives up when another thread is looking a word up at the same moment: it answers "no such word", and
// that one word then stands in English for as long as its page is open (QTranslator::translate only tries its lock, Qt 6.11).
// This one waits for its turn, which takes a few millionths of a second. Load it before it is installed.
class WaitingTranslator : public QTranslator {
   public:
    using QTranslator::QTranslator;

    QString translate(const char* context, const char* sourceText, const char* disambiguation = nullptr, int n = -1) const override
    {
        const std::lock_guard turn(m_turn);
        return QTranslator::translate(context, sourceText, disambiguation, n);
    }

   private:
    mutable std::mutex m_turn;
};
