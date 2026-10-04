// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverPrompts.h"

namespace Discovery {

namespace {
Prompts* s_active = nullptr;
}

Prompts* Prompts::active()
{
    return s_active;
}

void Prompts::setActive(Prompts* prompts)
{
    s_active = prompts;
}

}  // namespace Discovery
