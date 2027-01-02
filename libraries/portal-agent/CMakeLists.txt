cmake_minimum_required(VERSION 3.15)
project(portal-agent Java)
find_package(Java 11 REQUIRED COMPONENTS Development)

include(UseJava)

# The Portal Launcher agent: a plain -javaagent jar (launch timeline, frame meter, the gate that holds
# a pre-started game at the window). It needs nothing at run time. ASM is copied into the jar under a
# different package name by the Shade tool below, so it never collides with the ASM a mod loader ships.
# Every step is Java or CMake, nothing here is specific to one platform.

set(PORTAL_AGENT_ASM_VERSION 9.10.1)
set(PORTAL_AGENT_ASM "${CMAKE_CURRENT_SOURCE_DIR}/lib/asm-${PORTAL_AGENT_ASM_VERSION}.jar")
set(PORTAL_AGENT_ASM_COMMONS "${CMAKE_CURRENT_SOURCE_DIR}/lib/asm-commons-${PORTAL_AGENT_ASM_VERSION}.jar")

# the jars in lib/ are the ones Maven Central publishes, checked against its .sha1 on every configure
foreach(portal_asm_jar IN ITEMS "${PORTAL_AGENT_ASM}" "${PORTAL_AGENT_ASM_COMMONS}")
    file(SHA1 "${portal_asm_jar}" portal_asm_actual)
    file(STRINGS "${portal_asm_jar}.sha1" portal_asm_expected LIMIT_COUNT 1)
    string(REGEX MATCH "^[0-9a-fA-F]+" portal_asm_expected "${portal_asm_expected}")
    string(TOLOWER "${portal_asm_expected}" portal_asm_expected)
    if(NOT portal_asm_actual STREQUAL portal_asm_expected)
        message(FATAL_ERROR "${portal_asm_jar} does not match its .sha1 (${portal_asm_actual})")
    endif()
endforeach()

set(PORTAL_AGENT_PKG src/main/java/io/github/portal_launcher/agent)
set(PORTAL_AGENT_SRC
    ${PORTAL_AGENT_PKG}/Box.java
    ${PORTAL_AGENT_PKG}/BoxTransformer.java
    ${PORTAL_AGENT_PKG}/BridgeInstaller.java
    ${PORTAL_AGENT_PKG}/Console.java
    ${PORTAL_AGENT_PKG}/FrameMeter.java
    ${PORTAL_AGENT_PKG}/Gate.java
    ${PORTAL_AGENT_PKG}/Options.java
    ${PORTAL_AGENT_PKG}/PortalAgent.java
    ${PORTAL_AGENT_PKG}/Players.java
    ${PORTAL_AGENT_PKG}/SessionCover.java
    ${PORTAL_AGENT_PKG}/Timeline.java
    ${PORTAL_AGENT_PKG}/Transformer.java
    ${PORTAL_AGENT_PKG}/Way.java
    ${PORTAL_AGENT_PKG}/World.java
    ${PORTAL_AGENT_PKG}/bridge/Bridge.java
)

# the intermediate jars stay in this folder, only portal-agent.jar goes next to the launcher's other jars
set(PORTAL_AGENT_JARS_DIR "${CMAKE_JAVA_TARGET_OUTPUT_DIR}")
set(PORTAL_AGENT_WORK "${CMAKE_CURRENT_BINARY_DIR}/work")
set(CMAKE_JAVA_TARGET_OUTPUT_DIR "${PORTAL_AGENT_WORK}")
file(MAKE_DIRECTORY "${PORTAL_AGENT_WORK}")

# Java 8 class files, so the agent runs on every Java a Minecraft version can ask for
set(CMAKE_JAVA_COMPILE_FLAGS --release 8 -Xlint:all,-options -XDstringConcat=inline -encoding UTF-8)
add_jar(portal_agent_classes ${PORTAL_AGENT_SRC}
    INCLUDE_JARS "${PORTAL_AGENT_ASM}"
    OUTPUT_NAME portal-agent-classes)

# the build tool that relocates ASM
set(CMAKE_JAVA_COMPILE_FLAGS --release 11 -Xlint:all,-options -encoding UTF-8)
add_jar(portal_agent_shade ${PORTAL_AGENT_PKG}/build/Shade.java
    INCLUDE_JARS "${PORTAL_AGENT_ASM}" "${PORTAL_AGENT_ASM_COMMONS}"
    OUTPUT_NAME portal-agent-shade)

if(WIN32)
    set(PORTAL_AGENT_PATH_SEP ";")
else()
    set(PORTAL_AGENT_PATH_SEP ":")
endif()

# jar --date makes the jar reproducible, it exists from JDK 17 on
set(PORTAL_AGENT_JAR_DATE)
if(Java_VERSION_MAJOR GREATER_EQUAL 17)
    set(PORTAL_AGENT_JAR_DATE --date 2024-01-01T00:00:00Z)
endif()

set(PORTAL_AGENT_MANIFEST "${PORTAL_AGENT_WORK}/manifest.txt")
file(WRITE "${PORTAL_AGENT_MANIFEST}"
    "Premain-Class: io.github.portal_launcher.agent.PortalAgent\n"
    "Can-Redefine-Classes: false\n"
    "Can-Retransform-Classes: true\n"
    "Can-Set-Native-Method-Prefix: false\n"
    "Implementation-Title: Portal Launcher agent\n"
    "Implementation-Version: 1.0.0\n")

set(PORTAL_AGENT_SHADED "${PORTAL_AGENT_WORK}/shaded")
set(PORTAL_AGENT_BRIDGE "${PORTAL_AGENT_WORK}/bridge-classes")
set(PORTAL_AGENT_JAR "${PORTAL_AGENT_JARS_DIR}/portal-agent.jar")

