if(APPLE)
    get_filename_component(bin "${NOGRAPHICSAPI_SLANGC}" DIRECTORY)
    find_path(NOGRAPHICSAPI_SLANG_INCLUDE slang-com-ptr.h HINTS "${bin}/../include" "${bin}/../include/slang" REQUIRED)
    find_library(NOGRAPHICSAPI_SLANG_LIBRARY NAMES slang-compiler slang HINTS "${bin}/../lib" REQUIRED)
endif()
add_executable(scene-record "${CMAKE_CURRENT_LIST_DIR}/record.cpp")
target_include_directories(scene-record PRIVATE "${PETAFAB_ROOT}/tools" "${PETAFAB_ROOT}/include"
    "${NOGRAPHICSAPI_SLANG_INCLUDE}" "${NOGRAPHICSAPI_SPIRV_INCLUDE}")
target_link_libraries(scene-record PRIVATE "${NOGRAPHICSAPI_SLANG_LIBRARY}")
