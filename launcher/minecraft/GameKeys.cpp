// SPDX-License-Identifier: GPL-3.0-only
#include "GameKeys.h"

#include <QHash>

namespace GameKeys {

namespace {

const Key kKeys[] = {
    { 2, "1", Qt::Key_1, false },
    { 3, "2", Qt::Key_2, false },
    { 4, "3", Qt::Key_3, false },
    { 5, "4", Qt::Key_4, false },
    { 6, "5", Qt::Key_5, false },
    { 7, "6", Qt::Key_6, false },
    { 8, "7", Qt::Key_7, false },
    { 9, "8", Qt::Key_8, false },
    { 10, "9", Qt::Key_9, false },
    { 11, "0", Qt::Key_0, false },
    { 12, "minus", Qt::Key_Minus, false },
    { 13, "equal", Qt::Key_Equal, false },
    { 14, "backspace", Qt::Key_Backspace, false },
    { 15, "tab", Qt::Key_Tab, false },
    { 16, "q", Qt::Key_Q, false },
    { 17, "w", Qt::Key_W, false },
    { 18, "e", Qt::Key_E, false },
    { 19, "r", Qt::Key_R, false },
    { 20, "t", Qt::Key_T, false },
    { 21, "y", Qt::Key_Y, false },
    { 22, "u", Qt::Key_U, false },
    { 23, "i", Qt::Key_I, false },
    { 24, "o", Qt::Key_O, false },
    { 25, "p", Qt::Key_P, false },
    { 26, "left.bracket", Qt::Key_BracketLeft, false },
    { 27, "right.bracket", Qt::Key_BracketRight, false },
    { 28, "enter", Qt::Key_Return, false },
    { 29, "left.control", Qt::Key_Control, false },
    { 30, "a", Qt::Key_A, false },
    { 31, "s", Qt::Key_S, false },
    { 32, "d", Qt::Key_D, false },
    { 33, "f", Qt::Key_F, false },
    { 34, "g", Qt::Key_G, false },
    { 35, "h", Qt::Key_H, false },
    { 36, "j", Qt::Key_J, false },
    { 37, "k", Qt::Key_K, false },
    { 38, "l", Qt::Key_L, false },
    { 39, "semicolon", Qt::Key_Semicolon, false },
    { 40, "apostrophe", Qt::Key_Apostrophe, false },
    { 41, "grave.accent", Qt::Key_QuoteLeft, false },
    { 42, "left.shift", Qt::Key_Shift, false },
    { 43, "backslash", Qt::Key_Backslash, false },
    { 44, "z", Qt::Key_Z, false },
    { 45, "x", Qt::Key_X, false },
    { 46, "c", Qt::Key_C, false },
    { 47, "v", Qt::Key_V, false },
    { 48, "b", Qt::Key_B, false },
    { 49, "n", Qt::Key_N, false },
    { 50, "m", Qt::Key_M, false },
    { 51, "comma", Qt::Key_Comma, false },
    { 52, "period", Qt::Key_Period, false },
    { 53, "slash", Qt::Key_Slash, false },
    { 54, "right.shift", 0, false },
    { 55, "keypad.multiply", Qt::Key_Asterisk, true },
    { 56, "left.alt", Qt::Key_Alt, false },
    { 57, "space", Qt::Key_Space, false },
    { 58, "caps.lock", Qt::Key_CapsLock, false },
    { 59, "f1", Qt::Key_F1, false },
    { 60, "f2", Qt::Key_F2, false },
    { 61, "f3", Qt::Key_F3, false },
    { 62, "f4", Qt::Key_F4, false },
    { 63, "f5", Qt::Key_F5, false },
    { 64, "f6", Qt::Key_F6, false },
    { 65, "f7", Qt::Key_F7, false },
    { 66, "f8", Qt::Key_F8, false },
    { 67, "f9", Qt::Key_F9, false },
    { 68, "f10", Qt::Key_F10, false },
    { 69, "num.lock", Qt::Key_NumLock, false },
    { 70, "scroll.lock", Qt::Key_ScrollLock, false },
    { 71, "keypad.7", Qt::Key_7, true },
    { 72, "keypad.8", Qt::Key_8, true },
    { 73, "keypad.9", Qt::Key_9, true },
    { 74, "keypad.subtract", Qt::Key_Minus, true },
    { 75, "keypad.4", Qt::Key_4, true },
    { 76, "keypad.5", Qt::Key_5, true },
    { 77, "keypad.6", Qt::Key_6, true },
    { 78, "keypad.add", Qt::Key_Plus, true },
    { 79, "keypad.1", Qt::Key_1, true },
    { 80, "keypad.2", Qt::Key_2, true },
    { 81, "keypad.3", Qt::Key_3, true },
    { 82, "keypad.0", Qt::Key_0, true },
    { 83, "keypad.decimal", Qt::Key_Period, true },
    { 87, "f11", Qt::Key_F11, false },
    { 88, "f12", Qt::Key_F12, false },
    { 100, "f13", Qt::Key_F13, false },
    { 101, "f14", Qt::Key_F14, false },
    { 102, "f15", Qt::Key_F15, false },
    { 156, "keypad.enter", Qt::Key_Enter, true },
    { 157, "right.control", 0, false },
    { 181, "keypad.divide", Qt::Key_Slash, true },
    { 183, "print.screen", Qt::Key_Print, false },
    { 184, "right.alt", Qt::Key_AltGr, false },
    { 197, "pause", Qt::Key_Pause, false },
    { 199, "home", Qt::Key_Home, false },
    { 200, "up", Qt::Key_Up, false },
    { 201, "page.up", Qt::Key_PageUp, false },
    { 203, "left", Qt::Key_Left, false },
    { 205, "right", Qt::Key_Right, false },
    { 207, "end", Qt::Key_End, false },
    { 208, "down", Qt::Key_Down, false },
    { 209, "page.down", Qt::Key_PageDown, false },
    { 210, "insert", Qt::Key_Insert, false },
    { 211, "delete", Qt::Key_Delete, false },
    { 219, "left.win", Qt::Key_Meta, false },
    { 220, "right.win", 0, false },
};

}  // namespace

const Key* byCode(int code)
{
    for (const Key& key : kKeys) {
        if (key.code == code)
            return &key;
    }
    return nullptr;
}

const Key* byQtKey(int wanted, bool keypad)
{
    for (const Key& key : kKeys) {
        if (key.key != 0 && key.key == wanted && key.keypad == keypad)
            return &key;
    }
    return nullptr;
}

int fromEvdev(int code)
{
    if (code >= 1 && code <= 88)
        return code;
    static const QHash<int, int> later = { { 96, 156 },  { 97, 157 },  { 98, 181 },  { 99, 183 },  { 100, 184 }, { 102, 199 },
                                           { 103, 200 }, { 104, 201 }, { 105, 203 }, { 106, 205 }, { 107, 207 }, { 108, 208 },
                                           { 109, 209 }, { 110, 210 }, { 111, 211 }, { 119, 197 }, { 125, 219 }, { 126, 220 } };
    return later.value(code, 0);
}

}  // namespace GameKeys
