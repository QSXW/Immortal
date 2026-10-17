function(target_link_runtime target_name project_binary_directory)
    message(STATUS "Copy Immortal Runtime for target - ${target_name}")
    execute_process(COMMAND ${CMAKE_COMMAND}
        "-DSRC=${IMMORTAL_ASSET_DIR}" "-DDST=${project_binary_directory}/Assets"
        -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/stage_assets.cmake"
        RESULT_VARIABLE _asset_stage_result)
    if(NOT _asset_stage_result EQUAL 0)
        message(FATAL_ERROR "Immortal asset staging failed")
    endif()
    file(COPY ${IMMORTAL_RUNTIME} DESTINATION ${project_binary_directory})
    if (AgilitySDK_SHARED)
        file(COPY ${AgilitySDK_SHARED} DESTINATION ${project_binary_directory}/D3D12)
    endif()
endfunction()

function(immortal_target_link_runtime_dependency target_name)
	set(_dll_copy_cmds "")
	set(_runtime_path_entries "")
	foreach(_rt ${IMMORTAL_RUNTIME})
		list(APPEND _dll_copy_cmds
			COMMAND ${CMAKE_COMMAND}
				"-DSRC=${_rt}"
				"-DDST=$<TARGET_FILE_DIR:${target_name}>"
				-P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/copy_if_exists.cmake")
		if(_rt MATCHES "^\\$<\\$<CONFIG:([^>]+)>:(.+)>$")
			set(_rt_config "${CMAKE_MATCH_1}")
			set(_rt_path "${CMAKE_MATCH_2}")
			get_filename_component(_rt_dir "${_rt_path}" DIRECTORY)
			list(APPEND _runtime_path_entries "$<$<CONFIG:${_rt_config}>:${_rt_dir}>")
		elseif(NOT _rt STREQUAL "")
			get_filename_component(_rt_dir "${_rt}" DIRECTORY)
			list(APPEND _runtime_path_entries "${_rt_dir}")
		endif()
	endforeach()
	set(_runtime_copy_cmds
		${_dll_copy_cmds}
        COMMAND ${CMAKE_COMMAND}
            "-DSRC=${IMMORTAL_ASSET_DIR}"
            "-DDST=$<TARGET_FILE_DIR:${target_name}>/Assets"
            -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/stage_assets.cmake")
	if(AgilitySDK_SHARED)
		file(GLOB _agility_runtime_files "${AgilitySDK_SHARED}/*")
		foreach(_agility_rt ${_agility_runtime_files})
			list(APPEND _runtime_copy_cmds
				COMMAND ${CMAKE_COMMAND}
					"-DSRC=${_agility_rt}"
					"-DDST=$<TARGET_FILE_DIR:${target_name}>/D3D12"
					-P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/copy_if_exists.cmake")
		endforeach()
		list(APPEND _runtime_path_entries "${AgilitySDK_SHARED}")
	endif()
	add_custom_command(TARGET ${target_name} PRE_BUILD
		${_runtime_copy_cmds})
	add_custom_command(TARGET ${target_name} POST_BUILD
		${_runtime_copy_cmds})
	if(_runtime_path_entries)
		list(REMOVE_DUPLICATES _runtime_path_entries)
		string(JOIN "\\;" _runtime_path "${_runtime_path_entries}")
		set_property(TARGET ${target_name} PROPERTY VS_DEBUGGER_ENVIRONMENT "PATH=${_runtime_path};%PATH%")
	endif()
endfunction()

option(
    IMMORTAL_STAGE_ALL_HLSL_SOURCES
    "Stage every HLSL/HLSLI source for non-D3D12 runtime shader compilation"
    OFF
)

function(add_shader_library TARGET)
    cmake_parse_arguments(ARG "" "HLSL_DIR;OUTPUT_DIR;SPIRV_OUTPUT_DIR;HLSL_OUTPUT_DIR" "COMPUTE;GRAPHICS;GRAPHICS_MESH;RUNTIME_HLSL" ${ARGN})
    if(NOT ARG_HLSL_DIR)
        message(FATAL_ERROR "add_shader_library(${TARGET}): missing HLSL_DIR <directory with *.hlsl>")
    endif()
    if(NOT ARG_OUTPUT_DIR)
        message(FATAL_ERROR "add_shader_library(${TARGET}): missing OUTPUT_DIR (e.g. \${CMAKE_BINARY_DIR}/\$<CONFIG>/Assets/Shaders/dxil)")
    endif()
    if(NOT DEFINED ARG_COMPUTE)
        set(ARG_COMPUTE "")
    endif()
    if(NOT DEFINED ARG_GRAPHICS)
        set(ARG_GRAPHICS "")
    endif()
    if(NOT DEFINED ARG_GRAPHICS_MESH)
        set(ARG_GRAPHICS_MESH "")
    endif()
    if(NOT DEFINED ARG_RUNTIME_HLSL)
        set(ARG_RUNTIME_HLSL "")
    endif()
    if(NOT ARG_HLSL_OUTPUT_DIR)
        get_filename_component(_shader_output_root "${ARG_OUTPUT_DIR}" DIRECTORY)
        set(ARG_HLSL_OUTPUT_DIR "${_shader_output_root}/hlsl")
    endif()
    if(NOT ARG_SPIRV_OUTPUT_DIR)
        get_filename_component(_shader_output_root "${ARG_OUTPUT_DIR}" DIRECTORY)
        set(ARG_SPIRV_OUTPUT_DIR "${_shader_output_root}/spirv")
    endif()
    # Match the runtime DXC buffer layout; Vulkan consumes these binaries directly.
    set(_spirv_flags "-spirv" "-fspv-target-env=vulkan1.2" "-fvk-use-scalar-layout" "-fvk-s-shift" "128" "0")
    add_library(${TARGET} INTERFACE)
    # Prefer a resolved dxc (PATH may omit Vulkan SDK / Windows Kit).
    find_program(
        IMMORTAL_DXC_EXECUTABLE
        NAMES dxc dxc.exe
        HINTS
            "$ENV{VULKAN_SDK}/Bin"
            "$ENV{VULKAN_SDK}/Bin32"
    )
    if(IMMORTAL_DXC_EXECUTABLE)
        set(DXC_EXE "${IMMORTAL_DXC_EXECUTABLE}")
        message(STATUS "${TARGET}: HLSL -> DXIL + SPIR-V using `${DXC_EXE}`")
    else()
        set(DXC_EXE "dxc")
        message(WARNING "${TARGET}: `dxc` not found via CMAKE_PROGRAM_PATH/VULKAN_SDK; falling back to `dxc` on PATH. Install Vulkan SDK or add dxc to PATH to generate .dxil and .spv.")
    endif()
    get_filename_component(_hlsl_src_norm "${ARG_HLSL_DIR}" ABSOLUTE)
    set(_copy_tgt "${TARGET}_copy_hlsl_sources")
    file(GLOB _hlsl_glob
        "${_hlsl_src_norm}/*.hlsl"
        "${_hlsl_src_norm}/*.hlsli"
    )
    set(_staged_hlsl_files "")
    if(IMMORTAL_STAGE_ALL_HLSL_SOURCES)
        set(_staged_hlsl_files ${_hlsl_glob})
        set(_stage_hlsl_comment "Stage all HLSL sources -> ${ARG_HLSL_OUTPUT_DIR}")
    else()
        foreach(_runtime_hlsl ${ARG_RUNTIME_HLSL})
            if(IS_ABSOLUTE "${_runtime_hlsl}")
                set(_runtime_hlsl_abs "${_runtime_hlsl}")
            else()
                set(_runtime_hlsl_abs "${_hlsl_src_norm}/${_runtime_hlsl}")
            endif()
            get_filename_component(_runtime_hlsl_abs "${_runtime_hlsl_abs}" ABSOLUTE)
            if(NOT EXISTS "${_runtime_hlsl_abs}")
                message(FATAL_ERROR "add_shader_library(${TARGET}): runtime HLSL does not exist: ${_runtime_hlsl_abs}")
            endif()
            list(APPEND _staged_hlsl_files "${_runtime_hlsl_abs}")
        endforeach()
        list(REMOVE_DUPLICATES _staged_hlsl_files)
        set(_stage_hlsl_comment "Stage runtime-only HLSL sources -> ${ARG_HLSL_OUTPUT_DIR}")
    endif()

    if(ARG_HLSL_OUTPUT_DIR STREQUAL ARG_OUTPUT_DIR OR ARG_HLSL_OUTPUT_DIR STREQUAL ARG_SPIRV_OUTPUT_DIR)
        message(FATAL_ERROR "HLSL source staging must be separate from compiled shader output")
    endif()
    set(_copy_hlsl_cmds
        COMMAND ${CMAKE_COMMAND} "-DDST=${ARG_HLSL_OUTPUT_DIR}"
            -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/clean_shader_source_output.cmake")
    foreach(_hf ${_hlsl_glob})
        get_filename_component(_hname "${_hf}" NAME)
        list(FIND _staged_hlsl_files "${_hf}" _staged_hlsl_index)
        if(_staged_hlsl_index LESS 0)
            list(APPEND _copy_hlsl_cmds COMMAND ${CMAKE_COMMAND} -E remove -f "${ARG_HLSL_OUTPUT_DIR}/${_hname}")
        endif()
    endforeach()
    foreach(_hf ${_staged_hlsl_files})
        get_filename_component(_hname "${_hf}" NAME)
        list(APPEND _copy_hlsl_cmds COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_hf}" "${ARG_HLSL_OUTPUT_DIR}/${_hname}")
    endforeach()
    add_custom_target(
        ${_copy_tgt}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${ARG_HLSL_OUTPUT_DIR}"
        ${_copy_hlsl_cmds}
        COMMENT "${_stage_hlsl_comment}"
    )
    set_property(TARGET ${_copy_tgt} PROPERTY FOLDER "${TARGET}")
    set(_shader_agg_deps "${_copy_tgt}")
    set(_shader_outputs "")
    foreach(_compute_item ${ARG_COMPUTE})
        string(REPLACE "|" ";" _compute_segments "${_compute_item}")
        list(LENGTH _compute_segments _compute_segment_count)
        set(_compute_def_flags "")
        list(GET _compute_segments 0 HLSL_FILE)
        if(_compute_segment_count GREATER 1)
            list(GET _compute_segments 1 _compute_entry)
        else()
            set(_compute_entry "main")
        endif()

        get_filename_component(FILE_NAME "${HLSL_FILE}" NAME_WE)
        if(_compute_segment_count GREATER 2)
            list(GET _compute_segments 2 _compute_output_name)
        elseif(_compute_entry STREQUAL "main")
            set(_compute_output_name "${FILE_NAME}")
        else()
            set(_compute_output_name "${FILE_NAME}_${_compute_entry}")
        endif()
        string(MAKE_C_IDENTIFIER "${_compute_output_name}" _compute_target_name)
        if(_compute_segment_count GREATER 3)
            list(GET _compute_segments 3 _compute_define)
            list(APPEND _compute_def_flags "-D${_compute_define}")
        endif()
        set(DXIL_OUTPUT "${ARG_OUTPUT_DIR}/${_compute_output_name}.dxil")
        set(SPIRV_OUTPUT "${ARG_SPIRV_OUTPUT_DIR}/${_compute_output_name}.spv")
        list(APPEND _shader_outputs "${DXIL_OUTPUT}" "${SPIRV_OUTPUT}")

        add_custom_command(
            OUTPUT "${DXIL_OUTPUT}" "${SPIRV_OUTPUT}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${ARG_OUTPUT_DIR}" "${ARG_SPIRV_OUTPUT_DIR}"
            COMMAND ${CMAKE_COMMAND} -E echo "${DXC_EXE} -Wignored-attributes -T cs_6_0 -E ${_compute_entry} -Fo ${DXIL_OUTPUT} ${HLSL_FILE}"
            COMMAND "${DXC_EXE}"
                    "-Wignored-attributes"
                    ${_compute_def_flags}
                    "-T" "cs_6_0"
                    "-E" "${_compute_entry}"
                    "-Fo" "${DXIL_OUTPUT}"
                    "${HLSL_FILE}"
            COMMAND "${DXC_EXE}" ${_spirv_flags} ${_compute_def_flags} "-T" "cs_6_0" "-E" "${_compute_entry}" "-Fo" "${SPIRV_OUTPUT}" "${HLSL_FILE}"
            DEPENDS "${HLSL_FILE}"
            COMMENT "Compile ${FILE_NAME}.hlsl (cs_6_0 ${_compute_entry}) -> DXIL + SPIR-V"
            VERBATIM
        )
        list(APPEND _shader_agg_deps "${DXIL_OUTPUT}" "${SPIRV_OUTPUT}")
    endforeach()
    set(_gfx_vs_built "")
    foreach(_gfx_item ${ARG_GRAPHICS})
        string(REPLACE "|" ";" _gfx_seg "${_gfx_item}")
        list(LENGTH _gfx_seg _gfx_seg_len)
        if(_gfx_seg_len GREATER 1)
            list(GET _gfx_seg 0 HLSL_FILE)
            list(GET _gfx_seg 1 _ps_entry)
        else()
            set(HLSL_FILE "${_gfx_item}")
            set(_ps_entry "PSMain")
        endif()
        set(_gfx_dxc_def_flags "")
        if(_gfx_seg_len GREATER 2)
            list(GET _gfx_seg 2 _gfx_dxc_define_pair)
            list(APPEND _gfx_dxc_def_flags "-D${_gfx_dxc_define_pair}")
        endif()
        get_filename_component(_gfx_hlsl_abs "${HLSL_FILE}" ABSOLUTE)
        get_filename_component(FILE_NAME "${_gfx_hlsl_abs}" NAME_WE)
        set(VS_OUT "${ARG_OUTPUT_DIR}/${FILE_NAME}_VS.dxil")
        set(VS_SPIRV_OUT "${ARG_SPIRV_OUTPUT_DIR}/${FILE_NAME}_VS.spv")
        if(_ps_entry STREQUAL "PSMain")
            set(PS_OUT "${ARG_OUTPUT_DIR}/${FILE_NAME}_PS.dxil")
            set(PS_SPIRV_OUT "${ARG_SPIRV_OUTPUT_DIR}/${FILE_NAME}_PS.spv")
        else()
            set(PS_OUT "${ARG_OUTPUT_DIR}/${FILE_NAME}_${_ps_entry}.dxil")
            set(PS_SPIRV_OUT "${ARG_SPIRV_OUTPUT_DIR}/${FILE_NAME}_${_ps_entry}.spv")
        endif()
        string(MAKE_C_IDENTIFIER "${_ps_entry}" _ps_id)
        list(FIND _gfx_vs_built "${_gfx_hlsl_abs}" _gfx_vs_idx)
        if(_gfx_vs_idx LESS 0)
            list(APPEND _gfx_vs_built "${_gfx_hlsl_abs}")
            list(APPEND _shader_outputs "${VS_OUT}" "${VS_SPIRV_OUT}")
            add_custom_command(
                OUTPUT "${VS_OUT}" "${VS_SPIRV_OUT}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${ARG_OUTPUT_DIR}" "${ARG_SPIRV_OUTPUT_DIR}"
                COMMAND ${CMAKE_COMMAND} -E echo "${DXC_EXE} ${FILE_NAME}.hlsl -> VS dxil (vs_6_0 VSMain)"
                COMMAND "${DXC_EXE}" "-Wignored-attributes" ${_gfx_dxc_def_flags} "-T" "vs_6_0" "-E" "VSMain" "-Fo" "${VS_OUT}" "${_gfx_hlsl_abs}"
                COMMAND "${DXC_EXE}" ${_spirv_flags} ${_gfx_dxc_def_flags} "-T" "vs_6_0" "-E" "VSMain" "-Fo" "${VS_SPIRV_OUT}" "${_gfx_hlsl_abs}"
                DEPENDS "${_gfx_hlsl_abs}"
                COMMENT "Compile ${FILE_NAME}.hlsl (vs_6_0 VSMain) -> DXIL + SPIR-V"
                VERBATIM
            )
            list(APPEND _shader_agg_deps "${VS_OUT}" "${VS_SPIRV_OUT}")
        endif()
        list(APPEND _shader_outputs "${PS_OUT}" "${PS_SPIRV_OUT}")
        add_custom_command(
            OUTPUT "${PS_OUT}" "${PS_SPIRV_OUT}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${ARG_OUTPUT_DIR}" "${ARG_SPIRV_OUTPUT_DIR}"
            COMMAND ${CMAKE_COMMAND} -E echo "${DXC_EXE} ${FILE_NAME}.hlsl -> PS dxil (ps_6_0 ${_ps_entry})"
            COMMAND "${DXC_EXE}" "-Wignored-attributes" ${_gfx_dxc_def_flags} "-T" "ps_6_0" "-E" "${_ps_entry}" "-Fo" "${PS_OUT}" "${_gfx_hlsl_abs}"
            COMMAND "${DXC_EXE}" ${_spirv_flags} ${_gfx_dxc_def_flags} "-T" "ps_6_0" "-E" "${_ps_entry}" "-Fo" "${PS_SPIRV_OUT}" "${_gfx_hlsl_abs}"
            DEPENDS "${_gfx_hlsl_abs}"
            COMMENT "Compile ${FILE_NAME}.hlsl (ps_6_0 ${_ps_entry}) -> DXIL + SPIR-V"
            VERBATIM
        )
        list(APPEND _shader_agg_deps "${PS_OUT}" "${PS_SPIRV_OUT}")
    endforeach()

    # Mesh + pixel (same source file; MS compiled once per file, PS per GRAPHICS_MESH line).
    set(_mesh_ms_built "")
    foreach(_mesh_item ${ARG_GRAPHICS_MESH})
        string(REPLACE "|" ";" _mesh_seg "${_mesh_item}")
        list(LENGTH _mesh_seg _mesh_seg_len)
        if(_mesh_seg_len GREATER 1)
            list(GET _mesh_seg 0 HLSL_FILE)
            list(GET _mesh_seg 1 _ps_entry)
        else()
            set(HLSL_FILE "${_mesh_item}")
            set(_ps_entry "PSMain")
        endif()
        get_filename_component(_mesh_hlsl_abs "${HLSL_FILE}" ABSOLUTE)
        get_filename_component(FILE_NAME "${_mesh_hlsl_abs}" NAME_WE)
        set(MS_OUT "${ARG_OUTPUT_DIR}/${FILE_NAME}_MS.dxil")
        set(MS_SPIRV_OUT "${ARG_SPIRV_OUTPUT_DIR}/${FILE_NAME}_MS.spv")
        if(_ps_entry STREQUAL "PSMain")
            set(PS_OUT "${ARG_OUTPUT_DIR}/${FILE_NAME}_PS.dxil")
            set(PS_SPIRV_OUT "${ARG_SPIRV_OUTPUT_DIR}/${FILE_NAME}_PS.spv")
        else()
            set(PS_OUT "${ARG_OUTPUT_DIR}/${FILE_NAME}_${_ps_entry}.dxil")
            set(PS_SPIRV_OUT "${ARG_SPIRV_OUTPUT_DIR}/${FILE_NAME}_${_ps_entry}.spv")
        endif()

        list(FIND _mesh_ms_built "${_mesh_hlsl_abs}" _ms_idx)
        if(_ms_idx LESS 0)
            list(APPEND _mesh_ms_built "${_mesh_hlsl_abs}")
            list(APPEND _shader_outputs "${MS_OUT}" "${MS_SPIRV_OUT}")
            add_custom_command(
                OUTPUT "${MS_OUT}" "${MS_SPIRV_OUT}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${ARG_OUTPUT_DIR}" "${ARG_SPIRV_OUTPUT_DIR}"
                COMMAND ${CMAKE_COMMAND} -E echo "${DXC_EXE} ${FILE_NAME}.hlsl -> MS dxil (ms_6_5 MSMain)"
                COMMAND "${DXC_EXE}" "-Wignored-attributes" "-T" "ms_6_5" "-E" "MSMain" "-Fo" "${MS_OUT}" "${_mesh_hlsl_abs}"
                COMMAND "${DXC_EXE}" ${_spirv_flags} "-T" "ms_6_5" "-E" "MSMain" "-Fo" "${MS_SPIRV_OUT}" "${_mesh_hlsl_abs}"
                DEPENDS "${_mesh_hlsl_abs}"
                COMMENT "Compile ${FILE_NAME}.hlsl (ms_6_5 MSMain) -> DXIL + SPIR-V"
                VERBATIM
            )
            list(APPEND _shader_agg_deps "${MS_OUT}" "${MS_SPIRV_OUT}")
        endif()

        string(MAKE_C_IDENTIFIER "${_ps_entry}" _ps_id)
        list(APPEND _shader_outputs "${PS_OUT}" "${PS_SPIRV_OUT}")
        add_custom_command(
            OUTPUT "${PS_OUT}" "${PS_SPIRV_OUT}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${ARG_OUTPUT_DIR}" "${ARG_SPIRV_OUTPUT_DIR}"
            COMMAND ${CMAKE_COMMAND} -E echo "${DXC_EXE} ${FILE_NAME}.hlsl -> PS dxil (ps_6_1 ${_ps_entry})"
            COMMAND "${DXC_EXE}" "-Wignored-attributes" "-T" "ps_6_1" "-E" "${_ps_entry}" "-Fo" "${PS_OUT}" "${_mesh_hlsl_abs}"
            COMMAND "${DXC_EXE}" ${_spirv_flags} "-T" "ps_6_1" "-E" "${_ps_entry}" "-Fo" "${PS_SPIRV_OUT}" "${_mesh_hlsl_abs}"
            DEPENDS "${_mesh_hlsl_abs}"
            COMMENT "Compile ${FILE_NAME}.hlsl (ps_6_1 ${_ps_entry}) -> DXIL + SPIR-V"
            VERBATIM
        )
        list(APPEND _shader_agg_deps "${PS_OUT}" "${PS_SPIRV_OUT}")
    endforeach()

    list(REMOVE_DUPLICATES _shader_outputs)
    set(_shader_stamp "${CMAKE_CURRENT_BINARY_DIR}/${TARGET}_build_shaders_$<CONFIG>.stamp")
    add_custom_command(
        OUTPUT "${_shader_stamp}"
        COMMAND ${CMAKE_COMMAND} -E touch "${_shader_stamp}"
        DEPENDS ${_shader_outputs}
        COMMENT "Update shader stamp for ${TARGET}"
        VERBATIM
    )

    add_custom_target(
        ${TARGET}_build_shaders
        DEPENDS ${_shader_agg_deps} "${_shader_stamp}"
        COMMENT "Shader pipeline for ${TARGET} (copy HLSL + compile DXIL + SPIR-V)"
    )
    set_property(TARGET ${TARGET}_build_shaders PROPERTY FOLDER "${TARGET}")
    add_dependencies(${TARGET} ${TARGET}_build_shaders)
    target_compile_definitions(${TARGET} INTERFACE HLSL_SHADERS_LIBRARY)
endfunction()
