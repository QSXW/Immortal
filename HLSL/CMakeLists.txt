cmake_minimum_required(VERSION 3.10)
project(ImmortalHLSL)

set(HLSL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/")

set(COMPUTE_HLSL_FILES
    color_space_nv122rgba.hlsl
    color_space_y2102rgba.hlsl
    color_space_yuvp2rgba.hlsl
    generatemipmaps_cube.hlsl
    generatemipmaps.hlsl
    ui_present_scale.hlsl
)

set(COMPUTE_HLSL_VARIANTS
    "${HLSL_DIR}/color_space_nv122rgba.hlsl|main|color_space_nv122rgba_rgba8|OUTPUT_RGBA8"
    "${HLSL_DIR}/color_space_nv122rgba.hlsl|main|color_space_nv122rgba_rgba16|OUTPUT_RGBA16"
    "${HLSL_DIR}/color_space_y2102rgba.hlsl|main|color_space_y2102rgba_rgba8|OUTPUT_RGBA8"
    "${HLSL_DIR}/color_space_y2102rgba.hlsl|main|color_space_y2102rgba_rgba16|OUTPUT_RGBA16"
    "${HLSL_DIR}/color_space_yuvp2rgba.hlsl|main|color_space_yuvp2rgba_rgba8|OUTPUT_RGBA8"
    "${HLSL_DIR}/color_space_yuvp2rgba.hlsl|main|color_space_yuvp2rgba_rgba16|OUTPUT_RGBA16"
    "${HLSL_DIR}/GaussianBlur.hlsl|Blur|GaussianBlur"
    "${HLSL_DIR}/lut.hlsl|InterpolateNearest|lut_nearest"
    "${HLSL_DIR}/lut.hlsl|InterpolateTrilinear|lut_trilinear"
    "${HLSL_DIR}/lut.hlsl|InterpolateTetrahedral|lut_tetrahedral"
    "${HLSL_DIR}/lut.hlsl|InterpolateTricubic|lut_tricubic"
)
set(COMPUTE_HLSL_VARIANT_SOURCE_FILES
    "${HLSL_DIR}/GaussianBlur.hlsl"
    "${HLSL_DIR}/lut.hlsl"
)

set(GRAPHICS_HLSL_FILES
    Render2D.hlsl
)

# The meshlet/frame-graph shader package is owned by ImmortalEditor.
set(GRAPHICS_MESH_SPEC)

set(GRAPHICS_MESH_HLSL_FILES "")
set(GRAPHICS_MESH_SOURCE_GROUP_FILES "")
foreach(_spec ${GRAPHICS_MESH_SPEC})
    if(_spec MATCHES "^([^|]+)\\|(.+)$")
        set(_mesh_file "${CMAKE_MATCH_1}")
        list(APPEND GRAPHICS_MESH_HLSL_FILES "${HLSL_DIR}/${_mesh_file}|${CMAKE_MATCH_2}")
        list(APPEND GRAPHICS_MESH_SOURCE_GROUP_FILES "${HLSL_DIR}/${_mesh_file}")
    else()
        list(APPEND GRAPHICS_MESH_HLSL_FILES "${HLSL_DIR}/${_spec}")
        list(APPEND GRAPHICS_MESH_SOURCE_GROUP_FILES "${HLSL_DIR}/${_spec}")
    endif()
endforeach()
list(REMOVE_DUPLICATES GRAPHICS_MESH_SOURCE_GROUP_FILES)

list(TRANSFORM COMPUTE_HLSL_FILES PREPEND "${HLSL_DIR}/")
list(TRANSFORM GRAPHICS_HLSL_FILES PREPEND "${HLSL_DIR}/")

source_group("\\" FILES
    ${COMPUTE_HLSL_FILES}
    ${COMPUTE_HLSL_VARIANT_SOURCE_FILES}
    ${GRAPHICS_HLSL_FILES}
    ${GRAPHICS_MESH_SOURCE_GROUP_FILES}
)

# Match copy target: multi-config uses $<CONFIG>; single-config uses CMAKE_BUILD_TYPE (Ninja has empty $<CONFIG>).
if(CMAKE_CONFIGURATION_TYPES)
    set(SHADER_OUTPUT_DIR "${CMAKE_BINARY_DIR}/$<CONFIG>/Assets/Shaders/dxil")
    set(HLSL_OUTPUT_DIR "${CMAKE_BINARY_DIR}/$<CONFIG>/Assets/Shaders/hlsl")
else()
    set(_shader_bt "${CMAKE_BUILD_TYPE}")
    if(NOT _shader_bt)
        set(_shader_bt "Debug")
    endif()
    set(SHADER_OUTPUT_DIR "${CMAKE_BINARY_DIR}/${_shader_bt}/Assets/Shaders/dxil")
    set(HLSL_OUTPUT_DIR "${CMAKE_BINARY_DIR}/${_shader_bt}/Assets/Shaders/hlsl")
endif()

add_shader_library(${PROJECT_NAME}
    HLSL_DIR "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_DIR "${SHADER_OUTPUT_DIR}"
    HLSL_OUTPUT_DIR "${HLSL_OUTPUT_DIR}"
    COMPUTE "${COMPUTE_HLSL_FILES}" "${COMPUTE_HLSL_VARIANTS}"
    GRAPHICS "${GRAPHICS_HLSL_FILES}"
    GRAPHICS_MESH "${GRAPHICS_MESH_HLSL_FILES}"
    RUNTIME_HLSL "flip.hlsl"
)
