// SPDX-License-Identifier: GPL-3.0-only
#include "NbtText.h"

namespace NbtText {

QString read(const std::string& bytes)
{
    QString text;
    text.reserve(static_cast<qsizetype>(bytes.size()));
    const auto at = [&bytes](size_t i) { return i < bytes.size() ? static_cast<unsigned char>(bytes[i]) : 0U; };
    // How many of the bytes after `i` go on with the letter it starts.
    const auto follows = [&at](size_t i, int count) {
        for (int n = 1; n <= count; n++) {
            if ((at(i + n) & 0xC0) != 0x80)
                return false;
        }
        return true;
    };
    for (size_t i = 0; i < bytes.size();) {
        const char32_t first = at(i);
        const char32_t second = at(i + 1) & 0x3F;
        const char32_t third = at(i + 2) & 0x3F;
        if (first < 0x80) {
            text += QChar(static_cast<char16_t>(first));
            i += 1;
        } else if ((first & 0xE0) == 0xC0 && follows(i, 1)) {
            text += QChar(static_cast<char16_t>(((first & 0x1F) << 6) | second));
            i += 2;
        } else if ((first & 0xF0) == 0xE0 && follows(i, 2)) {
            // Half of an emoji too: the other half follows, and side by side they are one.
            text += QChar(static_cast<char16_t>(((first & 0x0F) << 12) | (second << 6) | third));
            i += 3;
        } else if ((first & 0xF8) == 0xF0 && follows(i, 3)) {
            const char32_t whole = ((first & 0x07) << 18) | (second << 12) | (third << 6) | (at(i + 3) & 0x3F);
            text += whole > 0xFFFF && whole <= 0x10FFFF ? QString::fromUcs4(&whole, 1) : QString(QChar(QChar::ReplacementCharacter));
            i += 4;
        } else {
            text += QChar(QChar::ReplacementCharacter);
            i += 1;
        }
    }
    return text;
}

std::string write(const QString& text)
{
    std::string bytes;
    bytes.reserve(static_cast<size_t>(text.size()));
    for (const QChar letter : text) {
        const unsigned c = letter.unicode();
        if (c != 0 && c < 0x80) {
            bytes += static_cast<char>(c);
        } else if (c < 0x800) {
            bytes += static_cast<char>(0xC0 | (c >> 6));
            bytes += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            bytes += static_cast<char>(0xE0 | (c >> 12));
            bytes += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            bytes += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return bytes;
}

}  // namespace NbtText
