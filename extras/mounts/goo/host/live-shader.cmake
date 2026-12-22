# Development only. Reuse the offline compiler's SDK discovery and the host's PLAN store.
add_library(live_shader SHARED "${CMAKE_CURRENT_LIST_DIR}/live-shader.cpp")
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    get_filename_component(bin "${NOGRAPHICSAPI_SLANGC}" DIRECTORY)
    find_path(NOGRAPHICSAPI_SLANG_INCLUDE slang-com-ptr.h HINTS "${bin}/../include" "${bin}/../include/slang" REQUIRED)
    find_library(NOGRAPHICSAPI_SLANG_LIBRARY NAMES slang-compiler slang HINTS "${bin}/../lib" REQUIRED)
    target_compile_definitions(live_shader PRIVATE LIVE_METAL LIVE_XCRUN="${NOGRAPHICSAPI_XCRUN}"
        LIVE_SDK="${NOGRAPHICSAPI_METAL_SDK}" LIVE_AIR="${NOGRAPHICSAPI_METAL_TARGET}")
    set_target_properties(live_shader PROPERTIES SUFFIX ".so")
endif()
target_include_directories(live_shader PRIVATE "${CMAKE_BINARY_DIR}" "${PETAFAB_ROOT}/tools" "${PETAFAB_ROOT}/include"
    "${PETAFAB_ROOT}/examples/goo_atlas" "${NOGRAPHICSAPI_SLANG_INCLUDE}" "${NOGRAPHICSAPI_SPIRV_INCLUDE}")
target_compile_definitions(live_shader PRIVATE LIVE_ATLAS="${PETAFAB_ROOT}/examples/goo_atlas"
    LIVE_API="${PETAFAB_ROOT}/include" LIVE_UTILITY="${PETAFAB_ROOT}/utility/include")
target_link_libraries(live_shader PRIVATE plan SDL3::SDL3 "${NOGRAPHICSAPI_SLANG_LIBRARY}" "${NOGRAPHICSAPI_SPIRV_LIBRARY}")
set_target_properties(live_shader PROPERTIES BUILD_RPATH_USE_ORIGIN TRUE)
