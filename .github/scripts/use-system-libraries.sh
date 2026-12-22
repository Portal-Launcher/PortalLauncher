#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
#
# Gives an AppImage's folder a second way to start: with the system's C library and graphics libraries (AppRun.sh says
# why and when). After sharun and write-qt-conf.sh, before mkappimage.
#
#   use-system-libraries.sh <AppDir>
#
# system/bin has the programs, asking for the system's loader; system/lib links to those of the bundled libraries that
# are used either way. The libraries and plugins themselves are there once.
set -euo pipefail
# The runner's own Qt must not stand in for a library that is not found here
unset LD_LIBRARY_PATH
tree=$(cd "$1" && pwd)
here=$(cd "$(dirname "$0")" && pwd)
case $(uname -m) in
    x86_64) loader=/lib64/ld-linux-x86-64.so.2 ;;
    aarch64) loader=/lib/ld-linux-aarch64.so.1 ;;
esac

# From the system: the C and C++ libraries; what a graphics driver brings or stands on (Mesa's and NVIDIA's), because
# only one of each can be loaded; and what belongs to the system's own fonts and devices, glib included. Nothing that a
# desktop can be without (libOpenGL, libwayland-cursor, libgthread, libsystemd): one of these missing, and Portal starts the old way.
system='ld-linux|libc|libm|libdl|libpthread|librt|libresolv|libutil|libanl|libmvec|libnss_.*|libstdc\+\+|libgcc_s'
system+='|libGL|libGLX|libGLdispatch|libEGL|libGLESv2|libgbm|libdrm|libwayland-(client|server|egl)|libffi'
system+='|libX11|libX11-xcb|libXau|libXdmcp|libbsd|libmd|libXext|libxcb|libxcb-(dri2|dri3|glx|present|randr|shm|sync|xfixes)'
system+='|libz|libzstd|liblzma|libexpat|libudev'
system+='|libfontconfig|libfreetype|libpng16|libbrotli.*'
system+='|libglib-2|libgobject-2|libgio-2|libgmodule-2|libpcre2-8|libmount|libblkid|libselinux'

mkdir -p "$tree/system/bin" "$tree/system/lib"
ln -sfn ../share "$tree/system/share"
# sharun keeps Qt's libraries under shared/lib in the folder they had on the runner
qt=$(dirname "$(cd "$tree" && find shared/lib -name libQt6Core.so.6 -print -quit)")
test -e "$tree/$qt/libQt6Core.so.6"
taken=()
for lib in "$tree"/shared/lib/*.so* "$tree/$qt"/*.so*; do
    name=$(basename "$lib")
    if [[ $name =~ ^($system)(\.0)?\.so ]]; then
        taken+=("$name")
    else
        ln -sfn "../../$(realpath -s --relative-to="$tree" "$lib")" "$tree/system/lib/$name"
    fi
done
echo "From the system when it is new enough: ${taken[*]}"

# Where each file looks for the bundled libraries. As RPATH, which holds for what those libraries need as well, and
# unlike LD_LIBRARY_PATH says nothing to the programs Portal starts.
look_in() {
    patchelf --force-rpath --set-rpath "\$ORIGIN/$(realpath --relative-to="$(dirname "$1")" "$tree/system/lib")" "$1"
}
for program in portallauncher portallauncher_updater QtWebEngineProcess; do
    cp "$tree/shared/bin/$program" "$tree/system/bin/$program"
    patchelf --set-interpreter "$loader" "$tree/system/bin/$program"
    look_in "$tree/system/bin/$program"
done
count=0
while IFS= read -r -d '' plugin; do
    look_in "$plugin"
    count=$((count + 1))
done < <(find "$tree/shared/lib" "$tree/qml" -mindepth 2 -type f -name '*.so' -print0)
echo "$count plugins and modules look in system/lib"

plugins=$(sed -n 's/^Plugins = //p' "$tree/bin/qt.conf")
printf '[Paths]\nPrefix = ../..\nPlugins = %s\nQmlImports = qml\nLibraryExecutables = system/bin\nData = .\nTranslations = translations\n' "$plugins" > "$tree/system/bin/qt.conf"

files="system/bin/portallauncher system/bin/QtWebEngineProcess"
for platform in xcb wayland; do
    file=$(cd "$tree" && find shared/lib -path "*/platforms/libq$platform*.so" -print | sort | tr '\n' ' ')
    test -n "$file"
    files+=" $file"
done
rm -f "$tree/AppRun"
sed -e "s#@LOADER@#$loader#" -e "s#@FILES@#${files% }#" "$here/AppRun.sh" > "$tree/AppRun"
chmod +x "$tree/AppRun"
sh -n "$tree/AppRun"

# On the machine it was built on, the system's way has to fit, with the AppImage's own Qt
for file in $files; do
    echo "$file:"
    "$loader" --list "$tree/$file" | sort | tee "$tree.libraries"
    if grep "not found" "$tree.libraries" || ! grep -qE 'system/(bin/\.\./)?lib/libQt6Core\.so\.6 ' "$tree.libraries"; then
        echo "::error::$file does not find its libraries beside the system's"
        exit 1
    fi
done
rm "$tree.libraries"
