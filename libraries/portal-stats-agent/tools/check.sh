#!/bin/bash
# Builds the stats agent with plain javac and jar (what CMake does in the launcher's build) and runs its checks.
#   tools/check.sh <out dir> [java to run the checks with]
# Needs a JDK 11 or newer as `javac`/`jar` on PATH (it compiles for Java 8).
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
out=$1
run=${2:-java}
rm -rf "$out" && mkdir -p "$out/main/portal-stats" "$out/game" "$out/oldgame" "$out/checks"
javac --release 8 -Xlint:all,-options -Werror -encoding UTF-8 -d "$out/main" $(find "$here/src/main/java" -name '*.java')
cp "$here/src/main/resources/portal-stats/"{names,played}.txt "$out/main/portal-stats/"
jar --create --file "$out/portal-stats-agent.jar" --manifest "$here/manifest.txt" --date 2026-01-01T00:00:00Z -C "$out/main" .
javac --release 8 -encoding UTF-8 -d "$out/game" $(find "$here/src/test/java/game" -name '*.java')
jar --create --file "$out/game.jar" -C "$out/game" .
javac --release 8 -encoding UTF-8 -d "$out/oldgame" $(find "$here/src/test/java/oldgame" -name '*.java')
jar --create --file "$out/oldgame.jar" -C "$out/oldgame" .
javac --release 8 -encoding UTF-8 -cp "$out/portal-stats-agent.jar" -d "$out/checks" $(find "$here/src/test/java/checks" -name '*.java')
ls -l "$out/portal-stats-agent.jar"
"$run" -version 2>&1 | head -1
"$run" -Dchecks.agent="$out/portal-stats-agent.jar" -Dchecks.game="$out/game.jar" -Dchecks.oldgame="$out/oldgame.jar" -Dchecks.java="$run" \
  -cp "$out/checks:$out/portal-stats-agent.jar" io.github.portal_launcher.stats.Checks
