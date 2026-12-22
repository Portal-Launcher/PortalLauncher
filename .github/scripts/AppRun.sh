#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
#
# Starts Portal out of the AppImage, in one of two ways:
#
#   system   with this system's C library, graphics libraries and what those stand on, and Portal's own for the rest.
#            A graphics driver is part of the system and is made for the system's C library: with an older one from the
#            AppImage in its place it cannot be loaded, and Portal cannot open a window.
#   own      with everything from the AppImage, through its own loader, for a system older than the one it was built on.
#
# The system's own loader says whether everything Portal needs is there. PORTAL_LIBRARIES=own or =system decides by hand.
here=$(dirname "$(readlink -f "$0")")
[ -n "$APPDIR" ] || export APPDIR="$here"
[ -n "$ARGV0" ] || export ARGV0="$0"
loader=@LOADER@

fits() {
    [ -x "$loader" ] || return 1
    # Every file Portal cannot open a window or a page without; in English, whatever the system speaks
    for file in @FILES@; do
        said=$(LC_ALL=C "$loader" --list "$here/$file" 2>&1) || return 1
        case $said in *"not found"*) return 1 ;; esac
    done
}

case $PORTAL_LIBRARIES in
    own) way=own ;;
    system) way=system ;;
    *) if fits; then way=system; else way=own; fi ;;
esac
unset PORTAL_LIBRARIES
[ $way = own ] && exec "$here/bin/portallauncher" "$@"

# What .env in this folder says to the other way
export PORTALLAUNCHER_DISABLE_GLVULKAN=1 QT_QPA_PLATFORMTHEME="${QT_QPA_PLATFORMTHEME:-xdgdesktopportal}"
# Plugins of another Qt cannot be used by this one
unset QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH
exec "$here/system/bin/portallauncher" "$@"
