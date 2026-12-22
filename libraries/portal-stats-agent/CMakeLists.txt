cmake_minimum_required(VERSION 3.21)
project(portal-stats-agent Java)
find_package(Java 11 REQUIRED COMPONENTS Development)

include(UseJava)

# The Portal stats agent: a plain -javaagent jar that counts a player's statistics and advancements on servers
# (README.md says what it does). Java 8 bytecode, nothing but the JDK, no bytecode library: it changes no class.
# The launcher adds it only when the jar on disk has the SHA-256 written into PortalStatsAgentHash.h below.

set(PORTAL_STATS_PKG src/main/java/io/github/portal_launcher/stats)
set(PORTAL_STATS_SRC
    ${PORTAL_STATS_PKG}/Disk.java
    ${PORTAL_STATS_PKG}/Game.java
    ${PORTAL_STATS_PKG}/Names.java
    ${PORTAL_STATS_PKG}/Place.java
    ${PORTAL_STATS_PKG}/Record.java
    ${PORTAL_STATS_PKG}/StatsAgent.java
    ${PORTAL_STATS_PKG}/Watch.java
)

set(PORTAL_STATS_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/manifest.txt")

set(CMAKE_JAVA_COMPILE_FLAGS --release 8 -Xlint:all,-options -encoding UTF-8)
add_jar(portal_stats_agent ${PORTAL_STATS_SRC}
    RESOURCES NAMESPACE "portal-stats" src/main/resources/portal-stats/names.txt src/main/resources/portal-stats/played.txt
    MANIFEST "${PORTAL_STATS_MANIFEST}"
    OUTPUT_NAME portal-stats-agent)
get_target_property(PORTAL_STATS_JAR portal_stats_agent JAR_FILE)
set(PORTAL_STATS_AGENT_JAR "${PORTAL_STATS_JAR}" CACHE INTERNAL "the stats agent this build ships")

install(FILES "${PORTAL_STATS_JAR}" DESTINATION "${JARS_DEST_DIR}")

# What the launcher checks the jar against before it adds it to a game: the SHA-256 of exactly this build's jar.
set(PORTAL_STATS_HASH_DIR "${CMAKE_BINARY_DIR}/portal-stats-agent")
set(PORTAL_STATS_HASH "${PORTAL_STATS_HASH_DIR}/PortalStatsAgentHash.h")
add_custom_command(
    OUTPUT "${PORTAL_STATS_HASH}"
    COMMAND ${CMAKE_COMMAND} -D "JAR=${PORTAL_STATS_JAR}" -D "OUT=${PORTAL_STATS_HASH}"
            -D "PLAYED=${CMAKE_CURRENT_SOURCE_DIR}/src/main/resources/portal-stats/played.txt" -P "${CMAKE_CURRENT_SOURCE_DIR}/hash.cmake"
    DEPENDS portal_stats_agent "${PORTAL_STATS_JAR}" "${CMAKE_CURRENT_SOURCE_DIR}/hash.cmake"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/main/resources/portal-stats/played.txt"
    COMMENT "Writing the stats agent's SHA-256 and its games for the launcher"
    VERBATIM)
add_custom_target(portal-stats-agent-hash ALL DEPENDS "${PORTAL_STATS_HASH}")
set(PORTAL_STATS_AGENT_HASH_DIR "${PORTAL_STATS_HASH_DIR}" CACHE INTERNAL "where PortalStatsAgentHash.h is written")

# The checks that need no game: the table, the file, the places, the schedule, and a whole visit to a server by a
# stand-in game in a JVM of its own, with the jar attached as the agent it is.
if(BUILD_TESTING)
    enable_testing()
    # the test jars stay in this folder: only portal-stats-agent.jar goes next to the launcher's other jars
    set(CMAKE_JAVA_TARGET_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/work")
    file(MAKE_DIRECTORY "${CMAKE_JAVA_TARGET_OUTPUT_DIR}")
    set(CMAKE_JAVA_COMPILE_FLAGS --release 8 -Xlint:-options -encoding UTF-8)
    file(GLOB_RECURSE PORTAL_STATS_TEST_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/test/java/checks/*.java")
    file(GLOB_RECURSE PORTAL_STATS_GAME_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/test/java/game/*.java")
    file(GLOB_RECURSE PORTAL_STATS_OLDGAME_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/test/java/oldgame/*.java")
    add_jar(portal_stats_test_game ${PORTAL_STATS_GAME_SRC} OUTPUT_NAME portal-stats-test-game)
    add_jar(portal_stats_test_oldgame ${PORTAL_STATS_OLDGAME_SRC} OUTPUT_NAME portal-stats-test-oldgame)
    add_jar(portal_stats_test ${PORTAL_STATS_TEST_SRC} INCLUDE_JARS "${PORTAL_STATS_JAR}" OUTPUT_NAME portal-stats-test)
    add_dependencies(portal_stats_test portal_stats_agent)
    get_target_property(PORTAL_STATS_TEST_JAR portal_stats_test JAR_FILE)
    get_target_property(PORTAL_STATS_GAME_JAR portal_stats_test_game JAR_FILE)
    get_target_property(PORTAL_STATS_OLDGAME_JAR portal_stats_test_oldgame JAR_FILE)
    if(WIN32)
        set(PORTAL_STATS_SEP ";")
    else()
        set(PORTAL_STATS_SEP ":")
    endif()
    add_test(NAME PortalStatsAgent COMMAND "${Java_JAVA_EXECUTABLE}"
        "-Dchecks.agent=${PORTAL_STATS_JAR}"
        "-Dchecks.game=${PORTAL_STATS_GAME_JAR}"
        "-Dchecks.oldgame=${PORTAL_STATS_OLDGAME_JAR}"
        "-Dchecks.java=${Java_JAVA_EXECUTABLE}"
        -cp "${PORTAL_STATS_TEST_JAR}${PORTAL_STATS_SEP}${PORTAL_STATS_JAR}"
        io.github.portal_launcher.stats.Checks)
endif()
