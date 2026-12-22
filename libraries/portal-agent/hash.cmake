# Writes OUT: a header with the SHA-256 of JAR, for the launcher to check the jar against. Rewritten only when the
# hash changed, so the launcher is not rebuilt for nothing.
file(SHA256 "${JAR}" portal_agent_hash)
file(WRITE "${OUT}.new"
    "// Written by libraries/portal-agent/hash.cmake: the SHA-256 of the agent this build ships.\n"
    "#pragma once\n"
    "#define PORTAL_AGENT_SHA256 \"${portal_agent_hash}\"\n")
execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${OUT}.new" "${OUT}")
file(REMOVE "${OUT}.new")
