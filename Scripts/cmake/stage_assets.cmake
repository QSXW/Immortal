cmake_minimum_required(VERSION 3.16)

if(NOT IS_DIRECTORY "${SRC}" OR NOT DEFINED DST OR DST STREQUAL "")
    message(FATAL_ERROR "Immortal asset staging requires SRC and DST")
endif()
get_filename_component(_source "${SRC}" REALPATH)
get_filename_component(_output "${DST}" ABSOLUTE)
get_filename_component(_parent "${_output}" DIRECTORY)
get_filename_component(_output_name "${_output}" NAME)
if(_source STREQUAL _output OR _parent STREQUAL _output OR NOT _output_name STREQUAL "Assets")
    message(FATAL_ERROR "Asset staging must not modify the source or filesystem root")
endif()
file(MAKE_DIRECTORY "${_output}")
file(COPY "${_source}/" DESTINATION "${_output}"
    REGEX "/Scripts(/.*)?$" EXCLUDE
    REGEX "/Shaders/hlsl/[^/]+\\.(dxil|spv)$" EXCLUDE)
# Remove leftovers too: copying no longer recreates these obsolete assets.
file(REMOVE_RECURSE "${_output}/Scripts")
set(DST "${_output}/Shaders/hlsl")
include("${CMAKE_CURRENT_LIST_DIR}/clean_shader_source_output.cmake")
