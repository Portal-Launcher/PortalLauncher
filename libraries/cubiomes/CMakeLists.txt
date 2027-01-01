cmake_minimum_required(VERSION 3.15)
project(cubiomes LANGUAGES C)

add_library(Launcher_cubiomes STATIC
    biomenoise.c
    biomes.c
    finders.c
    generator.c
    layers.c
    noise.c
    terrainnoise.c
    util.c
    xrms.c
    features/abandoned_camp.c
    features/end_city.c
    features/fortress.c
    features/mineshaft.c
    features/ocean_ruin.c
    features/stronghold.c
)
# Its headers have names like util.h and noise.h, so nobody gets them on their path: include <cubiomes/...> from libraries/.

# It counts the way Java does, where a number that gets too big starts over. Its warnings are upstream's.
if(MSVC)
    target_compile_options(Launcher_cubiomes PRIVATE /W0 /WX-)
else()
    target_compile_options(Launcher_cubiomes PRIVATE -w -fwrapv)
    target_link_libraries(Launcher_cubiomes PUBLIC m)
endif()
