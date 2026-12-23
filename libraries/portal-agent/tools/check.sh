#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
#
# Builds portal-agent.jar with plain javac and jar (what CMake does in the launcher's build) and runs its unit checks.
#   tools/check.sh <out dir> [java to run the checks with] ...
# Needs a JDK 17 or newer as `javac`, `java` and `jar` on PATH (it compiles for Java 8).
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
out=$1
shift
asm=$here/lib/asm-9.10.1.jar commons=$here/lib/asm-commons-9.10.1.jar
rm -rf "$out" && mkdir -p "$out"/{classes,tools,shaded/META-INF,bridge,game,unit}
common=(-Xlint:all,-options -XDstringConcat=inline -encoding UTF-8)
javac --release 8 "${common[@]}" -cp "$asm" -d "$out/classes" $(find "$here/src/main/java" -name '*.java' ! -name Shade.java)
javac --release 11 "${common[@]}" -cp "$asm:$commons" -d "$out/tools" $(find "$here/src/main/java" -name Shade.java)
java -cp "$out/tools:$asm:$commons" io.github.portal_launcher.agent.build.Shade "$asm" "$out/classes" "$out/shaded" "$out/bridge"
jar --create --file "$out/shaded/portal-bridge.jar" -C "$out/bridge" .
cp "$here/lib/ASM-LICENSE.txt" "$out/shaded/META-INF/"
printf '%s\n' 'Premain-Class: io.github.portal_launcher.agent.PortalAgent' 'Can-Redefine-Classes: false' \
  'Can-Retransform-Classes: false' 'Can-Set-Native-Method-Prefix: false' > "$out/manifest.txt"
jar --create --file "$out/portal-agent.jar" --manifest "$out/manifest.txt" -C "$out/shaded" .
javac --release 8 -Xlint:-options -encoding UTF-8 -d "$out/game" $(find "$here/src/test/java/game" -name '*.java')
javac --release 8 -Xlint:-options -encoding UTF-8 -cp "$out/portal-agent.jar:$asm" -d "$out/unit" $(find "$here/src/test/java/unit" "$here/src/test/java/everygame" -name '*.java')
for run in "${@:-java}"; do
  "$run" -version 2>&1 | head -1
  "$run" -Dunit.game.dir="$out/game" -cp "$out/unit:$out/portal-agent.jar:$asm" io.github.portal_launcher.agent.unit.UnitMain > "$out/unit.txt" || { grep -v '^PASS' "$out/unit.txt"; exit 1; }
  tail -1 "$out/unit.txt"
done
