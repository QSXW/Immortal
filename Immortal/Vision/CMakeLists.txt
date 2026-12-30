cmake_minimum_required(VERSION 3.16)

set (CMAKE_VERBOSE_MAKEFILE ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project("ImmortalVision")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED True)

set(VISION_CORE_FILES
    Codec.h
    CodedFrame.cpp
    CodedFrame.h
    MediaFormat.h
    Image.cpp
    Image.h
    Picture.cpp
    Picture.h
    Types.h
    VisionPrecompiledHeader.h)
list(TRANSFORM VISION_CORE_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")

set(VISION_AUDIO_FILES
    WAV.cpp
    WAV.h)
list(TRANSFORM VISION_AUDIO_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/Audio/")

set(COMMON_FILES
    Animator.h
    BitStream.h
    ByteStream.h
    BitTracker.h
    Checksum.cpp
    Checksum.h
    Error.h
    NetworkAbstractionLayer.h
    SamplingFactor.h)
list(TRANSFORM COMMON_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/Common/")

set(MEDIA_FORMAT_FILES
    FFFormat.cpp
    FFFormat.h
    ImageFormat.cpp
    ImageFormat.h
    IVFFormat.cpp
    IVFFormat.h)
list(TRANSFORM MEDIA_FORMAT_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/MediaFormat/")

set(VISION_INTERFACE_FILES
    MFXCodec.cpp
    MFXCodec.h)
list(TRANSFORM VISION_INTERFACE_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/Interface/")

set(LOOKUP_TABLE_FILE
    LookupTable.cpp
    LookupTable.h)
list(TRANSFORM LOOKUP_TABLE_FILE PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/LookupTable/")

set(IMAGE_CODEC_FILES
    BMP.cpp
    BMP.h
    Exif.cpp
    Exif.h
    FFVideoImageCodec.cpp
    FFVideoImageCodec.h
    GprCodec.cpp
    GprCodec.h
    Helper.h
    ICC.cpp
    ICC.h
    ImageCodec.h
    JPEG.cpp
    JPEG.h
    Jxl.cpp
    Jxl.h
    STBCodec.cpp
    STBCodec.h
    MFXJpegCodec.cpp
    MFXJpegCodec.h
    NVJpegCodec.cpp
    NVJpegCodec.h
    PPM.cpp
    PPM.h
    Raw.cpp
    Raw.h
    RawSpeed.h
    ShellItemImage.cpp
    ShellItemImage.h
    TIFF.cpp
    TIFF.h
    OpenCVCodec.cpp
    OpenCVCodec.h
    PNG.cpp
    PNG.h
    PngReader.cpp
    PngReader.h
    TurboJpegCodec.cpp
    TurboJpegCodec.h
    Webp.cpp
    Webp.h)
list(TRANSFORM IMAGE_CODEC_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/Image/")

set(VIDEO_CODEC_FILES
    DAV1DCodec.cpp
    DAV1DCodec.h
    DolbyVision.cpp
    DolbyVision.h
    FFCodec.cpp
    FFCodec.h
    FFHardwareContext.cpp
    FFHardwareContext.h
    FFHardwareContextInternal.h
    FFD3D12Interop.cpp
    FFCudaInterop.cpp
    FFQsvInterop.cpp
    HEVC.cpp
    HEVC.h
    Video.h)
list(TRANSFORM VIDEO_CODEC_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/Video/")

set(D3D12_VIDEO_FILES
    HEVCCodec.cpp
    HEVCCodec.h)
list(TRANSFORM D3D12_VIDEO_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/Video/D3D12/")

set(VULKAN_VIDEO_FILES
    HEVC.cpp
    HEVC.h)
list(TRANSFORM VULKAN_VIDEO_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/Video/Vulkan/")

set(PROCESSING_FILES
    ParallelScale.h
    ColorSpace.cpp
    ColorSpace.h
    Scale.cpp
    Scale.h)
list(TRANSFORM PROCESSING_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/Processing/")

set(EXTERNAL_FILES
    External.cpp
    stb_image.h)
list(TRANSFORM EXTERNAL_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/External/")

source_group("\\"                FILES ${VISION_CORE_FILES}     )
source_group("\\Audio\\"         FILES ${VISION_AUDIO_FILES}    )
source_group("\\Common\\"        FILES ${COMMON_FILES}          )
source_group("\\MediaFormat\\"   FILES ${MEDIA_FORMAT_FILES}    )
source_group("\\Interface\\"     FILES ${VISION_INTERFACE_FILES})
source_group("\\LookupTable\\"   FILES ${LOOKUP_TABLE_FILE}     )
source_group("\\Image\\"         FILES ${IMAGE_CODEC_FILES}     )
source_group("\\Video\\"         FILES ${VIDEO_CODEC_FILES}     )
source_group("\\Video\\D3D12\\"  FILES ${D3D12_VIDEO_FILES}     )
source_group("\\Video\\Vulkan\\" FILES ${VULKAN_VIDEO_FILES}    )
source_group("\\External\\"      FILES ${EXTERNAL_FILES}        )
source_group("\\Processing\\"    FILES ${PROCESSING_FILES}      )

set(VISION_FILES
    ${VISION_CORE_FILES}
    ${VISION_AUDIO_FILES}
    ${COMMON_FILES}
    ${MEDIA_FORMAT_FILES}
    ${EXTERNAL_FILES}
    ${VISION_INTERFACE_FILES}
    ${LOOKUP_TABLE_FILE}
    ${IMAGE_CODEC_FILES}
    ${VIDEO_CODEC_FILES}
    ${VULKAN_VIDEO_FILES}
    ${PROCESSING_FILES}
    $<$<C_COMPILER_ID:MSVC>:${D3D12_VIDEO_FILES}>)

add_library(${PROJECT_NAME} STATIC ${VISION_FILES})

if(TARGET ZLIB::ZLIB)
    set(SPNG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../3rdparty/libspng")
    add_library(ImmortalPng STATIC "${SPNG_DIR}/spng.c")
    set_target_properties(ImmortalPng PROPERTIES UNITY_BUILD OFF
        DISABLE_PRECOMPILE_HEADERS ON POSITION_INDEPENDENT_CODE ON)
    target_compile_definitions(ImmortalPng PRIVATE SPNG_STATIC _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(ImmortalPng PRIVATE ZLIB::ZLIB)
    set_source_files_properties(Image/PngReader.cpp PROPERTIES
        INCLUDE_DIRECTORIES "${SPNG_DIR}" COMPILE_DEFINITIONS "IMMORTAL_USE_SPNG=1;SPNG_STATIC")
    find_package(unofficial-isal CONFIG QUIET)
    if(TARGET unofficial::isal::isal)
        target_sources(ImmortalPng PRIVATE Image/PngBlocks.cpp Image/PngBlocks.h)
        target_include_directories(ImmortalPng PRIVATE "${SPNG_DIR}")
        target_compile_definitions(ImmortalPng PRIVATE SPNG_MONTAGE_BLOCKS)
        target_link_libraries(ImmortalPng PRIVATE unofficial::isal::isal)
        set_property(SOURCE Image/PngReader.cpp APPEND PROPERTY COMPILE_DEFINITIONS SPNG_MONTAGE_BLOCKS)
    endif()
    target_link_libraries(${PROJECT_NAME} PRIVATE ImmortalPng)
endif()

add_library(ImmortalScaleSIMD STATIC Processing/ScaleSimd.cpp Processing/ScaleSimd.h)
set_target_properties(ImmortalScaleSIMD PROPERTIES UNITY_BUILD OFF
    INTERPROCEDURAL_OPTIMIZATION OFF DISABLE_PRECOMPILE_HEADERS ON POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(ImmortalScaleSIMD PRIVATE /GL-)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ImmortalScaleSIMD PRIVATE -fno-lto)
endif()
if(TARGET FFmpeg AND ((MSVC AND MSVC_CXX_ARCHITECTURE_ID STREQUAL "x64") OR
    (NOT MSVC AND NOT APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$"
        AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")))
    target_sources(ImmortalScaleSIMD PRIVATE Processing/ScaleSimdSSSE3.cpp Processing/ScaleSimdAVX2.cpp)
    target_link_libraries(ImmortalScaleSIMD PRIVATE FFmpeg)
    target_compile_definitions(ImmortalScaleSIMD PRIVATE IMMORTAL_SCALE_X86=1)
    if(MSVC)
        set_source_files_properties(Processing/ScaleSimdAVX2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    else()
        set_source_files_properties(Processing/ScaleSimdSSSE3.cpp PROPERTIES COMPILE_OPTIONS "-mssse3")
        set_source_files_properties(Processing/ScaleSimdAVX2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2")
    endif()
endif()
target_link_libraries(${PROJECT_NAME} PRIVATE ImmortalScaleSIMD)
target_link_libraries(${PROJECT_NAME} PRIVATE
    PUBLIC
        ImmortalConfig
        slapi
        ImmortalShared
        ImmortalGraphics
    PRIVATE
        ExternalVision)

# FFCodec.h includes the public FFHardwareContext interface.  FFmpeg's
# headers therefore have to be visible to targets that consume ImmortalVision,
# not only to the Vision library's own sources.
if (TARGET FFmpeg)
    target_link_libraries(${PROJECT_NAME} PUBLIC FFmpeg)
endif()

if (TARGET NVCodecHeaders)
    target_link_libraries(${PROJECT_NAME} PRIVATE NVCodecHeaders)
endif()

# libdovi is optional because FFmpeg already exposes the stateful parsed RPU
# metadata used by DolbyVisionPipeline. When a standalone libdovi installation
# is supplied, use its raw UNSPEC-62 parser for header-level fallback data. If
# the symbols are carried by FFmpeg's static link interface instead, probe that
# target directly. The v3 C API had a breaking mapping refactor, so merely
# finding a header is insufficient: probe the exact API before compiling
# against its fields.
option(MONTAGE_ENABLE_LIBDOVI "Enable direct libdovi RPU parsing" ON)
set(MONTAGE_LIBDOVI_ROOT "" CACHE PATH "Root directory of a libdovi installation")
if (MONTAGE_ENABLE_LIBDOVI)
    find_path(MONTAGE_LIBDOVI_INCLUDE_DIR
        NAMES libdovi/rpu_parser.h
        HINTS "${MONTAGE_LIBDOVI_ROOT}/include")
    find_library(MONTAGE_LIBDOVI_LIBRARY
        NAMES dovi libdovi
        HINTS "${MONTAGE_LIBDOVI_ROOT}/lib")
    set(_montage_libdovi_link_libraries "")
    if (MONTAGE_LIBDOVI_LIBRARY)
        list(APPEND _montage_libdovi_link_libraries "${MONTAGE_LIBDOVI_LIBRARY}")
    elseif (TARGET FFmpeg)
        # Some FFmpeg builds statically fold libplacebo/libdovi into the
        # FFmpeg target and do not install a separate dovi library.
        list(APPEND _montage_libdovi_link_libraries FFmpeg)
    endif()

    if (MONTAGE_LIBDOVI_INCLUDE_DIR AND _montage_libdovi_link_libraries)
        include(CheckCXXSourceCompiles)
        set(_montage_saved_required_includes "${CMAKE_REQUIRED_INCLUDES}")
        set(_montage_saved_required_libraries "${CMAKE_REQUIRED_LIBRARIES}")
        set(CMAKE_REQUIRED_INCLUDES "${MONTAGE_LIBDOVI_INCLUDE_DIR};${CMAKE_REQUIRED_INCLUDES}")
        set(CMAKE_REQUIRED_LIBRARIES "${_montage_libdovi_link_libraries};${CMAKE_REQUIRED_LIBRARIES}")
        unset(MONTAGE_LIBDOVI_API_V3_SUPPORTED)
        unset(MONTAGE_LIBDOVI_API_V3_SUPPORTED CACHE)
        check_cxx_source_compiles("\
#include <libdovi/rpu_parser.h>
int main(int argc, char **)
{
    constexpr auto header_size = sizeof(((DoviRpuDataHeader *) 0)->guessed_profile) +
        sizeof(((DoviRpuDataHeader *) 0)->coefficient_data_type) +
        sizeof(((DoviRpuDataHeader *) 0)->el_type) +
        sizeof(((DoviRpuDataHeader *) 0)->bl_bit_depth_minus8) +
        sizeof(((DoviRpuDataHeader *) 0)->el_bit_depth_minus8) +
        sizeof(((DoviRpuDataHeader *) 0)->vdr_bit_depth_minus8) +
        sizeof(((DoviRpuDataHeader *) 0)->coefficient_log2_denom) +
        sizeof(((DoviRpuDataHeader *) 0)->disable_residual_flag) +
        sizeof(((DoviRpuDataHeader *) 0)->use_prev_vdr_rpu_flag) +
        sizeof(((DoviRpuDataHeader *) 0)->vdr_dm_metadata_present_flag);
    constexpr auto mapping_size = sizeof(((DoviRpuDataMapping *) 0)->curves[0].num_pivots_minus2) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].pivots.len) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].mapping_idc) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].polynomial) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].polynomial->poly_order_minus1.data) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].polynomial->linear_interp_flag.data) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].polynomial->poly_coef.list) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].polynomial->poly_coef_int.list) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].mmr->mmr_order_minus1.data) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].mmr->mmr_constant.data) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].mmr->mmr_constant_int.data) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].mmr->mmr_coef.list) +
        sizeof(((DoviRpuDataMapping *) 0)->curves[0].mmr->mmr_coef_int.list) +
        sizeof(((DoviRpuDataMapping *) 0)->nlq_method_idc) +
        sizeof(((DoviRpuDataMapping *) 0)->nlq) +
        sizeof(((DoviRpuDataMapping *) 0)->nlq->nlq_offset[0]) +
        sizeof(((DoviRpuDataMapping *) 0)->nlq->vdr_in_max_int[0]) +
        sizeof(((DoviRpuDataMapping *) 0)->nlq->vdr_in_max[0]) +
        sizeof(((DoviRpuDataMapping *) 0)->nlq->linear_deadzone_slope_int[0]) +
        sizeof(((DoviRpuDataMapping *) 0)->nlq->linear_deadzone_slope[0]) +
        sizeof(((DoviRpuDataMapping *) 0)->nlq->linear_deadzone_threshold_int[0]) +
        sizeof(((DoviRpuDataMapping *) 0)->nlq->linear_deadzone_threshold[0]);
    constexpr auto dm_size = sizeof(((DoviVdrDmData *) 0)->compressed) +
        sizeof(((DoviVdrDmData *) 0)->scene_refresh_flag) +
        sizeof(((DoviVdrDmData *) 0)->ycc_to_rgb_coef0) +
        sizeof(((DoviVdrDmData *) 0)->ycc_to_rgb_coef8) +
        sizeof(((DoviVdrDmData *) 0)->ycc_to_rgb_offset0) +
        sizeof(((DoviVdrDmData *) 0)->ycc_to_rgb_offset2) +
        sizeof(((DoviVdrDmData *) 0)->rgb_to_lms_coef0) +
        sizeof(((DoviVdrDmData *) 0)->rgb_to_lms_coef8) +
        sizeof(((DoviVdrDmData *) 0)->source_min_pq) +
        sizeof(((DoviVdrDmData *) 0)->source_max_pq) +
        sizeof(((DoviVdrDmData *) 0)->dm_data.level6->max_display_mastering_luminance) +
        sizeof(((DoviVdrDmData *) 0)->dm_data.level6->min_display_mastering_luminance) +
        sizeof(((DoviVdrDmData *) 0)->dm_data.level6->max_content_light_level) +
        sizeof(((DoviVdrDmData *) 0)->dm_data.level6->max_frame_average_light_level);
    volatile int link_probe = argc;
    if (link_probe < 0) {
        DoviRpuOpaque *rpu = dovi_parse_unspec62_nalu(nullptr, 0);
        const char *error = dovi_rpu_get_error(rpu);
        const DoviRpuDataHeader *header = dovi_rpu_get_header(rpu);
        const DoviRpuDataMapping *mapping = dovi_rpu_get_data_mapping(rpu);
        const DoviVdrDmData *dm = dovi_rpu_get_vdr_dm_data(rpu);
        dovi_rpu_free_header(header);
        dovi_rpu_free_data_mapping(mapping);
        dovi_rpu_free_vdr_dm_data(dm);
        dovi_rpu_free(rpu);
        return error ? 1 : 0;
    }
    return header_size && mapping_size && dm_size ? 0 : 1;
}
" MONTAGE_LIBDOVI_API_V3_SUPPORTED)
        set(CMAKE_REQUIRED_INCLUDES "${_montage_saved_required_includes}")
        set(CMAKE_REQUIRED_LIBRARIES "${_montage_saved_required_libraries}")
        unset(_montage_saved_required_includes)
        unset(_montage_saved_required_libraries)

        if (MONTAGE_LIBDOVI_API_V3_SUPPORTED)
            target_include_directories(${PROJECT_NAME} PRIVATE ${MONTAGE_LIBDOVI_INCLUDE_DIR})
            if (MONTAGE_LIBDOVI_LIBRARY)
                target_link_libraries(${PROJECT_NAME} PRIVATE ${MONTAGE_LIBDOVI_LIBRARY})
            endif()
            target_compile_definitions(${PROJECT_NAME} PRIVATE MONTAGE_HAVE_LIBDOVI_API_V3=1)
        else()
            message(STATUS "libdovi was found, but its v3 C API probe failed; raw RPU parsing is disabled")
        endif()
    elseif (MONTAGE_LIBDOVI_INCLUDE_DIR)
        message(STATUS "libdovi headers were found, but no standalone library or FFmpeg link target is available; raw RPU parsing is disabled")
    elseif (_montage_libdovi_link_libraries)
        message(STATUS "libdovi link symbols are available, but libdovi/rpu_parser.h was not found; raw RPU parsing is disabled")
    endif()
    unset(_montage_libdovi_link_libraries)
endif()

target_include_directories(${PROJECT_NAME} PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..)

if (NOT APPLE)
    target_precompile_headers(${PROJECT_NAME} PUBLIC $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/VisionPrecompiledHeader.h>)
endif()
