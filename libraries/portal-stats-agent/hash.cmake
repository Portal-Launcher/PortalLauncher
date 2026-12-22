# Writes OUT: a header with the SHA-256 of JAR, for the launcher to check the jar against, and the games in PLAYED,
# the only ones it adds the jar to. Rewritten only when one of them changed, so the launcher is not rebuilt for nothing.
file(SHA256 "${JAR}" portal_stats_hash)
file(STRINGS "${PLAYED}" portal_stats_lines REGEX "^[a-z]+ [0-9][^ ]* ")
set(portal_stats_games "|")
foreach(line IN LISTS portal_stats_lines)
    string(REGEX REPLACE "^([a-z]+ [^ ]+) .*$" "\\1" game "${line}")
    string(APPEND portal_stats_games "${game}|")
endforeach()
file(WRITE "${OUT}.new"
    "// Written by libraries/portal-stats-agent/hash.cmake: the SHA-256 of the stats agent this build ships, and the\n"
    "// games it was played with (played.txt).\n"
    "#pragma once\n"
    "#define PORTAL_STATS_AGENT_SHA256 \"${portal_stats_hash}\"\n"
    "#define PORTAL_STATS_AGENT_PLAYED \"${portal_stats_games}\"\n")
execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${OUT}.new" "${OUT}")
file(REMOVE "${OUT}.new")