add_custom_command(
    OUTPUT "${PORTAL_AGENT_JAR}"
    COMMAND ${CMAKE_COMMAND} -E remove_directory "${PORTAL_AGENT_SHADED}"
    COMMAND ${CMAKE_COMMAND} -E remove_directory "${PORTAL_AGENT_BRIDGE}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${PORTAL_AGENT_SHADED}/META-INF" "${PORTAL_AGENT_BRIDGE}" "${PORTAL_AGENT_JARS_DIR}"
    COMMAND "${Java_JAVA_EXECUTABLE}"
        -cp "${PORTAL_AGENT_WORK}/portal-agent-shade.jar${PORTAL_AGENT_PATH_SEP}${PORTAL_AGENT_ASM}${PORTAL_AGENT_PATH_SEP}${PORTAL_AGENT_ASM_COMMONS}"
        io.github.portal_launcher.agent.build.Shade
        "${PORTAL_AGENT_ASM}" "${PORTAL_AGENT_WORK}/portal-agent-classes.jar" "${PORTAL_AGENT_SHADED}" "${PORTAL_AGENT_BRIDGE}"
    COMMAND "${Java_JAR_EXECUTABLE}" --create --file "${PORTAL_AGENT_SHADED}/portal-bridge.jar" ${PORTAL_AGENT_JAR_DATE}
        -C "${PORTAL_AGENT_BRIDGE}" .
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/lib/ASM-LICENSE.txt" "${PORTAL_AGENT_SHADED}/META-INF/ASM-LICENSE.txt"
    COMMAND "${Java_JAR_EXECUTABLE}" --create --file "${PORTAL_AGENT_JAR}" --manifest "${PORTAL_AGENT_MANIFEST}" ${PORTAL_AGENT_JAR_DATE}
        -C "${PORTAL_AGENT_SHADED}" .
    DEPENDS portal_agent_classes portal_agent_shade
        "${PORTAL_AGENT_WORK}/portal-agent-classes.jar" "${PORTAL_AGENT_WORK}/portal-agent-shade.jar"
        "${PORTAL_AGENT_MANIFEST}" "${CMAKE_CURRENT_SOURCE_DIR}/lib/ASM-LICENSE.txt"
    COMMENT "Packing portal-agent.jar"
    VERBATIM)

add_custom_target(portal-agent ALL DEPENDS "${PORTAL_AGENT_JAR}")

install(FILES "${PORTAL_AGENT_JAR}" DESTINATION "${JARS_DEST_DIR}")

# What the launcher checks the jar against before it adds it to a game: the SHA-256 of exactly this build's jar.
set(PORTAL_AGENT_HASH "${CMAKE_BINARY_DIR}/portal-agent/PortalAgentHash.h")
add_custom_command(
    OUTPUT "${PORTAL_AGENT_HASH}"
    COMMAND ${CMAKE_COMMAND} -D "JAR=${PORTAL_AGENT_JAR}" -D "OUT=${PORTAL_AGENT_HASH}" -P "${CMAKE_CURRENT_SOURCE_DIR}/hash.cmake"
    DEPENDS portal-agent "${PORTAL_AGENT_JAR}" "${CMAKE_CURRENT_SOURCE_DIR}/hash.cmake"
    COMMENT "Writing the agent's SHA-256 for the launcher"
    VERBATIM)
add_custom_target(portal-agent-hash ALL DEPENDS "${PORTAL_AGENT_HASH}")
set(PORTAL_AGENT_HASH_DIR "${CMAKE_BINARY_DIR}/portal-agent" CACHE INTERNAL "where PortalAgentHash.h is written")
set(PORTAL_AGENT_SHIPPED_JAR "${PORTAL_AGENT_JAR}" CACHE INTERNAL "the agent this build ships")

# The checks that need no launcher and no game: option parsing, the class changes run through the JVM's
# verifier, and a whole visit to a world over a local socket. test.cmd runs more, on several Java versions.
if(BUILD_TESTING)
    enable_testing()
    file(GLOB_RECURSE PORTAL_AGENT_GAME_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/test/java/game/*.java")
    file(GLOB_RECURSE PORTAL_AGENT_UNIT_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/test/java/unit/*.java")
    set(CMAKE_JAVA_COMPILE_FLAGS --release 8 -Xlint:-options -encoding UTF-8)
    add_jar(portal_agent_test_game ${PORTAL_AGENT_GAME_SRC} OUTPUT_NAME portal-agent-test-game)
    add_jar(portal_agent_test_unit ${PORTAL_AGENT_UNIT_SRC}
        INCLUDE_JARS "${PORTAL_AGENT_JAR}" "${PORTAL_AGENT_ASM}"
        OUTPUT_NAME portal-agent-test-unit)
    add_dependencies(portal_agent_test_unit portal-agent)
    get_target_property(PORTAL_AGENT_GAME_CLASSES portal_agent_test_game CLASSDIR)
    add_test(NAME PortalAgent COMMAND "${Java_JAVA_EXECUTABLE}"
        "-Dunit.game.dir=${PORTAL_AGENT_GAME_CLASSES}"
        -cp "${PORTAL_AGENT_WORK}/portal-agent-test-unit.jar${PORTAL_AGENT_PATH_SEP}${PORTAL_AGENT_JAR}${PORTAL_AGENT_PATH_SEP}${PORTAL_AGENT_ASM}"
        io.github.portal_launcher.agent.unit.UnitMain)
endif()
