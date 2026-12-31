cmake_minimum_required(VERSION 3.15)
project(exact-deflate LANGUAGES C)

# The packing half of zlib 1.3.1, kept at that version on purpose. See README.md before touching it.
add_library(exact-deflate STATIC
    exact_deflate.c
    exact_deflate.h
    zlib/adler32.c
    zlib/deflate.c
    zlib/trees.c
    zlib/zutil.c
)
# Z_PREFIX leaves out a few names, and the other zlib is in the same program.
target_compile_definitions(exact-deflate PRIVATE Z_PREFIX Z_SOLO NO_GZIP
    z_errmsg=exact_errmsg deflate_copyright=exact_deflate_copyright _length_code=exact_length_code _dist_code=exact_dist_code)
target_include_directories(exact-deflate PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(NOT MSVC)
    target_compile_options(exact-deflate PRIVATE -w)
else()
    target_compile_options(exact-deflate PRIVATE /w)
endif()
set_target_properties(exact-deflate PROPERTIES POSITION_INDEPENDENT_CODE ON)
