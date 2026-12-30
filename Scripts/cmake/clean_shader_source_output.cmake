cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED DST OR DST STREQUAL "")
    message(FATAL_ERROR "Shader source cleanup requires DST")
endif()
get_filename_component(_directory_name "${DST}" NAME)
if(NOT _directory_name STREQUAL "hlsl")
    message(FATAL_ERROR "Shader source cleanup is restricted to an hlsl directory")
endif()
# Earlier builds staged compiled binaries beside HLSL sources. They are stale
# outputs; current compilation writes only to the dxil and spirv directories.
file(GLOB _stale_binaries "${DST}/*.dxil" "${DST}/*.spv")
if(_stale_binaries)
    file(REMOVE ${_stale_binaries})
endif()
