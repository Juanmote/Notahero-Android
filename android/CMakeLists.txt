cmake_minimum_required(VERSION 3.18)
project(notahero C)
file(GLOB GEN_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/../gen/funcs_*.c)
add_library(main SHARED ${GEN_SRCS}
    ../gen/table.c ../gen/imports.c ../gen/relocs.c
    ../rt/rt.c ../rt/libc_shim.c ../rt/overrides.c ../rt/input.c ../rt/filters.c ../rt/gameplay.c ../rt/zoom.c ../rt/perf.c ../rt/skins.c ../rt/android_main.c)
target_include_directories(main PRIVATE ${SDL2_INCLUDE} ${CMAKE_CURRENT_SOURCE_DIR}/../rt)
target_compile_options(main PRIVATE -O2 -fno-strict-aliasing -w -g0 -fvisibility=default)
target_link_directories(main PRIVATE ${DEPS_LIBDIR})
target_link_libraries(main SDL2 log dl m z android)
set_source_files_properties(../rt/rt.c ../rt/libc_shim.c ../rt/overrides.c ../rt/input.c ../rt/filters.c ../rt/gameplay.c ../rt/zoom.c ../rt/perf.c ../rt/skins.c ../rt/android_main.c PROPERTIES COMPILE_OPTIONS "-fno-emulated-tls")
target_link_options(main PRIVATE -Wl,--no-undefined)
