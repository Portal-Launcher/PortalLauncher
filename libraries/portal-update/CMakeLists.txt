# The update engine: a static library with no Qt, linked by the installer and the launcher.
# It builds on its own too (CI's portal-update workflow does), with zlib from anywhere find_package finds it.
cmake_minimum_required(VERSION 3.25)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(portal_update LANGUAGES C CXX)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    include(CTest)
endif()

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "portal-update is Windows and MSVC only")
endif()

if(NOT TARGET ZLIB::ZLIB)
    find_package(ZLIB REQUIRED)
endif()

set(portal_update_warnings /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
set(portal_update_definitions WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00)

# CI builds the engine and its tests once more with AddressSanitizer (RelWithDebInfo: /RTC1 cannot go with it)
option(PORTAL_UPDATE_ASAN "Build the engine and its tests with AddressSanitizer" OFF)
set(portal_update_asan)
if(PORTAL_UPDATE_ASAN)
    set(portal_update_asan /fsanitize=address)
endif()

set(portal_update_sources
    include/portal/update.h
    src/engine.h
    src/engine.cpp
    src/apply.cpp
    src/stage.cpp
    src/manifest.cpp
    src/manifest-keys.h
    src/trust.cpp
    src/releases.h
    src/releases.cpp
    src/http.h
    src/http.cpp
    src/hash.h
    src/hash.cpp
    src/json.h
    src/json.cpp
    src/internal.h
    src/win.h
    src/win.cpp
)

# A program that has the engine in it must hold Portal's own manifest keys: ON makes a build with the tests' keys
# (src/manifest-keys.h before tools/dev/make-manifest-keys.ps1 is run) stop. Release workflows turn it on.
option(PORTAL_UPDATE_REQUIRE_REAL_KEYS "Refuse to build the engine with the tests' manifest keys" OFF)
# For a test build of a program (the installer's tests against fake releases): the engine takes the tests' own keys
# (tests/keys/), never Portal's, and any release from before signing, as the fake ones are. Never for a program that
# is published.
option(PORTAL_UPDATE_TEST_KEYS "Build the engine to take the tests' manifest keys in place of Portal's" OFF)

function(portal_update_library name)
    add_library(${name} STATIC ${portal_update_sources})
    target_include_directories(${name} PUBLIC include PRIVATE src)
    target_compile_features(${name} PUBLIC cxx_std_23)
    target_compile_options(${name} PRIVATE ${portal_update_warnings} ${portal_update_asan})
    target_compile_definitions(${name} PRIVATE ${portal_update_definitions} ${ARGN})
    if(PORTAL_UPDATE_REQUIRE_REAL_KEYS)
        target_compile_definitions(${name} PRIVATE PORTAL_UPDATE_REQUIRE_REAL_KEYS)
    endif()
    if(PORTAL_UPDATE_TEST_KEYS)
        target_compile_definitions(${name} PRIVATE PORTAL_UPDATE_TEST_KEYS)
    endif()
    target_link_libraries(${name} PRIVATE ZLIB::ZLIB winhttp bcrypt version)
    # no Qt here: the launcher's build turns moc, uic and rcc on for every target
    set_target_properties(${name} PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
endfunction()

# What programs link: its test hooks are constants
portal_update_library(portal_update)

if(BUILD_TESTING)
    # the same engine with its test hooks (the tests' keys, a crash at a given move, ...), for the tests alone
    portal_update_library(portal_update_hooked PORTAL_UPDATE_TEST_HOOKS PORTAL_UPDATE_TEST_KEYS)
    add_library(portal_update_testing STATIC tests/server.h tests/server.cpp tests/fixtures.h tests/fixtures.cpp)
    target_include_directories(portal_update_testing PUBLIC tests)
    target_compile_options(portal_update_testing PRIVATE ${portal_update_warnings} ${portal_update_asan})
    target_compile_definitions(portal_update_testing PUBLIC ${portal_update_definitions})
    target_compile_definitions(portal_update_testing PUBLIC PORTAL_UPDATE_TEST_HOOKS)
    target_link_libraries(portal_update_testing PUBLIC portal_update_hooked PRIVATE ZLIB::ZLIB ws2_32 bcrypt)

    # a stand-in for a running Portal: no dependencies, so it starts from any folder it is copied to
    add_executable(portal_update_sleeper tests/sleeper.cpp)
    target_compile_options(portal_update_sleeper PRIVATE ${portal_update_warnings})
    target_compile_definitions(portal_update_sleeper PRIVATE ${portal_update_definitions})

    add_executable(portal_update_tests tests/tests.cpp)
    target_include_directories(portal_update_tests PRIVATE src)
    target_compile_definitions(portal_update_tests PRIVATE PORTAL_UPDATE_TESTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_compile_options(portal_update_tests PRIVATE ${portal_update_warnings} ${portal_update_asan})
    target_link_libraries(portal_update_tests PRIVATE portal_update_testing shell32)
    add_dependencies(portal_update_tests portal_update_sleeper)
    if(PORTAL_UPDATE_ASAN)
        target_link_options(portal_update_tests PRIVATE /INCREMENTAL:NO)
        # the sanitizer's runtime beside the tests, so they start outside a developer prompt
        get_filename_component(portal_update_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        add_custom_command(TARGET portal_update_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${portal_update_cl_dir}/clang_rt.asan_dynamic-x86_64.dll"
                $<TARGET_FILE_DIR:portal_update_tests>)
    endif()

    add_executable(portal_update_bench tests/bench.cpp)
    target_include_directories(portal_update_bench PRIVATE src)
    target_compile_options(portal_update_bench PRIVATE ${portal_update_warnings})
    target_link_libraries(portal_update_bench PRIVATE portal_update_testing)

    set_target_properties(portal_update_testing portal_update_sleeper portal_update_tests portal_update_bench
        PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    # one test per case, each in a process of its own
    foreach(case IN ITEMS
            fresh_install nothing_to_do patch downgrade repair resume corrupt ranges_refused expired dropped hostile
            manifest_tampered disk_full locked running crash_recovery file_to_folder links legacy zip_variants releases_fallback adopt
            uninstall busy_and_discard path_rules damaged_staging killed rollback_failed cancel hostile_offsets fuzz trust empty_only
            resume_landed interrupted odd_paths elevated contended held_programs journals legacy_real legacy_bad_sum locked_staged formats_last denied throwing_progress
            signatures unsigned_releases no_ranges_plan settle killed_undo wrong_content_range revocation_soft long_outage
            plan_keeps_settings)
        add_test(NAME portal_update.${case} COMMAND portal_update_tests ${case})
        set_tests_properties(portal_update.${case} PROPERTIES TIMEOUT 180 LABELS portal-update)
    endforeach()
endif()
