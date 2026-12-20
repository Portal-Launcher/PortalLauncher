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

add_library(portal_update STATIC
    include/portal/update.h
    src/engine.h
    src/engine.cpp
    src/apply.cpp
    src/stage.cpp
    src/manifest.cpp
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
target_include_directories(portal_update PUBLIC include PRIVATE src)
target_compile_features(portal_update PUBLIC cxx_std_23)
target_compile_options(portal_update PRIVATE ${portal_update_warnings} ${portal_update_asan})
target_compile_definitions(portal_update PRIVATE ${portal_update_definitions})
target_link_libraries(portal_update PRIVATE ZLIB::ZLIB winhttp bcrypt version)
# no Qt here: the launcher's build turns moc, uic and rcc on for every target
set_target_properties(portal_update PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

if(BUILD_TESTING)
    add_library(portal_update_testing STATIC tests/server.h tests/server.cpp tests/fixtures.h tests/fixtures.cpp)
    target_include_directories(portal_update_testing PUBLIC tests)
    target_compile_options(portal_update_testing PRIVATE ${portal_update_warnings} ${portal_update_asan})
    target_compile_definitions(portal_update_testing PUBLIC ${portal_update_definitions})
    target_link_libraries(portal_update_testing PUBLIC portal_update PRIVATE ZLIB::ZLIB ws2_32 bcrypt)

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
            resume_landed interrupted odd_paths elevated contended held_programs journals legacy_real legacy_bad_sum locked_staged formats_last denied throwing_progress)
        add_test(NAME portal_update.${case} COMMAND portal_update_tests ${case})
        set_tests_properties(portal_update.${case} PROPERTIES TIMEOUT 180 LABELS portal-update)
    endforeach()
endif()
