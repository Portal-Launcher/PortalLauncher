# See https://github.com/microsoft/vcpkg/discussions/19454
# NOTE: Try to keep in sync with default arm64-osx definition
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)

set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES "arm64;x86_64")

# OpenSSL picks one target (darwin64-x86_64 here) and its assembly is written for that
# architecture only, so compiling both slices at once fails on the arm64 one. Without the
# assembly the portable C code builds for both. Portal uses it for player signatures and
# PeerLink's encrypted channel (libdatachannel), neither of which comes near what plain C
# AES and SHA can do. The port hands bare options on to Configure.
if(PORT STREQUAL "openssl")
    set(VCPKG_CONFIGURE_MAKE_OPTIONS no-asm)
endif()
