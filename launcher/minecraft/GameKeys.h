// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// The keys of a keyboard as Minecraft names them, for binding one by pressing it.
namespace GameKeys {

struct Key {
    // What LWJGL 2 called it and options.txt holds up to 1.12: the number the first PC keyboards sent,
    // with 128 added for the keys that came later.
    int code;
    // Its name since 1.13, without the "key.keyboard." in front.
    const char* name;
    // Qt's name for it, 0 where Qt does not tell it from its twin on the other side.
    int key;
    bool keypad;
};

const Key* byCode(int code);
const Key* byQtKey(int key, bool keypad);
// Linux numbers the first 88 keys the same way and the later ones in an order of its own. 0 for the rest.
int fromEvdev(int code);

}  // namespace GameKeys
