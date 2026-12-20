# SPDX-License-Identifier: GPL-3.0-only
# The stand-in for libraries/portal-update: same header, files copied from a folder. See include/portal/update.h.
add_library(portal_update_standin STATIC update.cpp include/portal/update.h)
target_include_directories(portal_update_standin PUBLIC include)
target_link_libraries(portal_update_standin PUBLIC bcrypt)
