cmake_minimum_required(VERSION 3.24)
project(Petafab LANGUAGES C CXX)
add_subdirectory("${PETAFAB_ROOT}" gpu EXCLUDE_FROM_ALL)
find_package(PkgConfig REQUIRED)
find_package(Freetype REQUIRED)
find_package(nlohmann_json REQUIRED)
pkg_check_modules(window REQUIRED IMPORTED_TARGET wayland-client wayland-cursor xkbcommon)
pkg_check_modules(typography REQUIRED IMPORTED_TARGET harfbuzz>=7 icu-uc)
pkg_get_variable(protocols wayland-protocols pkgdatadir)
find_program(scanner wayland-scanner REQUIRED)
set(xml "${protocols}/stable/xdg-shell/xdg-shell.xml")
add_custom_command(OUTPUT xdg-shell-client-protocol.h xdg-shell.c
    COMMAND "${scanner}" client-header "${xml}" xdg-shell-client-protocol.h
    COMMAND "${scanner}" private-code "${xml}" xdg-shell.c DEPENDS "${xml}" VERBATIM)

set(atlas "${PETAFAB_ROOT}/examples/goo_atlas")
foreach(stage vertex fragment)
    NoGraphicsAPI_compile_slang(${stage}.shader "${atlas}/atlas.slang" ${stage}Main ${stage}
        DEPENDS "${atlas}/atlas_shared.h" "${atlas}/slug.slang" "${atlas}/surface.slang")
endforeach()
add_executable(petafab main.cpp xdg-shell-client-protocol.h xdg-shell.c vertex.shader fragment.shader)
target_include_directories(petafab PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${atlas}")
target_compile_features(petafab PRIVATE cxx_std_20)
target_compile_options(petafab PRIVATE -Wall -Wextra)
add_library(plan SHARED IMPORTED)
set_target_properties(plan PROPERTIES IMPORTED_LOCATION "${EVALUATOR}/lib/plan.so")
target_link_libraries(petafab PRIVATE plan "${SSL_LIB}/libcrypto.so" PkgConfig::window Freetype::Freetype
    PkgConfig::typography nlohmann_json::nlohmann_json NoGraphicsAPI::NoGraphicsAPI NoGraphicsAPIUtility::allocators)
add_executable(typography-test EXCLUDE_FROM_ALL typography-test.cpp)
target_compile_features(typography-test PRIVATE cxx_std_20)
target_link_libraries(typography-test PRIVATE plan "${SSL_LIB}/libcrypto.so" PkgConfig::typography nlohmann_json::nlohmann_json)

set(type "${CMAKE_CURRENT_SOURCE_DIR}/../../petafab-type")
set(export_pin "${CMAKE_CURRENT_SOURCE_DIR}/../../goo/host/export-pin")
add_custom_command(OUTPUT breaker.h
    COMMAND ${CMAKE_COMMAND} -E env FOIL_MOUNT=petafab-type GOO_EMBED=1
            "${export_pin}" breaker.h petafab_type/line_breaks line_breaks/local --kernel
    DEPENDS "${type}/line_breaks.foil" "${type}/mount.json" "${export_pin}" VERBATIM)
add_custom_target(foil-breaker DEPENDS breaker.h)
add_dependencies(petafab foil-breaker)
add_dependencies(typography-test foil-breaker)
target_include_directories(typography-test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
