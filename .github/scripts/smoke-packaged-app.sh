#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
#
# Starts a packaged launcher (the AppImage's AppRun, or the binary inside the
# macOS .app) and fails unless it opens the new interface. A launcher that is
# missing a QML module, a Qt plugin or WebEngine's helper still starts: it just
# falls back to the classic window, or crashes the first time somebody opens a
# project in Discover. Neither shows in a build or a unit test, so this looks.
#
#   smoke-packaged-app.sh <launcher executable>
#
# Two runs, each against a throwaway data folder (the real one is never read):
#
#   shell  the real interface, as on a first start. It has to load the scene and
#          draw a frame; "using the classic window", a module that is not
#          installed or a broken binding fails the check.
#   web    PORTAL_QML_DIR points the launcher at a small window that imports
#          every Qt module the interface imports anywhere (pages load lazily, so
#          the first run cannot see them all) and shows a page in WebEngine, the
#          way Discover shows a project's description.
#
# Everything the launcher said is printed at the end of each run.

set -u

# The runner has Qt installed and the build steps point at it (install-qt-action puts
# these in the job's environment). A package must stand on its own, so none of them
# may reach the launcher: with them it could load a module from the runner's Qt that
# the package is missing, and pass.
unset QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH QML2_IMPORT_PATH QML_IMPORT_PATH QT_ROOT_DIR Qt6_DIR \
    LD_LIBRARY_PATH DYLD_LIBRARY_PATH DYLD_FRAMEWORK_PATH \
    QTWEBENGINEPROCESS_PATH QTWEBENGINE_RESOURCES_PATH QTWEBENGINE_LOCALES_PATH

if [ $# -lt 1 ]; then
    echo "usage: $0 <launcher executable>" >&2
    exit 2
fi
exe=$1
repo=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/portal-smoke.XXXXXX")
failed=0

problem() {
    echo "::error::$*"
    failed=1
}

# A data folder as a first start leaves it, except that nothing asks the network
# for an update: the updater would open a window of its own.
make_data() {
    mkdir -p "$1"
    printf '[General]\nauto_check=false\nupdate_interval=86400\n' > "$1/portallauncher_update.cfg"
}

# Starts the launcher, waits until `$marker` shows in what it says (or it exits,
# or `$limit` seconds pass), lets it run `$linger` more seconds and ends it.
# The output is in $work/<name>.out, the launcher's own log next to it.
run() {
    local name=$1 marker=$2 limit=$3 linger=$4
    local data="$work/$name-data" out="$work/$name.out"
    make_data "$data"
    echo "::group::$name: starting $exe"
    "$exe" -d "$data" > "$out" 2>&1 &
    local pid=$! waited=0
    while [ $waited -lt "$limit" ]; do
        if ! kill -0 $pid 2> /dev/null; then
            break
        fi
        if grep -qF -- "$marker" "$out" 2> /dev/null || grep -qF -- "using the classic window" "$out" 2> /dev/null; then
            sleep "$linger"
            break
        fi
        sleep 1
        waited=$((waited + 1))
    done
    if kill -0 $pid 2> /dev/null; then
        kill -TERM $pid 2> /dev/null
        sleep 3
        kill -KILL $pid 2> /dev/null
        wait $pid 2> /dev/null
        echo "$name: ended after ${waited}s"
    else
        wait $pid
        echo "$name: the launcher exited by itself with code $? after ${waited}s"
    fi
    # Debug lines reach the log file in batches; stderr has all of them.
    cat "$out"
    echo "::endgroup::"
}

# Lines that mean part of the interface is missing or broken, from Qt's QML
# engine, its plugin loader and WebEngine.
broken_lines() {
    grep -E 'is not installed|plugin cannot be loaded|Cannot load library|Could not load the Qt platform plugin|could not be loaded|is not a type|ReferenceError|TypeError|Unable to assign|Cannot assign to non-existent|Could not find QtWebEngineProcess|QtWebEngineProcess not found|Type .* unavailable|module ".*" version .* is not installed' "$1" \
        | grep -v 'Cannot load library vulkan' || true  # looked for by WebEngine, and fine without
}

say() {
    grep -E "$2" "$1" | sed 's/^/  /' || true
}

######## shell: the real interface ########
run shell "<> Shell: first frame." 120 15
out="$work/shell.out"
echo "Shell run:"
say "$out" 'Binary path|Application root path|Updates Enabled|Build Artifact|<> Shell:'
if grep -qE 'using the classic window|The new interface (failed to load|could not draw|cannot draw)' "$out"; then
    problem "The packaged launcher fell back to the classic window."
fi
grep -qF "<> Shell: scene loaded." "$out" || problem "The new interface's scene did not load."
grep -qF "<> Shell: first frame." "$out" || problem "The new interface drew no frame."
bad=$(broken_lines "$out")
if [ -n "$bad" ]; then
    problem "The new interface reported missing parts or broken bindings:"
    echo "$bad" | sed 's/^/  /'
fi

######## web: every Qt module the interface imports, and WebEngine ########
probe="$work/probe"
mkdir -p "$probe/Portal/shell"
imports=$(grep -rhoE '^[[:space:]]*import[[:space:]]+Qt[A-Za-z0-9_.]*' "$repo/launcher/qml" --include='*.qml' |
    sed -E 's/^[[:space:]]*import[[:space:]]+//' | sort -u)
{
    echo "$imports" | sed 's/^/import /'
    # Needed by the probe itself, whether or not the interface uses them directly
    echo "import QtQuick"
    echo "import QtQuick.Window"
    echo "import QtWebEngine"
    cat << 'QML'

Window {
    width: 900
    height: 600
    visible: true
    title: "Portal package probe"

    WebEngineView {
        id: web
        anchors.fill: parent
        Component.onCompleted: loadHtml("<html><body><h1 id='probe'>portal-web-probe</h1><p>The packaged browser draws pages.</p></body></html>", "https://portal.invalid/")
        onLoadingChanged: (info) => {
            if (info.status === WebEngineView.LoadSucceededStatus)
                web.runJavaScript("document.getElementById('probe').textContent", (text) => console.warn("PORTAL_WEB_PROBE ok " + text))
            else if (info.status === WebEngineView.LoadFailedStatus)
                console.warn("PORTAL_WEB_PROBE failed " + info.errorString)
        }
        onRenderProcessTerminated: (status, code) => console.warn("PORTAL_WEB_PROBE renderer ended, status " + status + ", code " + code)
    }
}
QML
} > "$probe/Portal/shell/AppWindow.qml"
echo "::group::web: the probe window"
cat "$probe/Portal/shell/AppWindow.qml"
echo "::endgroup::"

PORTAL_QML_DIR="$probe" run web "PORTAL_WEB_PROBE" 120 3
out="$work/web.out"
echo "Web run:"
say "$out" '<> Shell:|PORTAL_WEB_PROBE'
grep -qF "<> Shell: scene loaded." "$out" || problem "A window importing every Qt module the interface uses did not load."
grep -qF "PORTAL_WEB_PROBE ok portal-web-probe" "$out" || problem "WebEngine did not show a page: project descriptions in Discover would not work."
bad=$(broken_lines "$out")
if [ -n "$bad" ]; then
    problem "The probe reported missing parts:"
    echo "$bad" | sed 's/^/  /'
fi

rm -rf "$work"
if [ $failed -ne 0 ]; then
    exit 1
fi
echo "The packaged launcher opens the new interface, has every Qt module it imports, and WebEngine shows pages."
